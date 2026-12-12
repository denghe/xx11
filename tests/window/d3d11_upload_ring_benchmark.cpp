#include <xx.h>
#include <chrono>
#include <fstream>
#include <numeric>
#include <span>

// Run only through tests/phys/run_silent.py. This compares the current
// per-batch WRITE_DISCARD upload with a fenced, frame-sized NO_OVERWRITE ring.
namespace {
using Clock = std::chrono::steady_clock;
using Quad = xx::Shader_QuadData;
using Microsoft::WRL::ComPtr;
constexpr int Warmup = 12, Repeats = 3, SamplesPerRepeat = 64;
constexpr int RingDepth = 4;
constexpr int Width = 1280, Height = 800;
constexpr xx::RGBA8 Background{16, 24, 36, 255};
constexpr char const* ModeNames[]{"discard_per_batch", "no_overwrite_ring"};

double Millis(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
void Require(bool value, char const* message) {
    if (!value) throw std::runtime_error(message);
}
void Check(HRESULT hr) {
    if (FAILED(hr)) throw std::runtime_error(std::format("D3D11 failure: 0x{:08x}", unsigned(hr)));
}
void VerifyDesktop() {
    wchar_t expected[256]{}, actual[256]{};
    auto length = GetEnvironmentVariableW(L"XX11_SILENT_DESKTOP", expected, 256);
    DWORD needed{};
    Require(length && length < 256
        && GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, actual, sizeof(actual), &needed)
        && std::wstring_view(actual) == std::wstring_view(expected, length),
        "Run through tests/phys/run_silent.py: private desktop verification failed");
    std::cout << "Silent desktop verified before window creation: PID=" << GetCurrentProcessId() << '\n' << std::flush;
}

struct Batch { size_t begin{}, count{}; };
struct Timing {
    double cpu{}, fill{}, map{}, copy{}, unmapBind{}, submit{}, ringWait{}, flush{};
};
struct Fence {
    ComPtr<ID3D11Query> event;
    bool pending{};
    Fence() {
        D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT, 0};
        Check(xx::DX11GetDevice()->CreateQuery(&desc, &event));
    }
    double Retire() {
        if (!pending) return 0.;
        auto start = Clock::now();
        BOOL complete{};
        while (true) {
            auto hr = xx::DX11GetContext()->GetData(event.Get(), &complete, sizeof(complete), D3D11_ASYNC_GETDATA_DONOTFLUSH);
            Check(hr);
            if (hr == S_OK && complete) break;
            Require(Millis(start) < 10000., "GPU ring segment retirement timed out");
            SwitchToThread();
        }
        pending = false;
        return Millis(start);
    }
};

float Shift(int frame) { return float(frame & 3) * .125f; }
__declspec(noinline) void FillQuads(Quad* destination, std::span<Quad const> source, int frame) {
    auto shift = Shift(frame);
    for (size_t i = 0; i < source.size(); ++i) {
        auto const& s = source[i];
        destination[i].Fill(s.texRect, {s.pos.x + shift, s.pos.y}, s.anchor,
            s.scale, s.radians, s.colorplus, s.color);
    }
}

struct Benchmark {
    xx::GameBase& game;
    xx::GLTexture texture;
    std::vector<Quad> source;
    std::vector<Batch> batches;
    ComPtr<ID3D11Buffer> ring;
    std::array<std::array<Fence, RingDepth>, 2> fences;

    Benchmark(xx::GameBase& game, size_t count) : game(game), source(count) {
        std::cout << "CPU packet allocated\n" << std::flush;
        auto white = xx::RGBA8_White;
        texture = xx::LoadGLTexture(&white, 1, 1, xx::GL_RGBA);
        std::cout << "Texture allocated\n" << std::flush;
        for (size_t i = 0; i < count; ++i) {
            source[i].Fill({0, 0, 1, 1},
                {float(i % 1278) - 639.f, float((i / 1278) % 798) - 399.f}, 0, 1, 0, 1,
                {uint8_t(80 + i % 176), uint8_t(80 + (i / 13) % 176), 180, 255});
        }
        for (size_t begin = 0; begin < count; begin += xx::Shader_Quad::maxNums)
            batches.push_back({begin, std::min(count - begin, size_t(xx::Shader_Quad::maxNums))});
        std::cout << "Source and batches filled\n" << std::flush;

        // Pre-size the existing discard buffer before measuring either path.
        game.shaderQuad.pipeline.UpdateInstances(source.data(), UINT(batches.front().count));
        std::cout << "Discard buffer initialized\n" << std::flush;
        Require(count <= UINT_MAX / sizeof(Quad) / RingDepth, "Ring buffer size overflow");
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = UINT(count * sizeof(Quad) * RingDepth);
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        Check(xx::DX11GetDevice()->CreateBuffer(&desc, nullptr, &ring));
        std::cout << "Ring buffer initialized: " << desc.ByteWidth << " bytes\n" << std::flush;
    }

