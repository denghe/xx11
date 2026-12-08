#include "pch.h"
#include "meshing_smoke.h"
#include "voxel_renderer.h"

#include <stdexcept>
#include <chrono>
#include <thread>

namespace {

using Pixel = std::array<std::uint8_t, 4>;

void Require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

struct Image {
    int width{}, height{};
    std::vector<std::uint8_t> rgba;
    meshing::RenderStats stats;

    Pixel At(int x, int y) const {
        auto p = rgba.data() + (static_cast<std::size_t>(y) * width + x) * 4;
        return { p[0], p[1], p[2], p[3] };
    }

    std::size_t Colored(Pixel background) const {
        std::size_t count{};
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) count += At(x, y) != background;
        return count;
    }

    void Save(std::filesystem::path const& path) const {
        std::ofstream out(path, std::ios::binary);
        Require(static_cast<bool>(out), "Cannot open smoke image output");
        out << std::format("P6\n{} {}\n255\n", width, height);
        for (std::size_t i = 0; i < rgba.size(); i += 4)
            out.write(reinterpret_cast<char const*>(rgba.data() + i), 3);
        out.close();
        Require(static_cast<bool>(out), "Cannot write smoke image output");
    }
};

Image ReadFrame(xx::Frame const& frame, int width, int height) {
    Require(frame.tex && frame.tex->texture, "Renderer returned no GPU texture");
    D3D11_TEXTURE2D_DESC desc{};
    frame.tex->texture->GetDesc(&desc);
    Require(desc.Width == static_cast<UINT>(width) && desc.Height == static_cast<UINT>(height),
        "Renderer output dimensions do not match the requested size");
    Require(desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM && desc.SampleDesc.Count == 1,
        "Smoke readback expects a resolved RGBA8 texture");
    xx::Data data;
    xx::GLFrameBufferSaveTo(data, *frame.tex, 0, 0, width, height);
    Require(data.len == static_cast<std::size_t>(width) * height * 4, "Incomplete GPU readback");
    Image image{ width, height, { data.buf, data.buf + data.len } };
    for (std::size_t i = 3; i < image.rgba.size(); i += 4)
        Require(image.rgba[i] == 255, "Voxel output contains nonopaque pixels");
    return image;
}

