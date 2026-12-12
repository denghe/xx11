// Deterministic public-API capture for the GPU FBX baker. Run the same executable
// sources before and after a math change; compare the raw RGBA output, not timing.
#include "fbx_gpu_frame_baker.h"
#include <fstream>
#include <map>

namespace {
    using Baker = FbxGpuFrameBaker;

    struct CaptureCase {
        std::string name;
        std::filesystem::path model;
        bool live{};
        uint32_t frame{};
        double time{};
        Baker::Options options{};
        Baker::Transform transform{};
    };

    void Check(bool condition, std::string_view message) {
        if (!condition) throw std::runtime_error(std::string(message));
    }

    void WriteFile(std::filesystem::path const& path, void const* data, size_t length) {
        std::ofstream file(path, std::ios::binary);
        file.write(static_cast<char const*>(data), static_cast<std::streamsize>(length));
        Check(static_cast<bool>(file), std::format("Cannot write {}", path.string()));
    }

    void WriteTransparencyFixture(std::filesystem::path const& directory) {
        // Overlapping batches exercise transparent-distance sorting and blending.
        // Normals are intentionally omitted to exercise importer-generated normals.
        constexpr std::string_view obj =
            "mtllib transparency.mtl\n"
            "o transparent_layers\n"
            "v -1 -1 0\nv 1 -1 0\nv 0 1 0\n"
            "v -0.8 -0.8 0.4\nv 1.2 -0.8 0.4\nv 0.2 1.2 0.4\n"
            "usemtl red\nf 1 2 3\nusemtl blue\nf 4 5 6\n";
        constexpr std::string_view mtl =
            "newmtl red\nKd 1 0.1 0.1\nd 0.55\n"
            "newmtl blue\nKd 0.1 0.2 1\nd 0.65\n";
        WriteFile(directory / "transparency.obj", obj.data(), obj.size());
        WriteFile(directory / "transparency.mtl", mtl.data(), mtl.size());
    }

    std::vector<CaptureCase> MakeCases(std::filesystem::path const& resources,
        std::filesystem::path const& output) {
        std::vector<CaptureCase> cases;
        auto add = [&](std::string name, std::filesystem::path model, bool live = false) -> CaptureCase& {
            auto& c = cases.emplace_back();
            c.name = std::move(name);
            c.model = std::move(model);
            c.live = live;
            c.options.width = c.options.height = 256;
            c.options.msaaSamples = 1;
            c.options.camera.verticalFovDegrees = 42.f;
            c.options.camera.nearPlane = 0.05f;
            c.options.camera.farPlane = 10000.f;
            c.options.camera.frameMargin = 1.2f;
            return c;
        };
        auto rotate = resources / "cube_rotate.fbx";
        auto scale = resources / "cube_scale.fbx";
        auto mage = resources / "mage.fbx";
        add("rotate_bake_0_msaa1", rotate);
        auto& rotate4 = add("rotate_bake_7_msaa4", rotate);
        rotate4.frame = 7; rotate4.options.msaaSamples = 4;
        auto& xyz = add("rotate_bake_5_xyz", rotate);
        xyz.frame = 5; xyz.transform.rotationDegrees = { 23.f, -37.f, 61.f };
        auto& nonuniform = add("rotate_bake_9_nonuniform", rotate);
        nonuniform.frame = 9; nonuniform.transform.scale = { 1.7f, 0.65f, 1.2f };
        auto& live = add("rotate_live_xyz_translation", rotate, true);
        live.time = 0.375; live.transform.rotationDegrees = { 23.f, -37.f, 61.f };
        live.transform.translation = { 3.f, -2.f, 4.f };
        auto& manual = add("rotate_manual_camera", rotate);
        manual.frame = 5; manual.options.camera.autoFrame = false;
        manual.options.camera.position = { 70.f, 50.f, 90.f };
        manual.options.camera.target = { 0.f, 0.f, 5.f };
        manual.options.camera.aspectRatio = 1.5f;
        add("scale_bake_0_msaa1", scale);
        auto& scaleNonuniform = add("scale_bake_9_nonuniform", scale);
        scaleNonuniform.frame = 9; scaleNonuniform.transform.scale = { 1.3f, 0.7f, 1.6f };
        auto& mirror = add("scale_live_mirror_xyz", scale, true);
        mirror.time = 0.625; mirror.transform.scale = { -1.1f, 0.8f, 1.4f };
        mirror.transform.rotationDegrees = { -17.f, 41.f, 13.f };
        add("mage_live_0_auto", mage, true);
        auto& general = add("mage_live_0_general", mage, true);
        general.options.shaderMode = Baker::ShaderMode::General;
        auto& animated = add("mage_live_0375_msaa4_auto", mage, true);
        animated.time = 0.375; animated.options.msaaSamples = 4;
        auto& animatedGeneral = add("mage_live_0375_msaa4_general", mage, true);
        animatedGeneral.time = 0.375; animatedGeneral.options.msaaSamples = 4;
        animatedGeneral.options.shaderMode = Baker::ShaderMode::General;
        auto& transformedMage = add("mage_bake_7_xyz_nonuniform", mage);
        transformedMage.frame = 7; transformedMage.transform.rotationDegrees = { 19.f, -31.f, 47.f };
        transformedMage.transform.scale = { 0.8f, 1.3f, 1.1f };
        add("transparent_generated_normals", output / "transparency.obj");
        auto& transparent = add("transparent_mirror_msaa4", output / "transparency.obj");
        transparent.options.msaaSamples = 4;
        transparent.transform.scale = { -1.2f, 0.75f, 1.1f };
        transparent.transform.rotationDegrees = { 12.f, 25.f, -18.f };
        return cases;
    }

