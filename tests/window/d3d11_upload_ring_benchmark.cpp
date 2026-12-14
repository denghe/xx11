#include <xx.h>
#include "../../src/xx_shader_quad_hlsl.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <chrono>
#include <fstream>
#include <numeric>
#include <span>

// Run only through tests/phys/run_silent.py. This compares the legacy
// per-batch WRITE_DISCARD upload with a fenced, frame-sized NO_OVERWRITE ring.
namespace {
using Clock = std::chrono::steady_clock;
using Quad = xx::Shader_QuadData;
using Microsoft::WRL::ComPtr;
constexpr int Warmup = 12, Repeats = 3, SamplesPerRepeat = 64;
constexpr int RingDepth = 4;
constexpr int Width = 1280, Height = 800;
constexpr float Background[]{16.f / 255, 24.f / 255, 36.f / 255, 1.f};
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
    std::cout << "Silent desktop verified before device creation: PID=" << GetCurrentProcessId() << '\n' << std::flush;
}

struct Batch { size_t begin{}, count{}; };
struct Timing {
    double cpu{}, fill{}, map{}, copy{}, unmapBind{}, submit{}, ringWait{}, flush{};
};
struct Fence {
    ComPtr<ID3D11Query> event;
    bool pending{};
    double Retire(ID3D11DeviceContext* context) {
        if (!pending) return 0.;
        auto start = Clock::now();
        BOOL complete{};
        while (true) {
            auto hr = context->GetData(event.Get(), &complete, sizeof(complete), D3D11_ASYNC_GETDATA_DONOTFLUSH);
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

ComPtr<ID3DBlob> Compile(std::string_view source, char const* profile) {
    ComPtr<ID3DBlob> code, errors;
    auto hr = D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", profile,
        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr) && errors) throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    Check(hr);
    return code;
}

struct Benchmark {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> target;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> texture;
    std::vector<Quad> source;
    std::vector<Quad> scratch;
    std::vector<Batch> batches;
    ComPtr<ID3D11Buffer> discard, ring;
    std::array<std::array<Fence, RingDepth>, 2> fences;

    // The immediate context retains the fixed pipeline resources once bound.
    void InitPipeline() {
        D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1,
            D3D11_SDK_VERSION, &device, nullptr, &context));
        std::cout << "DX11 initialized\n" << std::flush;
        constexpr auto format = DXGI_FORMAT_R8G8B8A8_UNORM;
        CD3D11_TEXTURE2D_DESC output(format, Width, Height, 1, 1, D3D11_BIND_RENDER_TARGET);
        Check(device->CreateTexture2D(&output, nullptr, &target));
        Check(device->CreateRenderTargetView(target.Get(), nullptr, &rtv));
        context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
        D3D11_VIEWPORT viewport{0, 0, Width, Height, 0, 1};
        context->RSSetViewports(1, &viewport);
        CD3D11_RASTERIZER_DESC raster(D3D11_DEFAULT);
        raster.CullMode = D3D11_CULL_NONE;
        ComPtr<ID3D11RasterizerState> rs;
        Check(device->CreateRasterizerState(&raster, &rs));
        context->RSSetState(rs.Get());
        CD3D11_BLEND_DESC blend(D3D11_DEFAULT);
        auto& rt = blend.RenderTarget[0];
        rt.BlendEnable = TRUE;
        rt.DestBlend = rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        ComPtr<ID3D11BlendState> bs;
        Check(device->CreateBlendState(&blend, &bs));
        context->OMSetBlendState(bs.Get(), nullptr, UINT_MAX);

