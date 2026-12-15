#include <xx.h>
#include <xx_modern_quad.h>
#include <algorithm>
#include <chrono>
#include <random>

// run_silent.py ... -- [rounds=3] [samples=36] [logical_cpu] [side=2] [sizes|textures [run=256]]
// Set rounds to zero for image checks only. No Present or timed readbacks.
namespace {
using Quad = xx::Shader_QuadData;
using xx::TinyPath;
using xx::TinyQuad;
using xx::QuadSprite;
using Clock = std::chrono::steady_clock;
constexpr UINT width = 3840, height = 2160, count = 3000000, batch = xx::Shader_Quad::maxNums;
static_assert(sizeof(Quad) == 48 && sizeof(TinyQuad) == 8 && sizeof(QuadSprite) == 16);
static_assert(batch == 200000 && count % batch == 0);

enum Mode { LegacyResident, LegacyFill, MeshResident, ComputeResident, MeshFill, ComputeFill, MeshPack, SpriteFill,
    ComputePack, ComputeDirect, ComputeDirect48, ComputeCluster, LegacyMix, SpriteMix, SpriteResident };
constexpr char const* names[]{ "legacy_resident", "legacy_fill", "mesh_resident", "compute_resident",
    "mesh_fill", "compute_fill", "mesh_pack48", "sprite_fill",
    "compute_pack48", "compute_direct", "compute_direct48", "compute_cluster",
    "legacy_mix", "sprite_mix", "sprite_resident" };

void Require(bool ok, char const* message) {
    if (!ok) throw std::runtime_error(message);
}

// Reproduce dx12_quad_benchmark.cpp including its original per-batch CPU work.
__declspec(noinline) void FillBatch(Quad* dest, Quad const* src, float dx) {
    for (UINT i = 0; i < batch; ++i) {
        auto& q = src[i];
        dest[i].Fill(q.texRect, {q.pos.x + dx, q.pos.y}, q.anchor, q.scale, q.radians, q.colorplus, q.color);
    }
}

__declspec(noinline) void FillTiny(TinyQuad* dest, TinyQuad const* src, int dx) {
    for (UINT i = 0; i < count; ++i)
        dest[i] = { int16_t(src[i].x + dx), src[i].y, src[i].color };
}

__declspec(noinline) void PackTiny(TinyQuad* dest, Quad const* src, float dx) {
    for (UINT i = 0; i < count; ++i)
        dest[i] = { int16_t(src[i].pos.x + dx), int16_t(src[i].pos.y), src[i].color };
}

__declspec(noinline) void FillSprites(QuadSprite* dest, QuadSprite const* src, float dx) {
    for (UINT i = 0; i < count; ++i)
        dest[i] = { src[i].pos.AddX(dx), src[i].color, src[i].material };
}

using Image = std::vector<uint32_t>;
Image ReadImage() {
    Image image(width * height);
    xx::DX12GetRenderTarget().Read(image.data(), width * 4, 0, 0, width, height);
    return image;
}

void CheckImage(Image const& expected, std::string_view name) {
    auto image = ReadImage();
    if (image == expected) return;
    size_t first = image.size(), errors{};
    for (size_t i = 0; i < image.size(); ++i) if (image[i] != expected[i]) {
        if (!errors++) first = i;
    }
    throw std::runtime_error(std::format("{} differs in {} pixels, first ({},{}) expected {:08x} got {:08x}",
        name, errors, first % width, first / width, expected[first], image[first]));
}

void CheckTiny(xx::GameBase& game, xx::ModernQuad& renderer, xx::TextureHandle white) {
    game.GLClear({});
    game.Quad().Draw(white, {0,0,1,1}, {}, .5f, 16.f);
    renderer.Draw(std::span<TinyQuad const>{}, TinyPath::Compute);
    CheckImage(Image(width * height), "empty compute");
    // One-pixel slivers, completely culled runs, an incomplete final group and
    // many differently colored layers at the same pixel, spanning multiple waves.
    std::vector<TinyQuad> quads(128, { 3000, -3000, xx::RGBA8_Red });
    for (int x : {-1922, -1921, 1919, 1920})
        for (int y : {-1082, -1081, 1079, 1080})
            quads.push_back({ int16_t(x), int16_t(y), xx::RGBA8_Green });
    for (int i = 0; i < 513; ++i)
        quads.push_back({ 0, 0, {uint8_t(i % 192), uint8_t(i * 17 % 192), uint8_t(i * 41 % 192), 192} });
    quads.push_back({ 71, -53, xx::RGBA8_Blue });
    for (int frame = 0; frame < 2; ++frame) {
        game.GLClear({});
        for (int i = 0; i < int(quads.size()); ++i) {
            auto& q = quads[i];
            // Spread the stack into independently moving, overlapping footprints.
            if (frame) {
                q.x += i % 17 - 8;
                q.y += i % 19 - 9;
            }
            game.Quad().Draw(white, {0,0,1,1}, {q.x, q.y}, 0.f, 2.f, 0, 1, q.color);
        }
        game.ShaderEnd();
        auto expected = ReadImage();
        for (auto path : {TinyPath::Mesh, TinyPath::Compute}) {
            game.GLClear({});
            renderer.Draw(quads, path);
            CheckImage(expected, path == TinyPath::Mesh ? "mesh edges" : "compute edges");
        }
    }
}

void CheckAlpha(xx::GameBase& game, xx::ModernQuad& renderer, xx::TextureHandle white) {
    std::mt19937 random(109);
    std::vector<TinyQuad> quads(50000);
    game.GLClear({});
    for (UINT i = 0; i < quads.size(); ++i) {
        auto& q = quads[i];
        auto channel = [&] { return uint8_t(random() % (i % 256 + 1)); };
        q = { int16_t(int(random() % 399) - 200), int16_t(int(random() % 399) - 200),
            { channel(), channel(), channel(), uint8_t(i % 256) } };
        game.Quad().Draw(white, {0,0,1,1}, {q.x, q.y}, 0.f, 2.f, 0, 1, q.color);
    }
    game.ShaderEnd();
    auto expected = ReadImage();
    game.GLClear({});
    renderer.Draw(quads, TinyPath::Compute);
    CheckImage(expected, "compute alpha 0..255");
}

void CheckSprites(xx::GameBase& game, xx::ModernQuad& renderer) {
    std::array<xx::RGBA8, 32> pixels;
    for (UINT i = 0; i < pixels.size(); ++i)
        pixels[i] = { uint8_t(i * 7), uint8_t(255 - i * 8), uint8_t(i * 3), 255 };
    auto a = xx::LoadGLTexture(pixels.data(), 4, 4, xx::GL_RGBA);
    std::reverse(pixels.begin(), pixels.end());
    auto b = xx::LoadGLTexture(pixels.data(), 8, 4, xx::GL_RGBA);
    xx::QuadMaterial materials[]{
        {&a, {1,0,3,2}, {.25f,.75f}, {9,11}, .31f, .75f},
        {&b, {2,1,4,3}, {.5f,.5f}, {7,8}, -.27f, 1.25f}
    };
    std::array<QuadSprite, 67> sprites;
    for (UINT i = 0; i < sprites.size(); ++i)
        sprites[i] = { {int(i % 11) * 13 - 70, int(i / 11) * 12 - 34}, {147, 83, 176, 192}, i % 2 };
    sprites[33].material = UINT_MAX; // The material outside the table must be culled.
    xx::XY offset{2, -3};
    auto draw = [&](bool modern) {
        game.GLClear({});
        // Exercise automatic flushing and the ordinary pipeline after bindless rendering.
        game.Quad().Draw(&b, b.Rect(), {-55, 0}, .5f, 5.f);
        if (modern) renderer.Draw(sprites, materials, offset);
        else for (auto& s : sprites) {
            if (s.material >= std::size(materials)) continue;
            auto& m = materials[s.material];
            game.Quad().Draw(m.texture, m.rect, s.pos + offset, m.anchor, m.scale, m.radians, m.colorplus, s.color);
        }
        game.Quad().Draw(&a, a.Rect(), {64, 0}, .5f, 3.f);
        game.ShaderEnd();
    };
    draw(false);
    auto expected = ReadImage();
    draw(true);
    CheckImage(expected, "rotated alternating textures");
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
    UINT side = argc > 4 ? std::stoul(argv[4]) : 2;
    bool sizes = argc > 5 && std::string_view(argv[5]) == "sizes";
    bool textures = argc > 5 && std::string_view(argv[5]) == "textures";
    UINT run = argc > 6 ? std::stoul(argv[6]) : 256;
    Require(side >= 1 && side <= 4 && run && run <= batch
        && (argc <= 5 || (argc == 6 && sizes) || (argc <= 7 && textures)),
        "Usage: run_silent.py ... -- [rounds=3] [samples=36] [logical_cpu] [side=2] [sizes|textures [run=256]]");
    Require(rounds >= 0 && samples > 0 && samples <= int(UINT_MAX / 64), "Invalid round or sample count");
    if (argc > 3) {
        auto cpu = std::stoul(argv[3]);
        Require(cpu < sizeof(DWORD_PTR) * 8 && SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{1} << cpu),
            "Cannot set benchmark thread affinity");
    }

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
    std::printf("Isolated desktop verified, GPU=%ls, CPU=%s, 3840x2160 SDR, 3000000 quads, side=%u, timing=%s, no Present\n",
        adapter.Description, argc > 3 ? argv[3] : "default", side, argc > 5 ? argv[5] : "all");
    xx::ModernQuad renderer;
    renderer.Init();
    auto white = xx::RGBA8_White;
    auto texture = xx::LoadGLTexture(&white, 1, 1, xx::GL_RGBA);
    xx::QuadMaterial materials[]{ { &texture, {0,0,1,1}, 0.f, float(side), 0, 1 } };
    std::mt19937 random(77);
    std::vector<Quad> source(count);
    for (auto& q : source) q.Fill({0,0,1,1},
        {float(random() % (width - 4)) + 1 - width / 2.f, float(random() % (height - 1)) - height / 2.f},
        0.f, float(side), 0, 1, {uint8_t(random() % 192), uint8_t(random() % 192), uint8_t(random() % 192), 192});
    std::vector<TinyQuad> tiny(count), tinyScratch(count);
    std::vector<QuadSprite> sprites(count), spriteScratch(count);
    PackTiny(tiny.data(), source.data(), 0);
    for (UINT i = 0; i < count; ++i) sprites[i] = {source[i].pos, source[i].color, 0};
    xx::DX12Buffer legacyResident, tinyResident, clusterResident;
    legacyResident.Init(count * sizeof(Quad));
    legacyResident.Upload(source.data(), count * sizeof(Quad));
    tinyResident.Init(count * sizeof(TinyQuad));
    tinyResident.Upload(tiny.data(), count * sizeof(TinyQuad));
    constexpr UINT clusterSize = 513;
    tinyScratch = tiny;
    for (UINT i = 0; i < clusterSize; ++i) tinyScratch[i].x = tinyScratch[i].y = 0;
    clusterResident.Init(count * sizeof(TinyQuad));
    clusterResident.Upload(tinyScratch.data(), count * sizeof(TinyQuad));
    xx::DX12Buffer spriteResident, mixResident;
    std::array<xx::GLTexture, 4> colors;
    std::array<xx::QuadMaterial, 4> mixed;
    if (textures) {
        std::cout << "Same-texture run length=" << run << ", legacy draws=" << (count + run - 1) / run << '\n';
        xx::RGBA8 texels[]{ xx::RGBA8_Red, xx::RGBA8_Green, xx::RGBA8_Blue, xx::RGBA8_White };
        for (UINT i = 0; i < colors.size(); ++i) {
            colors[i] = xx::LoadGLTexture(&texels[i], 1, 1, xx::GL_RGBA);
            if (i % 2) colors[i].SetParm(xx::GL_LINEAR);
            mixed[i] = materials[0];
            mixed[i].texture = &colors[i];
        }
        spriteResident.Init(count * sizeof(QuadSprite));
        spriteResident.Upload(sprites.data(), count * sizeof(QuadSprite));
        for (UINT i = 0; i < count; ++i) spriteScratch[i] = {sprites[i].pos, sprites[i].color, i / run % 4};
        mixResident.Init(count * sizeof(QuadSprite));
        mixResident.Upload(spriteScratch.data(), count * sizeof(QuadSprite));
    }
    xx::DX12WaitIdle();