    size_t Capture(std::filesystem::path const& output, CaptureCase const& c, xx::Frame const& frame) {
        Check(static_cast<bool>(frame), "Baker returned an empty frame");
        xx::Data rgba;
        xx::GLFrameBufferSaveTo(rgba, *frame.tex, 0, 0, c.options.width, c.options.height);
        Check(rgba.len == size_t(c.options.width) * c.options.height * 4, "Unexpected readback size");
        WriteFile(output / (c.name + ".rgba"), rgba.buf, rgba.len);
        size_t covered{};
        std::ofstream ppm(output / (c.name + ".ppm"), std::ios::binary);
        ppm << "P6\n" << c.options.width << ' ' << c.options.height << "\n255\n";
        for (size_t i = 0; i < rgba.len; i += 4) {
            covered += rgba.buf[i + 3] != 0;
            ppm.write(reinterpret_cast<char const*>(rgba.buf + i), 3);
        }
        Check(static_cast<bool>(ppm), "Cannot write preview image");
        Check(covered >= 16, std::format("{} produced no useful geometry", c.name));
        return covered;
    }

    void CheckInvalidInputs(Baker& baker, std::ostream& manifest) {
        auto rejected = [&](std::string_view name, auto&& fn) {
            bool invalid{};
            try { fn(); }
            catch (std::invalid_argument const&) { invalid = true; }
            Check(invalid, std::format("{} was not rejected with invalid_argument", name));
            manifest << "    \"" << name << "\": true,\n";
        };
        Baker::Options options;
        options.width = options.height = 32; options.msaaSamples = 1;
        rejected("zero_scale", [&] {
            Baker::Transform transform; transform.scale.x = 0.f;
            (void)baker.BakeFrame(0, options, transform);
        });
        rejected("zero_camera_up", [&] {
            auto o = options; o.camera.up = {};
            (void)baker.BakeFrame(0, o);
        });
        rejected("coincident_camera", [&] {
            auto o = options; o.camera.autoFrame = false; o.camera.position = o.camera.target;
            (void)baker.BakeFrame(0, o);
        });
        rejected("collinear_camera_up", [&] {
            auto o = options; o.camera.autoFrame = false;
            o.camera.position = { 0.f, 1.f, 0.f }; o.camera.up = { 0.f, 1.f, 0.f };
            (void)baker.BakeFrame(0, o);
        });
        rejected("nan_light", [&] {
            auto o = options; o.lightDirection.x = std::numeric_limits<float>::quiet_NaN();
            (void)baker.BakeFrame(0, o);
        });
        // These positive values satisfy the baker's existing public contract but
        // sit within DirectXMath's stricter Debug assertion thresholds.
        auto tinyAspect = options; tinyAspect.camera.aspectRatio = 0.000001f;
        (void)baker.BakeFrame(0, tinyAspect);
        manifest << "    \"tiny_positive_aspect_accepted\": true,\n";
        auto narrowClip = options;
        narrowClip.camera.nearPlane = 1.f; narrowClip.camera.farPlane = 1.000004f;
        (void)baker.BakeFrame(0, narrowClip);
        manifest << "    \"narrow_positive_clip_accepted\": true\n";
    }
}