        auto vs = Compile(xx::quadHlsl::vs, "vs_5_0");
        auto ps = Compile(xx::quadHlsl::ps, "ps_5_0");
        ComPtr<ID3D11VertexShader> vertex;
        ComPtr<ID3D11PixelShader> pixel;
        Check(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &vertex));
        Check(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &pixel));
        context->VSSetShader(vertex.Get(), nullptr, 0);
        context->PSSetShader(pixel.Get(), nullptr, 0);
        constexpr auto instance = D3D11_INPUT_PER_INSTANCE_DATA;
        D3D11_INPUT_ELEMENT_DESC elements[]{
            {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"POSANCHOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(Quad, pos), instance, 1},
            {"SCALE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(Quad, scale), instance, 1},
            {"COLOR", 0, format, 1, offsetof(Quad, color), instance, 1},
            {"RECT", 0, DXGI_FORMAT_R16G16B16A16_UINT, 1, offsetof(Quad, texRect), instance, 1}
        };
        ComPtr<ID3D11InputLayout> layout;
        Check(device->CreateInputLayout(elements, std::size(elements), vs->GetBufferPointer(), vs->GetBufferSize(), &layout));
        context->IASetInputLayout(layout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        auto immutable = [&](auto const& values, UINT bind) {
            CD3D11_BUFFER_DESC desc(sizeof(values), bind, D3D11_USAGE_IMMUTABLE);
            D3D11_SUBRESOURCE_DATA data{values};
            ComPtr<ID3D11Buffer> buffer;
            Check(device->CreateBuffer(&desc, &data, &buffer));
            return buffer;
        };
        constexpr xx::XY corners[]{{0, 0}, {0, 1}, {1, 0}, {1, 1}};
        constexpr float view[]{2.f / Width, 2.f / Height, 0, 0};
        auto vertices = immutable(corners, D3D11_BIND_VERTEX_BUFFER);
        auto constants = immutable(view, D3D11_BIND_CONSTANT_BUFFER);
        UINT stride = sizeof(xx::XY), offset = 0;
        context->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &stride, &offset);
        context->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
        CD3D11_SAMPLER_DESC sampling(D3D11_DEFAULT);
        ComPtr<ID3D11SamplerState> sampler;
        Check(device->CreateSamplerState(&sampling, &sampler));
        context->PSSetSamplers(0, 1, sampler.GetAddressOf());
        std::cout << "Quad shader initialized\n" << std::flush;
    }

    explicit Benchmark(size_t count) : source(count), scratch(std::min(count, size_t(xx::Shader_Quad::maxNums))) {
        InitPipeline();
        D3D11_QUERY_DESC query{D3D11_QUERY_EVENT, 0};
        for (auto& mode : fences) for (auto& fence : mode) Check(device->CreateQuery(&query, &fence.event));
        std::cout << "CPU packet allocated\n" << std::flush;
        auto white = xx::RGBA8_White;
        CD3D11_TEXTURE2D_DESC texDesc(DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, 1, 1);
        D3D11_SUBRESOURCE_DATA data{&white, sizeof(white)};
        ComPtr<ID3D11Texture2D> tex;
        Check(device->CreateTexture2D(&texDesc, &data, &tex));
        Check(device->CreateShaderResourceView(tex.Get(), nullptr, &texture));
        std::cout << "Texture allocated\n" << std::flush;
        for (size_t i = 0; i < count; ++i) {
            source[i].Fill({0, 0, 1, 1},
                {float(i % 1278) - 639.f, float((i / 1278) % 798) - 399.f}, 0, 1, 0, 1,
                {uint8_t(80 + i % 176), uint8_t(80 + (i / 13) % 176), 180, 255});
        }
        for (size_t begin = 0; begin < count; begin += xx::Shader_Quad::maxNums)
            batches.push_back({begin, std::min(count - begin, size_t(xx::Shader_Quad::maxNums))});
        std::cout << "Source and batches filled\n" << std::flush;

        CD3D11_BUFFER_DESC desc(UINT(scratch.size() * sizeof(Quad)), D3D11_BIND_VERTEX_BUFFER,
            D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
        Check(device->CreateBuffer(&desc, nullptr, &discard));
        std::cout << "Discard buffer initialized\n" << std::flush;
        Require(count <= UINT_MAX / sizeof(Quad) / RingDepth, "Ring buffer size overflow");
        desc.ByteWidth = UINT(count * sizeof(Quad) * RingDepth);
        Check(device->CreateBuffer(&desc, nullptr, &ring));
        std::cout << "Ring buffer initialized: " << desc.ByteWidth << " bytes\n" << std::flush;
    }

    Timing DrawFrame(bool noOverwrite, size_t slot, int frame) {
        context->ClearRenderTargetView(rtv.Get(), Background);
        size_t drawCall{}, drawVerts{};
        Timing timing;
        auto frameStart = Clock::now();
        auto buffer = noOverwrite ? ring.Get() : discard.Get();
        auto mapMode = noOverwrite ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD;
        for (auto const& batch : batches) {
            auto input = std::span<Quad const>(source).subspan(batch.begin, batch.count);
            auto start = Clock::now();
            FillQuads(scratch.data(), input, frame);
            timing.fill += Millis(start);

            auto offsetBytes = noOverwrite ? (slot * source.size() + batch.begin) * sizeof(Quad) : 0;
            Require(offsetBytes <= UINT_MAX, "Ring buffer offset overflow");
            D3D11_MAPPED_SUBRESOURCE mapped{};
            start = Clock::now();
            Check(context->Map(buffer, 0, mapMode, 0, &mapped));
            timing.map += Millis(start);
            start = Clock::now();
            std::memcpy(static_cast<uint8_t*>(mapped.pData) + offsetBytes, scratch.data(), input.size_bytes());
            timing.copy += Millis(start);
            start = Clock::now();
            context->Unmap(buffer, 0);
            UINT stride = sizeof(Quad), byteOffset = UINT(offsetBytes);
            context->IASetVertexBuffers(1, 1, &buffer, &stride, &byteOffset);
            timing.unmapBind += Millis(start);

            start = Clock::now();
            context->VSSetShaderResources(0, 1, texture.GetAddressOf());
            context->PSSetShaderResources(0, 1, texture.GetAddressOf());
            context->DrawInstanced(4, UINT(batch.count), 0, 0);
            ++drawCall;
            drawVerts += batch.count * 6;
            timing.submit += Millis(start);
        }
        timing.cpu = Millis(frameStart);
        Require(drawCall == batches.size() && drawVerts == source.size() * 6,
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
        Check(device->CreateBuffer(&desc, nullptr, &staging));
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
        D3D11_TEXTURE2D_DESC desc{};
        target->GetDesc(&desc);
        Require(desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM, "Readback expects SDR RGBA8");
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        Check(device->CreateTexture2D(&desc, nullptr, &staging));
        context->CopyResource(staging.Get(), target.Get());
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
        context->ClearRenderTargetView(rtv.Get(), Background);
        auto empty = ReadImage();
        std::array<std::vector<uint8_t>, 2> images;
        for (int mode = 0; mode < 2; ++mode) {
            DrawFrame(mode != 0, 0, 1);
            if (mode == 0) {
                auto const& lastBatch = batches.back();
                ValidateBuffer(discard.Get(), 0,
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
        auto ringWait = fence.Retire(context.Get());
        timing = DrawFrame(noOverwrite, slot, frame);
        timing.ringWait = ringWait;
        // Both paths use the same four-frame limit. In the ring path this wait
        // also guarantees the selected upload segment is safe to overwrite.
        context->End(fence.event.Get());
        fence.pending = true;
        auto start = Clock::now();
        context->Flush();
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

    Benchmark benchmark(count);
    std::cout << "GPU upload ring benchmark; resolution=" << Width << 'x' << Height
        << "; quads=" << count << "; stride=" << sizeof(Quad) << "; ring_depth=" << RingDepth
        << "; repeats=" << Repeats << "; samples_per_repeat=" << SamplesPerRepeat << "; no Present\n" << std::flush;
    benchmark.Validate();
    std::cout << "Validation finished\n" << std::flush;

    for (int repeat = 0; repeat < Repeats; ++repeat) {
        std::array<std::vector<Timing>, 2> results;
        for (int warm = 0; warm < Warmup; ++warm) {
            for (int mode : (repeat & 1 ? std::array<int, 2>{1, 0} : std::array<int, 2>{0, 1})) {
                benchmark.Measure(mode != 0, warm, size_t(warm % RingDepth));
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