    auto draw = [&](Mode mode, int f) {
        game.drawCall = game.drawVerts = 0;
        game.GLClear({});
        int dx = f % 3 - 1;
        if (mode == LegacyMix) {
            auto& q = game.Quad();
            for (UINT base = 0; base < count; base += run) {
                q.pipeline.SetInstanceBuffer(legacyResident, base);
                q.BindTexture(0, mixed[base / run % 4].texture);
                q.pipeline.Draw(4, std::min(run, count - base));
            }
            game.ShaderEnd();
        } else if (mode == SpriteMix) {
            renderer.Draw(mixResident, count, mixed);
        } else if (mode == SpriteResident) {
            renderer.Draw(spriteResident, count, materials);
        } else if (mode == LegacyResident || mode == LegacyFill) {
            auto& q = game.Quad();
            for (UINT base = 0; base < count; base += batch) {
                if (mode == LegacyFill) {
                    FillBatch(q.Alloc(&texture, batch), source.data() + base, float(dx));
                    q.Commit();
                } else {
                    q.pipeline.SetInstanceBuffer(legacyResident, base);
                    q.BindTexture(0, &texture);
                    q.pipeline.Draw(4, batch);
                }
            }
            game.ShaderEnd();
        } else if (mode == MeshResident || mode == ComputeResident) {
            renderer.Draw(tinyResident, count, mode == MeshResident ? TinyPath::Mesh : TinyPath::Compute, {dx, 0}, side);
        } else if (mode == ComputeCluster) {
            renderer.Draw(clusterResident, count, TinyPath::Compute, {dx, 0}, side);
        } else if (mode == ComputeDirect || mode == ComputeDirect48) {
            renderer.DrawGenerated(count, TinyPath::Compute, [&](std::span<TinyQuad> dst) {
                Require(dst.size() == count, "Wrong mapped quad count");
                if (mode == ComputeDirect48) PackTiny(dst.data(), source.data(), float(dx));
                else FillTiny(dst.data(), tiny.data(), dx);
            }, {}, side);
        } else if (mode == SpriteFill) {
            FillSprites(spriteScratch.data(), sprites.data(), float(dx));
            renderer.Draw(spriteScratch, materials);
        } else {
            if (mode == MeshPack || mode == ComputePack) PackTiny(tinyScratch.data(), source.data(), float(dx));
            else FillTiny(tinyScratch.data(), tiny.data(), dx);
            renderer.Draw(tinyScratch, mode == ComputeFill || mode == ComputePack ? TinyPath::Compute : TinyPath::Mesh,
                {}, side);
        }
    };