Image Render(meshing::VoxelRenderer& renderer, meshing::Map& map, meshing::Camera const& camera,
    int width, int height, bool wireframe = false) {
    auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    meshing::RenderStats total;
    for (;;) {
        auto const& frame = renderer.Render(map, camera, width, height, wireframe);
        auto const& stats = renderer.Stats();
        Require(stats.taskCapacity >= 1 && stats.taskCapacity <= 4
            && stats.pendingTaskCount <= stats.taskCapacity, "Task statistics exceeded scheduler capacity");
        total.meshedChunkCount += stats.meshedChunkCount;
        total.discardedChunkCount += stats.discardedChunkCount;
        total.meshMilliseconds += stats.meshMilliseconds;
        total.uploadMilliseconds += stats.uploadMilliseconds;
        Require(stats.failedChunkCount == 0, "Background meshing or GPU upload failed");
        if (!stats.pendingChunkCount && !stats.pendingTaskCount) {
            auto image = ReadFrame(frame, width, height);
            image.stats = stats;
            image.stats.meshedChunkCount = total.meshedChunkCount;
            image.stats.discardedChunkCount = total.discardedChunkCount;
            image.stats.meshMilliseconds = total.meshMilliseconds;
            image.stats.uploadMilliseconds = total.uploadMilliseconds;
            return image;
        }
        Require(std::chrono::steady_clock::now() < deadline, "Background meshing did not settle within ten seconds");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void Box(meshing::Map& map, int x0, int y0, int z0, int x1, int y1, int z1) {
    for (int z = z0; z < z1; ++z)
        for (int x = x0; x < x1; ++x)
            for (int y = y0; y < y1; ++y) map.SetVoxel(x, y, z, 1);
}

void CheckRendererLifetimes(meshing::Camera const& camera, Pixel background) {
    meshing::Map world(64, 32, 32);
    Box(world, 28, 1, 12, 36, 12, 20);
    meshing::VoxelRenderer renderer;
    Render(renderer, world, camera, 320, 240);
    world.SetVoxel(31, 1, 16, 0);
    renderer.Render(world, camera, 320, 240, false);
    Require(renderer.Stats().pendingTaskCount == 2, "World-switch check did not start pending edits");
    world = meshing::Map(32, 32, 32); // Reuse the Map object and renderer with a different world.
    auto switched = ReadFrame(renderer.Render(world, camera, 320, 240, false), 320, 240);
    auto discarded = renderer.Stats().discardedChunkCount;
    Require(switched.Colored(background) == 0 && renderer.Stats().vertexCount == 0,
        "Switching worlds retained the old world's GPU mesh");
    auto settled = Render(renderer, world, camera, 320, 240);
    Require(discarded + settled.stats.discardedChunkCount == 2,
        "Switching worlds accepted or lost an old world's pending result");
    Require(settled.stats.discardedChunkTotal == 2,
        "Switching worlds reset the renderer's cumulative discarded-result count");
    world.SetVoxel(16, 4, 16, 1);
    auto replacement = Render(renderer, world, camera, 320, 240);
    Require(replacement.stats.vertexCount == 36, "Replacement world did not build independently");
    Require(replacement.stats.discardedChunkTotal == 2,
        "A replacement world's successful build changed the cumulative discarded-result count");
    for (int i = 0; i < 12; ++i) {
        meshing::VoxelRenderer leaving;
        leaving.Render(world, camera, 160, 100, false);
        Require(leaving.Stats().pendingTaskCount == 1 && leaving.Stats().meshedChunkCount == 0,
            "Exit check did not leave a CPU task awaiting completion");
        Require(leaving.Stats().discardedChunkTotal == 0, "A new renderer inherited another renderer's discarded count");
        // Destruction cancels and joins before the next renderer or GPU teardown.
    }
}

void CheckFaceDirections(std::filesystem::path const& outputDir, Pixel background) {
    meshing::Map cube(32, 32, 32);
    Box(cube, 12, 12, 12, 20, 20, 20);
    meshing::VoxelRenderer renderer;
    struct View { char const* name; meshing::Float3 eye, up; float brightness; };
    std::array<View, 6> views{ {
        { "xp", { 52, 16, 16 }, { 0, 1, 0 }, .75f },
        { "xn", { -20, 16, 16 }, { 0, 1, 0 }, .75f },
        { "yp", { 16, 52, 16 }, { 0, 0, 1 }, 1.f },
        { "yn", { 16, -20, 16 }, { 0, 0, 1 }, .25f },
        { "zp", { 16, 16, 52 }, { 0, 1, 0 }, .5f },
        { "zn", { 16, 16, -20 }, { 0, 1, 0 }, .5f },
    } };
    for (auto const& view : views) {
        meshing::Camera camera;
        camera.position = view.eye;
        camera.target = { 16, 16, 16 };
        camera.up = view.up;
        auto image = Render(renderer, cube, camera, 160, 160);
        std::size_t colored{};
        double total{};
        for (int y = 0; y < image.height; ++y) {
            for (int x = 0; x < image.width; ++x) {
                auto pixel = image.At(x, y);
                if (pixel == background) continue;
                ++colored;
                total += (pixel[0] + pixel[1] + pixel[2]) / 3.0;
            }
        }
        Require(colored > 200, std::format("Cube face {} is missing or culled", view.name));
        auto average = total / colored;
        Require(average >= view.brightness * 255.f * .65f - 3
            && average <= view.brightness * 255.f + 3,
            std::format("Cube face {} has incorrect directional brightness ({:.1f})", view.name, average));
        Require(renderer.Stats().meshedChunkCount == (&view == &views.front() ? 1 : 0),
            "Changing the camera unnecessarily rebuilt a chunk");
        image.Save(outputDir / std::format("axis_{}.ppm", view.name));
    }
}

void CheckDepth(std::filesystem::path const& outputDir, Pixel background) {
    meshing::Map nearMap(64, 32, 32), farMap(64, 32, 32), bothMap(64, 32, 32);
    Box(nearMap, 8, 6, 4, 12, 14, 12);
    Box(bothMap, 8, 6, 4, 12, 14, 12);
    Box(farMap, 40, 1, 0, 44, 19, 16);
    Box(bothMap, 40, 1, 0, 44, 19, 16);
    meshing::Camera camera;
    camera.position = { -27.25f, 10.35f, 8.17f };
    camera.target = { 32, 10.35f, 8.17f };
    meshing::VoxelRenderer nearRenderer, farRenderer, bothRenderer;
    auto nearImage = Render(nearRenderer, nearMap, camera, 320, 240);
    auto farImage = Render(farRenderer, farMap, camera, 320, 240);
    auto bothImage = Render(bothRenderer, bothMap, camera, 320, 240);
    nearImage.Save(outputDir / "depth_near.ppm");
    farImage.Save(outputDir / "depth_far.ppm");
    bothImage.Save(outputDir / "depth.ppm");
    std::size_t overlappingDistinctPixels{};
    for (int y = 0; y < bothImage.height; ++y) {
        for (int x = 0; x < bothImage.width; ++x) {
            auto nearPixel = nearImage.At(x, y), farPixel = farImage.At(x, y);
            if (nearPixel == background || farPixel == background || nearPixel == farPixel) continue;
            ++overlappingDistinctPixels;
            Require(bothImage.At(x, y) == nearPixel, "A distant chunk overwrote the nearer surface");
        }
    }
    std::println("meshing smoke: depth overlap={} nearColored={} farColored={}",
        overlappingDistinctPixels, nearImage.Colored(background), farImage.Colored(background));
    Require(overlappingDistinctPixels > 100, "Depth scene has insufficient distinguishable overlapping pixels");
    Require(bothRenderer.Stats().drawnChunkCount == 2, "Depth scene did not draw both chunks");
    std::println("meshing smoke: depth overlap checked at {} pixels", overlappingDistinctPixels);
}

void CheckOverlay(xx::GameBase& game, meshing::VoxelRenderer& renderer, meshing::Map& map,
    meshing::Camera const& camera, std::filesystem::path const& outputDir) {
    xx::FrameBuffer framebuffer;
    framebuffer.Init();
    auto target = xx::MakeShared<xx::GLTexture>();
    target->Make({ 128, 96 });
    std::array<std::uint8_t, 4> white{ 255, 255, 255, 255 };
    auto whiteTexture = xx::LoadGLTexture(white.data(), 1, 1, xx::GL_RGBA);
    xx::Data readback;
    framebuffer.DrawTo(target, xx::RGBA8{ 7, 11, 13, 255 }, [&] {
        game.Quad().Draw(&whiteTexture, { 0, 0, 1, 1 }, { -30, 0 }, .5f,
            { 20, 20 }, 0, 1, { 230, 20, 30, 255 });
        // This must flush the pending first quad and restore its render target,
        // viewport, blend, depth and rasterizer state for the following quad.
        renderer.Render(map, camera, 400, 260, false);
        game.Quad().Draw(&whiteTexture, { 0, 0, 1, 1 }, { 30, 0 }, .5f,
            { 20, 20 }, 0, 1, { 20, 230, 40, 255 });
    }, &readback);
    Require(readback.len == 128u * 96u * 4u, "Overlay GPU readback is incomplete");
    Image image{ 128, 96, { readback.buf, readback.buf + readback.len } };
    Require(image.At(34, 48) == Pixel{ 230, 20, 30, 255 }, "Pending 2D drawing was lost before voxel rendering");
    Require(image.At(94, 48) == Pixel{ 20, 230, 40, 255 }, "2D drawing failed after voxel rendering");
    Require(image.At(2, 2) == Pixel{ 7, 11, 13, 255 }, "Voxel rendering overwrote the caller's render target");
    image.Save(outputDir / "overlay.ppm");
}

struct DeviceCleanup {
    xx::GameBase& game;
    ~DeviceCleanup() {
        try { game.ShaderEnd(); } catch (...) { game.shader = nullptr; }
        game.shaderQuad.count = 0;
        game.shaderQuad.lastTexture = nullptr;
        game.shaderQuad.pipeline.Reset();
        xx::DX11Shutdown();
    }
};

} // namespace

int RunMeshingSmoke(xx::GameBase& game, std::filesystem::path const& outputDir) {
    try {
        std::filesystem::create_directories(outputDir);
        xx::Window window;
        xx::WindowDesc desc;
        desc.width = 640;
        desc.height = 400;
        desc.title = "meshing GPU smoke";
        desc.visible = false;
        desc.disableIME = true;
        Require(window.Create(desc), "Cannot create the hidden smoke window");
        Require(xx::DX11Init(window.NativeHandle(), desc.width, desc.height), "Cannot initialize D3D11 for smoke");
        DeviceCleanup cleanup{ game };
        game.designSize = { 640, 400 };
        game.SetWindowSize(game.designSize);
        game.GLBlendFunc();
        game.shaderQuad.Init();

        // These locals release every texture, pipeline and chunk buffer before
        // DeviceCleanup shuts down the device (also on failed assertions).
        meshing::Map map(64, 32, 64);
        meshing::VoxelRenderer renderer;
        meshing::Camera camera;
        camera.position = { 95, 61, -52 };
        camera.target = { 32, 4, 32 };
        auto initialEmpty = Render(renderer, map, camera, 640, 400);
        auto background = initialEmpty.At(0, 0);
        Require(initialEmpty.Colored(background) == 0, "Initial empty scene is not uniformly clear");
        Require(renderer.Stats().vertexCount == 0 && renderer.Stats().drawnChunkCount == 0,
            "An empty map produced geometry");

        for (int z = 0; z < 64; ++z) {
            for (int x = 0; x < 64; ++x) {
                int height = 3 + static_cast<int>((std::sin(x / 8.f) + 1) * 4)
                    + static_cast<int>((std::sin(z / 4.f) + 1) * 4);
                for (int y = 0; y < height; ++y) map.SetVoxel(x, y, z, 1);
            }
        }
        renderer.Render(map, camera, 640, 400, false);
        Require(renderer.Stats().meshedChunkCount == 0 && renderer.Stats().pendingTaskCount > 0
            && renderer.Stats().vertexCount == 0, "Initial Render did not defer meshing and upload");
        auto baseline = Render(renderer, map, camera, 640, 400);
        auto baselineStats = baseline.stats;
        auto colored = baseline.Colored(background);
        Require(colored > 1000, "Voxel terrain did not reach the GPU color target");
        Require(baselineStats.meshedChunkCount == 4 && baselineStats.drawnChunkCount == 4,
            "Terrain did not build and draw all four chunk buffers");
        Require(baselineStats.vertexCount > 0 && baselineStats.vertexCount % 6 == 0,
            "Invalid terrain vertex count");
        baseline.Save(outputDir / "baseline.ppm");

        auto stable = Render(renderer, map, camera, 640, 400);
        Require(stable.stats.meshedChunkCount == 0 && renderer.Stats().drawnChunkCount == 4,
            "A static frame rebuilt or lost a chunk buffer");
        Require(renderer.Stats().vertexCount == baselineStats.vertexCount && stable.rgba == baseline.rgba,
            "Static chunk buffers changed the rendered image");
        auto wireframe = Render(renderer, map, camera, 640, 400, true);
        std::size_t changedPixels{};
        for (int y = 0; y < wireframe.height; ++y)
            for (int x = 0; x < wireframe.width; ++x) changedPixels += wireframe.At(x, y) != baseline.At(x, y);
        Require(changedPixels > 100, "Wireframe mode did not change the GPU image");
        Require(wireframe.stats.meshedChunkCount == 0, "Wireframe toggle rebuilt CPU geometry");
        wireframe.Save(outputDir / "wireframe.ppm");

        for (int edit = 0; edit < 6; ++edit) {
            map.SetVoxel(31, 1, 16, static_cast<std::uint8_t>(edit % 2));
            auto width = 420 + edit * 17, height = 280 + edit * 11;
            auto edited = Render(renderer, map, camera, width, height);
            Require(edited.stats.meshedChunkCount == 2,
                "A boundary edit did not rebuild exactly its two adjacent chunks");
            auto repeated = Render(renderer, map, camera, width, height);
            Require(repeated.stats.meshedChunkCount == 0 && edited.rgba == repeated.rgba,
                "An edited or resized frame did not become stable");
            if (edit == 5) edited.Save(outputDir / "resized.ppm");
        }
        auto restored = Render(renderer, map, camera, 640, 400);
        Require(restored.rgba == baseline.rgba, "Restoring the edited voxel did not restore the baseline image");

        // Both versions are edited before the next completion poll, even if
        // workers have already finished. The old buffers remain drawable.
        auto const discardedBeforeEdit = renderer.Stats().discardedChunkTotal;
        map.SetVoxel(31, 1, 16, 0);
        auto inFlight = ReadFrame(renderer.Render(map, camera, 640, 400, false), 640, 400);
        Require(inFlight.rgba == baseline.rgba && renderer.Stats().meshedChunkCount == 0,
            "A pending edit replaced or removed the previous GPU mesh");
        map.SetVoxel(31, 1, 16, 1);
        auto latest = Render(renderer, map, camera, 640, 400);
        Require(latest.stats.discardedChunkCount == 2 && latest.stats.meshedChunkCount == 2
            && latest.rgba == baseline.rgba, "Stale edits were uploaded or failed to rebuild the latest revision");
        Require(latest.stats.discardedChunkTotal == discardedBeforeEdit + 2,
            "Stale results did not increment the cumulative discarded-result count exactly once");
        auto afterDiscard = Render(renderer, map, camera, 640, 400);
        Require(afterDiscard.stats.discardedChunkCount == 0
            && afterDiscard.stats.discardedChunkTotal == latest.stats.discardedChunkTotal,
            "A stable frame cleared or incremented the cumulative discarded-result count");
        CheckOverlay(game, renderer, map, camera, outputDir);
        CheckFaceDirections(outputDir, background);
        CheckDepth(outputDir, background);
        CheckRendererLifetimes(camera, background);

        for (int z = 0; z < 64; ++z)
            for (int x = 0; x < 64; ++x)
                for (int y = 0; y < 32; ++y) map.SetVoxel(x, y, z, 0);
        auto empty = Render(renderer, map, camera, 640, 400);
        Require(renderer.Stats().vertexCount == 0 && renderer.Stats().drawnChunkCount == 0,
            "Removing all voxels retained stale GPU geometry");
        Require(empty.Colored(background) == 0, "Empty rebuilt chunks left stale pixels");
        empty.Save(outputDir / "empty.ppm");
        Render(renderer, map, camera, 640, 400);
        Require(renderer.Stats().meshedChunkCount == 0, "An empty static frame rebuilt geometry");

        std::println("meshing smoke passed: chunks=4 vertices={} quads={} coloredPixels={} wireframeChanged={} mesh={:.3f}ms upload={:.3f}ms images={}",
            baselineStats.vertexCount, baselineStats.quadCount, colored, changedPixels,
            baselineStats.meshMilliseconds, baselineStats.uploadMilliseconds, outputDir.string());
        return 0;
    }
    catch (std::exception const& e) { std::println(std::cerr, "meshing smoke failed: {}", e.what()); }
    catch (std::string const& e) { std::println(std::cerr, "meshing smoke failed: {}", e); }
    catch (char const* e) { std::println(std::cerr, "meshing smoke failed: {}", e); }
    catch (...) { std::println(std::cerr, "meshing smoke failed: unknown exception"); }
    return 1;
}