    Timing DrawFrame(bool noOverwrite, size_t slot, int frame) {
        game.GLClear(Background);
        game.drawCall = game.drawVerts = 0;
        Timing timing;
        auto frameStart = Clock::now();
        auto& q = game.Quad();
        auto context = xx::DX11GetContext();
        for (auto const& batch : batches) {
            auto input = std::span<Quad const>(source).subspan(batch.begin, batch.count);
            auto start = Clock::now();
            FillQuads(q.data.get(), input, frame);
            timing.fill += Millis(start);

            ID3D11Buffer* buffer{};
            UINT byteOffset{};
            if (noOverwrite) {
                auto elementOffset = slot * source.size() + batch.begin;
                auto offsetBytes = elementOffset * sizeof(Quad);
                Require(offsetBytes <= UINT_MAX, "Ring buffer offset overflow");
                D3D11_MAPPED_SUBRESOURCE mapped{};
                start = Clock::now();
                Check(context->Map(ring.Get(), 0, D3D11_MAP_WRITE_NO_OVERWRITE, 0, &mapped));
                timing.map += Millis(start);
                start = Clock::now();
                std::memcpy(static_cast<uint8_t*>(mapped.pData) + offsetBytes,
                    q.data.get(), batch.count * sizeof(Quad));
                timing.copy += Millis(start);
                start = Clock::now();
                context->Unmap(ring.Get(), 0);
                buffer = ring.Get();
                byteOffset = UINT(offsetBytes);
                UINT stride = sizeof(Quad);
                context->IASetVertexBuffers(1, 1, &buffer, &stride, &byteOffset);
                timing.unmapBind += Millis(start);
            } else {
                D3D11_MAPPED_SUBRESOURCE mapped{};
                start = Clock::now();
                Check(context->Map(q.pipeline.instanceBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
                timing.map += Millis(start);
                start = Clock::now();
                std::memcpy(mapped.pData, q.data.get(), batch.count * sizeof(Quad));
                timing.copy += Millis(start);
                start = Clock::now();
                context->Unmap(q.pipeline.instanceBuffer.Get(), 0);
                buffer = q.pipeline.instanceBuffer.Get();
                byteOffset = 0;
                UINT stride = sizeof(Quad);
                context->IASetVertexBuffers(1, 1, &buffer, &stride, &byteOffset);
                timing.unmapBind += Millis(start);
            }

            start = Clock::now();
            q.BindTexture(0, &texture);
            q.pipeline.Draw(4, UINT(batch.count));
            ++game.drawCall;
            game.drawVerts += int32_t(batch.count * 6);
            timing.submit += Millis(start);
        }
        game.ShaderEnd();
        timing.cpu = Millis(frameStart);
        Require(game.drawCall == int(batches.size()) && game.drawVerts == int(source.size() * 6),
            "Upload ring draw count mismatch");
        return timing;
    }

    void ValidateBuffer(ID3D11Buffer* buffer, size_t elementOffset, std::span<Quad const> expected, int frame) {
        D3D11_BUFFER_DESC desc{};
        buffer->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Buffer> staging;
        Check(xx::DX11GetDevice()->CreateBuffer(&desc, nullptr, &staging));
        auto context = xx::DX11GetContext();
        context->CopyResource(staging.Get(), buffer);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        std::vector<Quad> actual(expected.size());
        std::memcpy(actual.data(), static_cast<uint8_t const*>(mapped.pData) + elementOffset * sizeof(Quad),
            expected.size_bytes());
        context->Unmap(staging.Get(), 0);
        auto shift = Shift(frame);
        for (size_t i = 0; i < expected.size(); ++i) {
            auto const& a = actual[i];
            auto const& b = expected[i];
            Require(a.pos == xx::XY{b.pos.x + shift, b.pos.y} && a.anchor == b.anchor && a.scale == b.scale
                && a.radians == b.radians && a.colorplus == b.colorplus
                && a.color.r == b.color.r && a.color.g == b.color.g
                && a.color.b == b.color.b && a.color.a == b.color.a && a.texRect.data == b.texRect.data,
                "Uploaded Quad data differs from source");
        }
    }

    std::vector<uint8_t> ReadImage() {
        xx::DX11Compose();
        auto sourceTexture = xx::DX11GetOutputTexture();
        D3D11_TEXTURE2D_DESC desc{};
        sourceTexture->GetDesc(&desc);
        Require(desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM, "Readback expects SDR RGBA8");
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        Check(xx::DX11GetDevice()->CreateTexture2D(&desc, nullptr, &staging));
        auto context = xx::DX11GetContext();
        context->CopyResource(staging.Get(), sourceTexture);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        std::vector<uint8_t> image(size_t(desc.Width) * desc.Height * 4);
        for (UINT y = 0; y < desc.Height; ++y)
            std::memcpy(image.data() + size_t(y) * desc.Width * 4,
                static_cast<uint8_t const*>(mapped.pData) + size_t(y) * mapped.RowPitch, size_t(desc.Width) * 4);
        context->Unmap(staging.Get(), 0);
        return image;
    }

    void Validate() {
        game.GLClear(Background);
        auto empty = ReadImage();
        std::array<std::vector<uint8_t>, 2> images;
        for (int mode = 0; mode < 2; ++mode) {
            game.drawCall = game.drawVerts = 0;
            auto ignored = DrawFrame(mode != 0, 0, 1);
            if (mode == 0) {
                auto const& lastBatch = batches.back();
                ValidateBuffer(game.shaderQuad.pipeline.instanceBuffer.Get(), 0,
                    std::span<Quad const>(source).subspan(lastBatch.begin, lastBatch.count), 1);
            } else ValidateBuffer(ring.Get(), 0, source, 1);
            images[mode] = ReadImage();
            Require(images[mode].size() == empty.size(), "Image size mismatch");
            size_t changed{};
            for (size_t i = 0; i < empty.size(); i += 4)
                changed += std::memcmp(images[mode].data() + i, empty.data() + i, 4) != 0;
            Require(changed >= std::min(source.size(), size_t(1278 * 798)) / 2,
                "Too few visible pixels in upload validation");
        }
        Require(images[0] == images[1], "WRITE_DISCARD and NO_OVERWRITE ring images differ");
        std::cout << "VALIDATION all Quad fields and exact image equality: WRITE_DISCARD == NO_OVERWRITE ring\n";
    }

    Timing Measure(bool noOverwrite, int frame, size_t slot) {
        auto& fence = fences[noOverwrite ? 1 : 0][slot];
        Timing timing;
        auto ringWait = fence.Retire();
        timing = DrawFrame(noOverwrite, slot, frame);
        timing.ringWait = ringWait;
        // Both paths use the same four-frame limit. In the ring path this wait
        // also guarantees the selected upload segment is safe to overwrite.
        xx::DX11GetContext()->End(fence.event.Get());
        fence.pending = true;
        auto start = Clock::now();
        xx::DX11GetContext()->Flush();
        timing.flush = Millis(start);
        return timing;
    }
};

double Median(std::vector<double> values) {
    Require(!values.empty(), "No benchmark samples");
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}
double P95(std::vector<double> values) {
    Require(!values.empty(), "No benchmark samples");
    std::sort(values.begin(), values.end());
    return values[size_t(std::ceil(.95 * values.size())) - 1];
}
double Mean(std::vector<double> const& values) {
    return std::accumulate(values.begin(), values.end(), 0.) / values.size();
}
}

int main(int argc, char** argv) try {
    VerifyDesktop();
    Require(argc >= 2 && argc <= 3,
        "Usage: d3d11_upload_ring_benchmark output.csv [quads=500000]");
    size_t count = argc > 2 ? std::stoull(argv[2]) : 500000;
    Require(count >= 1 && count <= 2000000, "Invalid quad count");
    auto output = std::filesystem::absolute(argv[1]);
    std::ofstream csv(output);
    auto rawPath = output;
    rawPath.replace_extension("samples.csv");
    std::ofstream raw(rawPath);
    Require(bool(csv) && bool(raw), "Cannot write results CSV");
    csv << "mode,quads,bytes,batches,samples,cpu_median_ms,cpu_p95_ms,cpu_plus_wait_median_ms,fill_median_ms,map_median_ms,copy_median_ms,unmap_bind_median_ms,submit_median_ms,ring_reuse_wait_mean_ms,ring_reuse_wait_p95_ms,flush_median_ms\n";
    raw << "repeat,mode,frame,cpu_ms,fill_ms,map_ms,copy_ms,unmap_bind_ms,submit_ms,ring_reuse_wait_ms,cpu_plus_wait_ms,flush_ms\n";

    xx::GameBase game;
    game.windowSize = game.designSize = {Width, Height};
    game.ResizeCalc();
    game.wnd = new xx::SystemWindow;
    xx::SystemWindowDesc window;
    window.width = Width;
    window.height = Height;
    window.visible = false;
    window.title = "D3D11 upload ring benchmark (isolated desktop)";
    Require(game.wnd->Create(window, {}), "Window creation failed");
    std::cout << "Window created\n" << std::flush;
    Require(xx::DX11Init(game.wnd->NativeHandle(), Width, Height, {xx::DX11OutputMode::SDR, false}),
        "DX11Init failed");
    std::cout << "DX11 initialized\n" << std::flush;
    game.rendererReady = true;
    game.GLViewport();
    game.GLBlendFunc();
    game.shaderQuad.Init();
    std::cout << "Quad shader initialized\n" << std::flush;
    Benchmark benchmark(game, count);
    std::cout << "GPU upload ring benchmark; resolution=" << Width << 'x' << Height
        << "; quads=" << count << "; stride=" << sizeof(Quad) << "; ring_depth=" << RingDepth
        << "; repeats=" << Repeats << "; samples_per_repeat=" << SamplesPerRepeat << "; no Present\n" << std::flush;
    benchmark.Validate();
    std::cout << "Validation finished\n" << std::flush;

    for (int repeat = 0; repeat < Repeats; ++repeat) {
        std::array<std::vector<Timing>, 2> results;
        for (int warm = 0; warm < Warmup; ++warm) {
            for (int mode : (repeat & 1 ? std::array<int, 2>{1, 0} : std::array<int, 2>{0, 1})) {
                auto frame = warm;
                auto slot = size_t(frame % RingDepth);
                auto& fence = benchmark.fences[mode][slot];
                auto retired = fence.Retire();
                auto timing = benchmark.DrawFrame(mode != 0, slot, frame);
                xx::DX11GetContext()->End(fence.event.Get());
                fence.pending = true;
                xx::DX11GetContext()->Flush();
                (void)retired;
            }
        }
        for (int sample = 0; sample < SamplesPerRepeat; ++sample) {
            for (int mode : (repeat & 1 ? std::array<int, 2>{1, 0} : std::array<int, 2>{0, 1})) {
                auto frame = Warmup + sample;
                auto slot = size_t(frame % RingDepth);
                auto timing = benchmark.Measure(mode != 0, frame, slot);
                results[mode].push_back(timing);
                auto const& stored = results[mode].back();
                raw << std::format("{},{},{},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f}\n",
                    repeat, ModeNames[mode], sample, stored.cpu, stored.fill, stored.map, stored.copy,
                    stored.unmapBind, stored.submit, stored.ringWait, stored.cpu + stored.ringWait, stored.flush);
            }
        }
        for (int mode = 0; mode < 2; ++mode) {
            auto collect = [&](auto member) {
                std::vector<double> values;
                values.reserve(results[mode].size());
                for (auto const& sample : results[mode]) values.push_back(sample.*member);
                return values;
            };
            auto cpu = collect(&Timing::cpu);
            auto fill = collect(&Timing::fill);
            auto map = collect(&Timing::map);
            auto copy = collect(&Timing::copy);
            auto unmapBind = collect(&Timing::unmapBind);
            auto submit = collect(&Timing::submit);
            auto ringWait = collect(&Timing::ringWait);
            auto flush = collect(&Timing::flush);
            auto cpuPlusWait = cpu;
            for (size_t i = 0; i < cpuPlusWait.size(); ++i) cpuPlusWait[i] += ringWait[i];
            auto row = std::format("{},{},{},{},{},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f}\n",
                ModeNames[mode], count, count * sizeof(Quad), (count + xx::Shader_Quad::maxNums - 1) / xx::Shader_Quad::maxNums,
                results[mode].size(), Median(cpu), P95(cpu), Median(cpuPlusWait), Median(fill), Median(map),
                Median(copy), Median(unmapBind), Median(submit), Mean(ringWait), P95(ringWait), Median(flush));
            csv << row << std::flush;
            raw.flush();
            std::cout << "BENCH " << row << std::flush;
        }
    }
    std::cout << "PASS: all validation and measurements completed\n";
    return 0;
} catch (std::exception const& e) { std::cerr << e.what() << '\n'; return 1; }
  catch (std::string const& e) { std::cerr << e << '\n'; return 1; }
  catch (...) { std::cerr << "Unknown benchmark failure\n"; return 1; }