    std::vector<Mode> modes{ LegacyResident, LegacyFill, MeshResident, ComputeResident, MeshFill, ComputeFill, MeshPack,
        SpriteFill, ComputePack, ComputeDirect, ComputeDirect48, ComputeCluster };
    {
        draw(LegacyResident, 1);
        auto reference = ReadImage();
        auto lit = std::count_if(reference.begin(), reference.end(), [](auto p) { return p != 0; });
        Require(lit > width * height * (side == 1 ? .25 : .7), "Too few visible pixels");
        draw(LegacyFill, 2);
        auto moved = ReadImage();
        Require(moved != reference, "Expected movement");
        std::cout << "Legacy images ready, lit=" << lit << '\n' << std::flush;
        for (auto mode : modes) {
            if (mode == LegacyResident || mode == ComputeCluster) continue;
            draw(mode, 1);
            CheckImage(reference, names[mode]);
            for (int f = 0; f < 6; ++f) {
                draw(mode, f);
                xx::DX12Submit();
            }
            CheckImage(moved, names[mode]);
        }

        // The clustered input is a separate stress case with its own legacy oracle.
        for (UINT i = 0; i < clusterSize; ++i) source[i].pos = {};
        for (int f : {1, 2}) {
            draw(LegacyFill, f);
            auto clustered = ReadImage();
            draw(ComputeCluster, f);
            CheckImage(clustered, names[ComputeCluster]);
        }
        for (UINT i = 0; i < clusterSize; ++i) source[i].pos = {tiny[i].x, tiny[i].y};
        draw(ComputeResident, 1);
        CheckImage(reference, "compute after cluster");
        if (textures) {
            draw(SpriteResident, 1);
            CheckImage(reference, "sprite resident");
            draw(LegacyMix, 1);
            auto alternating = ReadImage();
            Require(alternating != reference, "Expected four-color texture mix");
            draw(SpriteMix, 1);
            CheckImage(alternating, "resident texture mix");
            modes = { LegacyResident, SpriteResident, LegacyMix, SpriteMix };
        }
    }
    CheckTiny(game, renderer, &texture);
    CheckAlpha(game, renderer, &texture);
    CheckSprites(game, renderer);
    std::cout << "Validated full images, movement, slot reuse, clipping, alpha 0..255, overlap and textured sprites\n"
        << "compute_cluster is a separate workload with the first 513 origins at (0,0)\n" << std::flush;
    if (!rounds) return 0;

