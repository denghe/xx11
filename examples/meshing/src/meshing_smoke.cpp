#include "pch.h"
#include "meshing_smoke.h"
#include "voxel_renderer.h"

#include <stdexcept>
#include <chrono>
#include <thread>
#include <algorithm>
#include <iomanip>

namespace {

using namespace xx::literals;
using Pixel = std::array<std::uint8_t, 4>;

Pixel ToPixel(xx::RGBA8 color) {
    return { color.r, color.g, color.b, color.a };
}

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
#if XX_DX_VERSION == 11
    D3D11_TEXTURE2D_DESC desc{};
    frame.tex->texture->GetDesc(&desc);
#else
    auto const desc = frame.tex->texture.GetDesc();
#endif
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
    int width, int height, bool wireframe = false, bool frustumCulling = true) {
    auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    meshing::RenderStats total;
    for (;;) {
        auto const& frame = renderer.Render(map, camera, width, height, wireframe, frustumCulling);
        auto const& stats = renderer.Stats();
        Require(stats.taskCapacity >= 1 && stats.taskCapacity <= 64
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
#if XX_DX_VERSION == 12
        xx::DX12Submit();
#endif
        Require(std::chrono::steady_clock::now() < deadline, "Background meshing did not settle within ten seconds");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void Box(meshing::Map& map, int x0, int y0, int z0, int x1, int y1, int z1) {
    for (int z = z0; z < z1; ++z)
        for (int x = x0; x < x1; ++x)
            for (int y = y0; y < y1; ++y) map.SetVoxel(x, y, z, 1);
}

#ifndef MESHING_LEGACY_RENDERER
void CheckFrustumCulling(std::filesystem::path const& outputDir, Pixel background) {
    meshing::Map map(192, 64, 192);
    for (int z = 0; z < 192; z += 32)
        for (int x = 0; x < 192; x += 32) Box(map, x + 8, 1, z + 8, x + 24, 28, z + 24);
    meshing::VoxelRenderer renderer;
    struct View {
        char const* name;
        meshing::Float3 eye, target;
        float nearPlane, farPlane, fov;
    };
    std::array<View, 7> views{{
        {"front", {96, 20, -48}, {96, 12, 96}, .1f, 2000.f, 60.f},
        {"side", {-48, 20, 96}, {96, 12, 96}, .1f, 2000.f, 60.f},
        {"away", {96, 20, -48}, {96, 20, -96}, .1f, 2000.f, 60.f},
        {"inside", {96, 20, 96}, {96, 20, 160}, .1f, 2000.f, 60.f},
        {"near", {96, 20, -8}, {96, 20, 100}, 24.f, 2000.f, 60.f},
        {"far", {96, 20, -8}, {96, 20, 100}, .1f, 80.f, 60.f},
        {"edges", {96, 16, -64}, {96, 16, 96}, .1f, 192.f, 90.f},
    }};
    for (auto const& view : views) {
        meshing::Camera camera;
        camera.position = view.eye;
        camera.target = view.target;
        camera.nearPlane = view.nearPlane;
        camera.farPlane = view.farPlane;
        camera.verticalFovDegrees = view.fov;
        for (bool wireframe : {false, true}) {
            auto off = Render(renderer, map, camera, 320, 320, wireframe, false);
            auto on = Render(renderer, map, camera, 320, 320, wireframe, true);
            Require(on.rgba == off.rgba, std::format("Frustum culling changed {} {} pixels", view.name, wireframe ? "wireframe" : "solid"));
            Require(on.stats.meshedChunkCount == 0 && !on.stats.pendingTaskCount,
                "Changing the camera or culling rebuilt static chunk meshes");
            Require(off.stats.drawnChunkCount == 36 && off.stats.culledChunkCount == 0
                && off.stats.drawnVertexCount == off.stats.vertexCount,
                "Disabling culling did not submit every resident mesh");
            Require(on.stats.drawnChunkCount + on.stats.culledChunkCount == 36
                && on.stats.drawnVertexCount <= off.stats.drawnVertexCount,
                "Culling statistics do not account for resident meshes");
            if (std::string_view(view.name) == "away") {
                Require(on.stats.drawnChunkCount == 0 && on.stats.culledChunkCount == 36
                    && on.Colored(background) == 0, "Chunks behind the camera were not culled");
            } else {
                Require(on.stats.drawnChunkCount > 0 && on.Colored(background) > 100,
                    "Culling test did not retain visible geometry");
            }
            if (!wireframe) {
                off.Save(outputDir / std::format("culling_{}_off.ppm", view.name));
                on.Save(outputDir / std::format("culling_{}_on.ppm", view.name));
                std::println("meshing culling: view={} chunks={}->{} draws={}->{} vertices={}->{} identical_pixels=true",
                    view.name, off.stats.drawnChunkCount, on.stats.drawnChunkCount,
                    off.stats.drawCallCount, on.stats.drawCallCount,
                    off.stats.drawnVertexCount, on.stats.drawnVertexCount);
            }
        }
    }
    // Visibility never gates result acceptance, dirty clearing, or admission.
    // Two edits straddle a submission, so the first result is stale even when
    // its worker has already completed before the second edit.
    meshing::Camera away;
    away.position = {96, 20, -48};
    away.target = {96, 20, -96};
    Render(renderer, map, away, 320, 320);
    map.SetVoxel(8, 4, 8, 0);
    renderer.Render(map, away, 320, 320, false);
    Require(renderer.Stats().pendingTaskCount == 1 && renderer.Stats().meshedChunkCount == 0
        && renderer.Stats().drawnChunkCount == 0, "Offscreen edit did not queue background work");
    map.SetVoxel(8, 4, 8, 1);
    auto rebuilt = Render(renderer, map, away, 320, 320);
    Require(rebuilt.stats.discardedChunkCount == 1 && rebuilt.stats.meshedChunkCount == 1
        && rebuilt.stats.pendingChunkCount == 0 && rebuilt.stats.drawnChunkCount == 0,
        "Offscreen edits lost stale-result rejection or failed to settle");
    away.target = {96, 12, 96};
    auto returned = Render(renderer, map, away, 320, 320);
    auto unculled = Render(renderer, map, away, 320, 320, false, false);
    Require(returned.stats.meshedChunkCount == 0 && returned.rgba == unculled.rgba,
        "Returning to an edited offscreen mesh rebuilt it or changed its visible result");
}
#endif

#if XX_DX_VERSION == 11
template<typename T>
T QueryResult(ID3D11DeviceContext* context, ID3D11Query* query) {
    T result{};
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    for (;;) {
        auto status = context->GetData(query, &result, sizeof(result), 0);
        if (status == S_OK) return result;
        Require(status == S_FALSE, "D3D11 benchmark query failed");
        Require(std::chrono::steady_clock::now() < deadline, "D3D11 benchmark query timed out");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

Microsoft::WRL::ComPtr<ID3D11Query> MakeQuery(D3D11_QUERY type) {
    Microsoft::WRL::ComPtr<ID3D11Query> query;
    D3D11_QUERY_DESC desc{type, 0};
    Require(SUCCEEDED(xx::DXGetDevice()->CreateQuery(&desc, &query)), "Cannot create D3D11 benchmark query");
    return query;
}
#endif

void CheckCullingBenchmark(std::filesystem::path const& outputDir) {
#if XX_DX_VERSION == 11
    auto device = xx::DXGetDevice();
    auto context = xx::DX11GetContext();
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC adapterDesc{};
    Require(SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&dxgiDevice)))
        && SUCCEEDED(dxgiDevice->GetAdapter(&adapter)) && SUCCEEDED(adapter->GetDesc(&adapterDesc)),
        "Cannot identify benchmark GPU");
    auto const featureLevel = device->GetFeatureLevel();
#else
    auto adapter = xx::DX12GetAdapter();
    DXGI_ADAPTER_DESC1 adapterDesc{};
    Require(adapter && SUCCEEDED(adapter->GetDesc1(&adapterDesc)),
        "Cannot identify benchmark GPU");
    auto const featureLevel = xx::DX12GetFeatureLevel();
#endif
    auto nameLength = WideCharToMultiByte(CP_UTF8, 0, adapterDesc.Description, -1, nullptr, 0, nullptr, nullptr);
    Require(nameLength > 0, "Cannot encode benchmark GPU name");
    std::string adapterName(static_cast<std::size_t>(nameLength), '\0');
    WideCharToMultiByte(CP_UTF8, 0, adapterDesc.Description, -1, adapterName.data(), nameLength, nullptr, nullptr);
    adapterName.pop_back();
    std::ofstream info(outputDir / "benchmark-info.txt");
#ifdef _DEBUG
    char const* configuration = "Debug";
#else
    char const* configuration = "Release";
#endif
#ifdef MESHING_LEGACY_RENDERER
    char const* implementation = "legacy";
    constexpr int modes = 1;
#else
    char const* implementation = "directxmath";
    constexpr int modes = 2;
#endif
    info << std::format("implementation={}\nconfiguration={}\nadapter={}\nfeature_level=0x{:x}\n"
        "resolution=640x400\nworld=256x128x256\nsamples=7\nframes_per_sample=20\n"
        "cpu=Render wall time; excludes build, warmup, readback and query wait\n"
        "gpu=timestamp elapsed over a 20-frame command batch; excludes query wait and Present\n",
        implementation, configuration, adapterName, static_cast<unsigned>(featureLevel));
    Require(static_cast<bool>(info), "Cannot write benchmark metadata");
    std::ofstream csv(outputDir / "culling-benchmark.csv");
    Require(static_cast<bool>(csv), "Cannot create benchmark output");
    csv << "implementation,view,culling,sample,frames,resident_chunks,draws,culled,drawn_vertices,resident_vertices,cpu_ms_per_frame,gpu_ms_per_frame,drawn_chunks\n";
    csv << std::fixed << std::setprecision(6);
    meshing::Map map(256, 128, 256);
    for (int z = 0; z < 256; ++z) for (int x = 0; x < 256; ++x) {
        int height = 8 + static_cast<int>((std::sin(z / 18.f) + 1.f) * 11.f)
            + static_cast<int>((std::sin(x / 14.f) + 1.f) * 11.f);
        for (int y = 0; y < height; ++y) map.SetVoxel(x, y, z, 1);
    }
    meshing::VoxelRenderer renderer;
    struct View { char const* name; meshing::Float3 eye, target; };
    std::array<View, 3> views{{
        {"wide", {368, 250, 368}, {128, 28, 128}},
        {"local", {128, 70, 128}, {128, 24, 240}},
        {"away", {368, 250, 368}, {600, 350, 600}},
    }};
#if XX_DX_VERSION == 11
    auto event = MakeQuery(D3D11_QUERY_EVENT);
    auto disjoint = MakeQuery(D3D11_QUERY_TIMESTAMP_DISJOINT);
    auto begin = MakeQuery(D3D11_QUERY_TIMESTAMP);
    auto end = MakeQuery(D3D11_QUERY_TIMESTAMP);
#else
    xx::DX12Timestamps timestamps;
    timestamps.Init(2);
    auto const frequency = timestamps.Frequency();
    Require(frequency != 0, "GPU timestamp frequency unavailable");
#endif
    for (auto const& view : views) {
        meshing::Camera camera;
        camera.position = view.eye;
        camera.target = view.target;
        auto reference = Render(renderer, map, camera, 640, 400, false, false);
        reference.Save(outputDir / std::format("benchmark_{}_off.ppm", view.name));
#ifndef MESHING_LEGACY_RENDERER
        auto culled = Render(renderer, map, camera, 640, 400, false, true);
        Require(culled.rgba == reference.rgba, "Culling changed the benchmark scene's pixels");
        culled.Save(outputDir / std::format("benchmark_{}_on.ppm", view.name));
        if (std::string_view(view.name) != "wide")
            Require(culled.stats.drawnChunkCount < reference.stats.drawnChunkCount,
                "Benchmark view did not reduce submitted chunks");
#endif
        std::array<std::vector<double>, 2> cpu, gpu;
        // Interleave enabled/disabled samples, reversing their order each round.
        // Warm up and drain the queue before every measured batch.
        for (int sample = 0; sample < 7; ++sample) for (int pass = 0; pass < modes; ++pass) {
            bool culling = modes == 2 && ((sample + pass) % 2 != 0);
            for (int frame = 0; frame < 12; ++frame) renderer.Render(map, camera, 640, 400, false, culling);
#if XX_DX_VERSION == 11
            context->End(event.Get());
            Require(QueryResult<BOOL>(context, event.Get()), "GPU benchmark event was not signaled");
            context->Begin(disjoint.Get());
            context->End(begin.Get());
#else
            xx::DX12WaitIdle();
            timestamps.Write(0);
#endif
            auto started = std::chrono::steady_clock::now();
            constexpr int frames = 20;
            for (int frame = 0; frame < frames; ++frame) renderer.Render(map, camera, 640, 400, false, culling);
            auto cpuMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() / frames;
#if XX_DX_VERSION == 11
            context->End(end.Get());
            context->End(disjoint.Get());
            auto timing = QueryResult<D3D11_QUERY_DATA_TIMESTAMP_DISJOINT>(context, disjoint.Get());
            auto first = QueryResult<UINT64>(context, begin.Get());
            auto last = QueryResult<UINT64>(context, end.Get());
            Require(!timing.Disjoint && timing.Frequency && last >= first, "GPU clock changed during benchmark sample");
            auto gpuMilliseconds = static_cast<double>(last - first) * 1000.0 / static_cast<double>(timing.Frequency) / frames;
#else
            timestamps.Write(1);
            timestamps.Resolve();
            xx::DX12Submit();
            UINT64 ticks[2]{};
            auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while (!timestamps.TryRead(ticks)) {
                Require(std::chrono::steady_clock::now() < deadline, "GPU benchmark timestamp read timed out");
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            Require(ticks[1] >= ticks[0], "Invalid GPU benchmark timestamps");
            auto gpuMilliseconds = static_cast<double>(ticks[1] - ticks[0]) * 1000.0 / static_cast<double>(frequency) / frames;
#endif
            auto const& stats = renderer.Stats();
            Require(!stats.pendingChunkCount && !stats.pendingTaskCount && !stats.meshedChunkCount
                && !stats.uploadMilliseconds && !stats.failedChunkCount, "Static benchmark unexpectedly rebuilt or uploaded a chunk");
            std::size_t culledCount{};
            auto drawnVertices = stats.vertexCount;
            auto draws = stats.drawnChunkCount;
#ifndef MESHING_LEGACY_RENDERER
            culledCount = stats.culledChunkCount;
            drawnVertices = stats.drawnVertexCount;
            draws = stats.drawCallCount;
            Require(draws <= stats.drawnChunkCount && (draws != 0) == (drawnVertices != 0),
                "Draw calls do not match visible geometry");
#endif
            csv << implementation << ',' << view.name << ',' << culling << ',' << sample << ',' << frames
                << ',' << stats.chunkCount << ',' << draws << ',' << culledCount
                << ',' << drawnVertices << ',' << stats.vertexCount << ',' << cpuMilliseconds << ',' << gpuMilliseconds
                << ',' << stats.drawnChunkCount << '\n';
            Require(static_cast<bool>(csv), "Cannot write benchmark sample");
            cpu[culling].push_back(cpuMilliseconds);
            gpu[culling].push_back(gpuMilliseconds);
        }
        for (int mode = 0; mode < modes; ++mode) {
            std::sort(cpu[mode].begin(), cpu[mode].end());
            std::sort(gpu[mode].begin(), gpu[mode].end());
            std::println("meshing benchmark: implementation={} view={} culling={} cpu_median={:.4f}ms gpu_median={:.4f}ms",
                implementation, view.name, mode, cpu[mode][3], gpu[mode][3]);
        }
    }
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
    auto white = ToPixel(0xFFFFFF_rgb);
    auto whiteTexture = xx::LoadGLTexture(white.data(), 1, 1, xx::GL_RGBA);
    xx::Data readback;
    framebuffer.DrawTo(target, 0x070B0D_rgb, [&] {
        game.Quad().Draw(&whiteTexture, { 0, 0, 1, 1 }, { -30, 0 }, .5f,
            { 20, 20 }, 0, 1, 0xE6141E_rgb);
        // This must flush the pending first quad and restore its render target,
        // viewport, blend, depth and rasterizer state for the following quad.
        renderer.Render(map, camera, 400, 260, false);
        game.Quad().Draw(&whiteTexture, { 0, 0, 1, 1 }, { 30, 0 }, .5f,
            { 20, 20 }, 0, 1, 0x14E628_rgb);
    }, &readback);
    Require(readback.len == 128u * 96u * 4u, "Overlay GPU readback is incomplete");
    Image image{ 128, 96, { readback.buf, readback.buf + readback.len } };
    Require(image.At(34, 48) == ToPixel(0xE6141E_rgb), "Pending 2D drawing was lost before voxel rendering");
    Require(image.At(94, 48) == ToPixel(0x14E628_rgb), "2D drawing failed after voxel rendering");
    Require(image.At(2, 2) == ToPixel(0x070B0D_rgb), "Voxel rendering overwrote the caller's render target");
    image.Save(outputDir / "overlay.ppm");
}

struct DeviceCleanup {
    xx::GameBase& game;
    ~DeviceCleanup() {
        try { game.ShaderEnd(); } catch (...) { game.shader = nullptr; }
        game.shaderQuad.count = 0;
        game.shaderQuad.lastTexture = nullptr;
        game.shaderQuad.pipeline.Reset();
        xx::DXShutdown();
    }
};

} // namespace

int RunMeshingSmoke(xx::GameBase& game, std::filesystem::path const& outputDir) {
    try {
        std::filesystem::create_directories(outputDir);
        xx::SystemWindow window;
        xx::SystemWindowDesc desc;
        desc.width = 640;
        desc.height = 400;
        desc.title = "meshing GPU smoke";
        desc.visible = false;
        desc.disableIME = true;
        Require(window.Create(desc), "Cannot create the hidden smoke window");
        Require(xx::DXInit(window.NativeHandle(), desc.width, desc.height), "Cannot initialize Direct3D for smoke");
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

#ifndef MESHING_LEGACY_RENDERER
        CheckFrustumCulling(outputDir, background);
#endif
        CheckCullingBenchmark(outputDir);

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

int RunMeshingLoadBenchmark(xx::GameBase& game, std::filesystem::path const& outputDir) {
    try {
        using Clock = std::chrono::steady_clock;
        auto const milliseconds = [](auto start) {
            return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        };
        std::filesystem::create_directories(outputDir);
        xx::SystemWindow window;
        xx::SystemWindowDesc desc;
        desc.width = 640; desc.height = 400;
        desc.title = "meshing load benchmark";
        desc.visible = false; desc.disableIME = true;
        Require(window.Create(desc), "Cannot create the hidden benchmark window");
        Require(xx::DXInit(window.NativeHandle(), desc.width, desc.height), "Cannot initialize Direct3D for benchmark");
        DeviceCleanup cleanup{game};
        game.designSize = {640, 400};
        game.SetWindowSize(game.designSize);
        game.GLBlendFunc();
        game.shaderQuad.Init();

        auto const started = Clock::now();
        meshing::Map map(4096, 512, 4096);
        {
            std::array<int, 4096> heightX, heightZ;
            for (int x = 0; x < 4096; ++x)
                heightX[x] = static_cast<int>((std::sin(x / 14.f) + 1.f) * 11.f);
            for (int z = 0; z < 4096; ++z)
                heightZ[z] = 8 + static_cast<int>((std::sin(z / 18.f) + 1.f) * 11.f);
            std::vector<int> heights(4096u * 4096u);
            for (int z = 0; z < 4096; ++z) for (int x = 0; x < 4096; ++x)
                heights[x + z * 4096u] = heightX[x] + heightZ[z];
            map.InitializeHeightmap(heights);
        }
        auto const initializeMs = milliseconds(started);
        meshing::VoxelRenderer renderer;
        meshing::Camera camera;
        camera.position = {5888, 4000, 5888};
        camera.target = {2048, 0, 2048};
        camera.nearPlane = 1.6f; camera.farPlane = 32000;
        auto const meshStarted = Clock::now();
        auto const deadline = meshStarted + std::chrono::minutes(3);
        std::size_t frames{}, meshed{};
        double meshMs{}, uploadMs{}, maxRenderMs{};
        for (;;) {
            auto const renderStarted = Clock::now();
            auto const& frame = renderer.Render(map, camera, 640, 400, false);
            maxRenderMs = std::max(maxRenderMs, milliseconds(renderStarted));
            auto const& stats = renderer.Stats();
            ++frames;
            meshed += stats.meshedChunkCount;
            meshMs += stats.meshMilliseconds;
            uploadMs += stats.uploadMilliseconds;
            Require(!stats.failedChunkCount, "Full-map construction or GPU upload failed");
            Require(Clock::now() < deadline, "Full-map construction exceeded three minutes");
            if (stats.pendingChunkCount || stats.pendingTaskCount) {
#if XX_DX_VERSION == 12
                xx::DX12Submit();
#endif
                continue;
            }
            auto const settledMs = milliseconds(meshStarted);
            Require(meshed == map.ResidentChunkIndices().size(), "Some terrain chunks were skipped or rebuilt");
            auto image = ReadFrame(frame, 640, 400);
            Require(image.Colored(image.At(0, 0)) > 1000, "Full-map image contains no visible terrain");
            image.Save(outputDir / "terrain.ppm");
            auto const report = std::format(
                "world=4096x512x4096\nresolution=640x400\npresent=false\n"
                "initialize_ms={:.3f}\nmesh_and_upload_ms={:.3f}\ntotal_ms={:.3f}\n"
                "frames={}\nchunks={}\nvertices={}\nworker_mesh_ms={:.3f}\n"
                "upload_ms={:.3f}\nmax_render_ms={:.3f}\n",
                initializeMs, settledMs, initializeMs + settledMs, frames, stats.chunkCount,
                stats.vertexCount, meshMs, uploadMs, maxRenderMs);
            std::ofstream out(outputDir / "load-benchmark.txt");
            out << report;
            out.close();
            Require(static_cast<bool>(out), "Cannot write load benchmark report");
            std::print("{}", report);
            return 0;
        }
    } catch (std::exception const& error) {
        std::println(std::cerr, "meshing load benchmark failed: {}", error.what());
    }
    return 1;
}
