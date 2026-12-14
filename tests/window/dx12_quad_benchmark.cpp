#include <xx.h>
#include <chrono>
#include <fstream>
#include <random>

// Same seed, batch layout and wall-clock boundaries as DX11_DX12_QUAD_3M.md.
namespace {
using Quad = xx::Shader_QuadData;
using Clock = std::chrono::steady_clock;
constexpr UINT width = 3840, height = 2160, count = 3000000, batch = xx::Shader_Quad::maxNums;
static_assert(sizeof(Quad) == 48 && batch == 200000 && count % batch == 0);
enum Mode { Resident, Prepared, Fill };
constexpr char const* names[]{ "resident", "prepared", "fill" };

void Require(bool ok, char const* message) {
    if (!ok) throw std::runtime_error(message);
}

__declspec(noinline) void FillBatch(Quad* dest, Quad const* src, float dx) {
    for (UINT i = 0; i < batch; ++i) {
        auto& q = src[i];
        dest[i].Fill(q.texRect, {q.pos.x + dx, q.pos.y}, q.anchor, q.scale, q.radians, q.colorplus, q.color);
    }
}
}

int main(int argc, char** argv) try {
    wchar_t expected[256]{}, actual[256]{};
    DWORD bytes{};
    auto length = GetEnvironmentVariableW(L"XX11_SILENT_DESKTOP", expected, 256);
    Require(length && length < 256 && GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),
        UOI_NAME, actual, sizeof(actual), &bytes) && std::wstring_view(expected) == actual,
        "Run through tests/phys/run_silent.py");
    int rounds = argc > 1 ? std::stoi(argv[1]) : 3;
    int samples = argc > 2 ? std::stoi(argv[2]) : 36;
    Require(rounds > 0 && samples > 0 && samples <= INT_MAX / 4, "Invalid sample count");
    xx::GameBase game;
    game.windowSize = game.designSize = {width, height};
    game.ResizeCalc();
    game.wnd = new xx::SystemWindow;
    xx::SystemWindowDesc window;
    window.width = width;
    window.height = height;
    window.visible = false;
    Require(game.wnd->Create(window, {}), "Window creation failed");
    Require(xx::DX12Init(game.wnd->NativeHandle(), width, height, {xx::DX12OutputMode::SDR}), "DX12Init failed");
    game.rendererReady = true;
    game.GLViewport();
    game.GLBlendFunc();
    game.shaderQuad.Init();
    DXGI_ADAPTER_DESC1 adapter{};
    Require(SUCCEEDED(xx::DX12GetAdapter()->GetDesc1(&adapter)), "No adapter");
    std::printf("Isolated desktop verified, GPU=%ls, 3840x2160 SDR, 3000000 quads, 15 batches, no Present\n", adapter.Description);
    auto white = xx::RGBA8_White;
    auto texture = xx::LoadGLTexture(&white, 1, 1, xx::GL_RGBA);
    std::mt19937 random(77);
    std::vector<Quad> source(count);
    for (auto& q : source) q.Fill({0,0,1,1},
        {float(random() % (width - 4)) + 1 - width / 2.f, float(random() % (height - 1)) - height / 2.f},
        0.f, 2.f, 0, 1, {uint8_t(random() % 192), uint8_t(random() % 192), uint8_t(random() % 192), 192});
    xx::DX12Buffer resident;
    resident.Init(count * sizeof(Quad));
    resident.Upload(source.data(), count * sizeof(Quad));
    xx::DX12WaitIdle();

    auto frame = [&](int mode, int f) {
        game.drawCall = game.drawVerts = 0;
        game.GLClear({0,0,0,0});
        auto& q = game.Quad();
        for (UINT base = 0; base < count; base += batch) {
            if (mode == Fill) {
                FillBatch(q.Alloc(&texture, batch), source.data() + base, float(f % 3) - 1.f);
                q.Commit();
            } else {
                if (mode == Prepared) q.pipeline.UpdateInstances(source.data() + base, batch);
                else q.pipeline.SetInstanceBuffer(resident, base);
                q.BindTexture(0, &texture);
                q.pipeline.Draw(4, batch);
            }
        }
        game.ShaderEnd();
        if (mode == Fill) Require(game.drawCall == count / batch && game.drawVerts == count * 6, "Wrong batch count");
        xx::DX12Submit();
    };
    auto image = [&] {
        std::vector<uint32_t> pixels(width * height);
        xx::DX12GetRenderTarget().Read(pixels.data(), width * 4, 0, 0, width, height);
        return pixels;
    };
    frame(Resident, 1);
    auto reference = image();
    auto lit = std::count_if(reference.begin(), reference.end(), [](auto pixel) { return pixel != 0; });
    Require(lit > width * height * .7, "Too few visible pixels");
    frame(Prepared, 1);
    Require(reference == image(), "Prepared image mismatch");
    for (int i = 0; i < 8; ++i) frame(Fill, i);
    Require(reference == image(), "Fill image mismatch after slot reuse");
    frame(Fill, 8);
    auto moved = image();
    Require(moved != reference, "Expected movement");
    if (argc > 3) {
        auto save = [&](char const* name, auto const& pixels) {
            std::ofstream file(std::filesystem::path(argv[3]) / name, std::ios::binary);
            file.write(reinterpret_cast<char const*>(pixels.data()), pixels.size() * sizeof(uint32_t));
            Require(bool(file), "Cannot write reference image");
        };
        save("dx12.rgba", reference);
        save("dx12-moved.rgba", moved);
    }
    std::cout << "Validated full images and motion, lit=" << lit << "\nround,mode,frames,wall_ms\n";
    for (int round = 0; round < rounds; ++round) for (int k = 0; k < 3; ++k) {
        int mode = round % 2 ? 2 - k : k;
        int n = mode == Resident ? 4 * samples : samples;
        for (int f = 0; f < (mode == Resident ? 25 : 5); ++f) frame(mode, f);
        xx::DX12WaitIdle();
        auto start = Clock::now();
        for (int f = 0; f < n; ++f) frame(mode, f);
        xx::DX12WaitIdle();
        auto ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        std::cout << std::format("{},{},{},{:.5f}\n", round, names[mode], n, ms / n) << std::flush;
    }
    return 0;
} catch (std::exception const& e) { std::cerr << e.what() << '\n'; return 1; }
  catch (std::string const& e) { std::cerr << e << '\n'; return 1; }