    std::mt19937 order(42);
    std::cout << "round,mode,frames,wall_ms,gpu_ms\n";
    for (int round = 0; round < rounds; ++round) {
        std::shuffle(modes.begin(), modes.end(), order);
        for (auto mode : modes) {
            if (sizes && mode != LegacyResident && mode != MeshResident && mode != ComputeResident
                && mode != ComputeDirect) continue;
            bool resident = textures || mode == LegacyResident || mode == MeshResident || mode == ComputeResident || mode == ComputeCluster;
            int n = resident ? 4 * samples : samples;
            xx::DX12Timestamps timer;
            timer.Init(2 * n);
            std::vector<UINT64> ticks(2 * n);
            for (int f = 0; f < (resident ? 25 : 5); ++f) {
                draw(mode, f);
                xx::DX12Submit();
            }
            xx::DX12WaitIdle();
            auto start = Clock::now();
            for (int f = 0; f < n; ++f) {
                timer.Write(2 * f);
                draw(mode, f);
                timer.Write(2 * f + 1);
                if (f == n - 1) timer.Resolve();
                xx::DX12Submit();
            }
            xx::DX12WaitIdle();
            auto ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            Require(timer.TryRead(ticks.data()), "GPU timestamps not ready");
            UINT64 total{};
            for (int f = 0; f < n; ++f) total += ticks[2*f + 1] - ticks[2*f];
            double gpuMs = double(total) * 1000 / timer.Frequency();
            std::cout << std::format("{},{},{},{:.5f},{:.5f}\n", round, names[mode], n, ms / n, gpuMs / n) << std::flush;
        }
    }
    return 0;
} catch (std::exception const& e) { std::cerr << e.what() << '\n'; return 1; }
  catch (std::string const& e) { std::cerr << e << '\n'; return 1; }