int main(int argc, char** argv) try {
    if (argc != 3) {
        std::cerr << "Usage: fbx_math_regression <output-directory> <examples/window-directory>\n";
        return 2;
    }
    auto output = std::filesystem::absolute(argv[1]);
    auto resources = std::filesystem::absolute(argv[2]) / "res" / "fbx";
    std::filesystem::create_directories(output);
    Check(!std::filesystem::exists(output / "manifest.json"),
        "Output already contains a manifest; choose a fresh directory to preserve the baseline");
    WriteTransparencyFixture(output);
    xx::SystemWindow window;
    xx::SystemWindowDesc desc;
    desc.width = desc.height = 256; desc.visible = false;
    desc.title = "FBX deterministic regression";
    Check(window.Create(desc), "Cannot create hidden regression window");
    xx::GameBase game;
    game.SetWindowSize({ 256.f, 256.f });
    xx::DX11OutputConfig outputConfig;
    outputConfig.mode = xx::DX11OutputMode::SDR;
    Check(xx::DX11Init(window.NativeHandle(), desc.width, desc.height, outputConfig), "DX11Init failed");
    game.GLViewport(); game.GLBlendFunc();
    std::ofstream manifest(output / "manifest.json");
    Check(static_cast<bool>(manifest), "Cannot create manifest");
    manifest << "{\n  \"schema\": 1,\n  \"format\": \"RGBA8-top-left\",\n  \"cases\": [\n";
    std::map<std::filesystem::path, std::unique_ptr<Baker>> bakers;
    auto cases = MakeCases(resources, output);
    for (size_t i = 0; i < cases.size(); ++i) {
        auto const& c = cases[i];
        auto& baker = bakers[c.model];
        if (!baker) {
            baker = std::make_unique<Baker>();
            Baker::BakeOptions options;
            options.maxFrames = 12; options.render = c.options;
            auto animation = c.model.extension() == ".obj" || c.model.filename() == "mage.fbx" ? "" : "Take 001";
            baker->Load(c.model, animation, options);
        }
        xx::Frame frame;
        if (c.live) { baker->Seek(c.time); frame = baker->RenderFrame(c.options, c.transform); }
        else frame = baker->BakeFrame(c.frame, c.options, c.transform);
        auto covered = Capture(output, c, frame);
        manifest << std::format("    {{\"name\":\"{}\",\"width\":{},\"height\":{},\"api\":\"{}\",\"frame\":{},\"time\":{},\"coveredPixels\":{}}}{}\n",
            c.name, c.options.width, c.options.height, c.live ? "RenderFrame" : "BakeFrame", c.frame, c.time,
            covered, i + 1 == cases.size() ? "" : ",");
        std::cout << std::format("Captured {}: {} covered pixels\n", c.name, covered);
        std::cout.flush();
    }
    manifest << "  ],\n  \"checks\": {\n";
    CheckInvalidInputs(*bakers.at(resources / "cube_rotate.fbx"), manifest);
    manifest << "  }\n}\n";
    manifest.close();
    Check(static_cast<bool>(manifest), "Cannot finish manifest");
    std::cout << "All deterministic FBX captures and input checks passed\n";
    return 0;
}
catch (std::exception const& e) { std::cerr << e.what() << '\n'; return 1; }
catch (std::string const& e) { std::cerr << e << '\n'; return 1; }
catch (...) { std::cerr << "Unknown FBX regression failure\n"; return 1; }
