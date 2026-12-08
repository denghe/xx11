// Include the implementation once to exercise the actual private math helpers.
// This target must not separately compile fbx_gpu_frame_baker.cpp.
#include "../../examples/window/src/fbx_gpu_frame_baker.cpp"
#include "fbx_math_reference.h"
#include <bit>
#include <iomanip>
#include <iostream>
#include <limits>

namespace dx = DirectX;
namespace reference = fbx_math_reference;

namespace {

struct Checks {
    size_t cases{}, values{}, failures{};
    float maxAbsolute{}, maxRelative{};

    void Require(bool pass, std::string const& label) {
        ++values;
        if (pass) return;
        ++failures;
        if (failures <= 20) std::cerr << "FAIL " << label << '\n';
    }
    void Scalar(float actual, float expected, std::string const& label) {
        if (!std::isfinite(actual) || !std::isfinite(expected)) {
            Require((std::isnan(actual) && std::isnan(expected)) || actual == expected, label);
            return;
        }
        float absolute = std::abs(actual - expected);
        float magnitude = std::max(std::abs(actual), std::abs(expected));
        maxAbsolute = std::max(maxAbsolute, absolute);
        if (magnitude > 1e-7f) maxRelative = std::max(maxRelative, absolute / magnitude);
        bool pass = absolute <= 1e-5f + 1e-5f * magnitude;
        if (!pass && failures < 20) {
            std::cerr << "  " << std::setprecision(9) << actual << " != " << expected << '\n';
        }
        Require(pass, label);
    }
    void Vector(dx::FXMVECTOR actual, reference::Vec3 expected, std::string const& label) {
        dx::XMFLOAT3 stored{};
        dx::XMStoreFloat3(&stored, actual);
        Scalar(stored.x, expected.x, label + ".x");
        Scalar(stored.y, expected.y, label + ".y");
        Scalar(stored.z, expected.z, label + ".z");
    }
    void Float4(dx::XMFLOAT4 const& actual, dx::XMFLOAT4 const& expected, std::string const& label) {
        Scalar(actual.x, expected.x, label + ".x");
        Scalar(actual.y, expected.y, label + ".y");
        Scalar(actual.z, expected.z, label + ".z");
        Scalar(actual.w, expected.w, label + ".w");
    }
    void Matrix(dx::FXMMATRIX actual, reference::Matrix4 const& expected, std::string const& label) {
        dx::XMFLOAT4X4 stored{};
        dx::XMStoreFloat4x4(&stored, actual);
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                Scalar(stored.m[r][c], expected.m[r][c], label + "[" + std::to_string(r) + "][" + std::to_string(c) + "]");
            }
        }
    }
    template<class Expected, class Actual>
    void VectorCall(std::string const& label, Expected expectedCall, Actual actualCall) {
        ++cases;
        reference::Vec3 expected{};
        bool expectedReject{};
        try { expected = expectedCall(); }
        catch (std::invalid_argument const&) { expectedReject = true; }
        dx::XMVECTOR actual = dx::XMVectorZero();
        bool actualReject{};
        try { actual = actualCall(); }
        catch (std::invalid_argument const&) { actualReject = true; }
        Require(expectedReject == actualReject, label + ".rejection");
        if (!expectedReject && !actualReject) Vector(actual, expected, label);
    }
};

dx::XMVECTOR Load(reference::Vec3 v) { return dx::XMVectorSet(v.x, v.y, v.z, 0.f); }
Vec3 Stored(reference::Vec3 v) { return { v.x, v.y, v.z }; }

// The baker receives options and vertices at run time. MSVC can otherwise fold
// inline scalar sin/cos on test constants differently from the runtime CRT,
// especially for 1e20-degree inputs under /fp:fast. Feed both paths identical
// runtime floats without changing the frozen reference's operations.
reference::Vec3 RuntimeVector(reference::Vec3 v) {
    volatile float x = v.x, y = v.y, z = v.z;
    return { x, y, z };
}

void CheckModels(Checks& check) {
    struct TransformInput { reference::Vec3 scale, degrees, translation; };
    TransformInput const transforms[] = {
        { { 1, 1, 1 }, {}, {} },
        { { 1.2f, 0.7f, 2.1f }, { 23, -47, 81 }, { -2, 3, 0.5f } },
        { { -1.2f, 0.7f, 2.1f }, { 37, 91, -29 }, { 2, -3, -0.5f } },
        { { -1, -2, 3 }, { 1080, -720, 450 }, { 1, 2, 3 } },
        { { 2, 0.5f, -1 }, { 1e20f, -1e20f, 3e19f }, { -4, 2, 5 } },
        { { -1e-6f, 2, 3 }, { 180, 90, 270 }, { 1, 2, 3 } },
    };
    reference::Vec3 const points[] = { { 1, 2, 3 }, { -0.31f, 4.1f, -2.7f }, {} };
    for (size_t transformIndex = 0; transformIndex < std::size(transforms); ++transformIndex) {
        auto input = transforms[transformIndex];
        input.scale = RuntimeVector(input.scale);
        input.degrees = RuntimeVector(input.degrees);
        input.translation = RuntimeVector(input.translation);
        FbxGpuFrameBaker::Options options;
        options.modelScale = Stored(input.scale);
        options.modelRotationDegrees = Stored(input.degrees);
        options.modelOffset = Stored(input.translation);
        auto model = MakeModelTransform(options);
        for (size_t pointIndex = 0; pointIndex < std::size(points); ++pointIndex) {
            auto p = RuntimeVector(points[pointIndex]);
            auto label = "model[" + std::to_string(transformIndex) + "][" + std::to_string(pointIndex) + "]";
            ++check.cases;
			check.Vector(TransformModelPosition(model, Load(p)),
                reference::ModelPosition(p, input.scale, input.degrees, input.translation), label + " position");
            check.VectorCall(label + " normal", [&] {
                return reference::ModelNormal(p, input.scale, input.degrees);
            }, [&] {
                return NormalizeVector(dx::XMVector3TransformNormal(Load(p), model.normal), "scaled normal");
            });
        }
    }
}

void CheckNormalization(Checks& check) {
    float const infinity = std::numeric_limits<float>::infinity();
    float const nan = std::numeric_limits<float>::quiet_NaN();
    reference::Vec3 const inputs[] = {
        {}, { 1, 2, -3 }, { 1e-8f, 0, 0 },
        { std::nextafter(1e-8f, 0.f), 0, 0 },
        { std::nextafter(1e-8f, infinity), 0, 0 },
        { 1e-30f, 0, 0 }, { infinity, 1, 0 }, { nan, 1, 0 },
        { std::numeric_limits<float>::max(), 1, 0 }, { 1e10f, -2e10f, 3e10f },
    };
    for (auto p : inputs) {
        check.VectorCall("normalize", [&] { return reference::Normalize(p); }, [&] {
            return NormalizeVector(Load(p), "reference");
        });
    }
}

void CheckNodeNormals(Checks& check) {
    float const det = 1e-10f;
    std::array<ufbx_matrix, 8> matrices{};
    for (auto& m : matrices) m = ufbx_identity_matrix;
    matrices[1].cols[0].x = -1.5; matrices[1].cols[1].y = 0.7; matrices[1].cols[2].z = 2.3;
    matrices[2].cols[0] = { 1.2, 0.3, -0.2 }; matrices[2].cols[1] = { -0.4, 0.8, 0.1 }; matrices[2].cols[2] = { 0.6, -0.2, 1.7 };
    matrices[3].cols[0].x = 0;
    matrices[4].cols[0].x = std::nextafter(det, 0.f);
    matrices[5].cols[0].x = det;
    matrices[6].cols[0].x = std::nextafter(det, std::numeric_limits<float>::infinity());
    matrices[7].cols[0].x = -det;
    ufbx_vec3 const normals[] = { { 0.31, 0.67, -0.24 }, { 1, 0, 0 } };
    for (size_t i = 0; i < matrices.size(); ++i) {
        auto const& m = matrices[i];
        auto transform = MakeNodeNormalTransform(m);
        if (i >= 3) check.Require(transform.singular == (i == 3 || i == 4), "node determinant threshold");
        for (auto normal : normals) {
            check.VectorCall("node normal", [&] { return reference::TransformNormal(m, normal); }, [&] {
                return TransformNormal(transform, m, normal);
            });
        }
    }
    // Keep ufbx's double arithmetic before converting world positions to float.
    auto m = ufbx_identity_matrix;
    m.cols[3] = { -1e12, 1e12, -1e12 };
    auto p = ufbx_vec3{ 1e12 + 3.0, -1e12 + 5.0, 1e12 - 7.0 };
    ++check.cases;
    check.Vector(TransformPosition(m, p), reference::TransformPosition(m, p), "ufbx precision boundary");
}

void CheckProjections(Checks& check) {
    struct ProjectionInput { float fov, aspect, nearPlane, farPlane; };
    ProjectionInput const inputs[] = {
        { 0.785398185f, 1, 0.01f, 10000 },
        { 0.733038306f, 1.5f, 0.02f, 1000 },
        { 0.3f, 1e-5f, 0.01f, 100 },
        { 0.3f, std::nextafter(1e-5f, 0.f), 0.01f, 100 },
        { 0.3f, std::nextafter(1e-5f, 1.f), 0.01f, 100 },
        { 0.8f, 1, 1, std::nextafter(1.f, 2.f) },
        { 0.8f, 1, 1e-4f, 1.05e-4f },
        { 0.8f, 1, 1e20f, 2e20f },
    };
    for (auto input : inputs) {
        ++check.cases;
        check.Matrix(PerspectiveFovRH(input.fov, input.aspect, input.nearPlane, input.farPlane),
            reference::PerspectiveFovRH(input.fov, input.aspect, input.nearPlane, input.farPlane), "projection");
    }
}

struct ReferenceCamera { reference::Matrix4 vp; reference::Vec3 eye; };
ReferenceCamera CameraReference(FbxGpuFrameBaker::Options const& options, reference::Bounds3 const& bounds, float aspect) {
    auto const& camera = options.camera;
    auto fovY = camera.verticalFovDegrees * std::numbers::pi_v<float> / 180.f;
    auto target = reference::From(camera.target);
    auto eye = reference::From(camera.position);
    if (camera.autoFrame) {
        auto center = reference::Mul(reference::Add(bounds.min, bounds.max), 0.5f);
        auto radius = std::max(1e-4f, reference::Length(reference::Mul(reference::Sub(bounds.max, bounds.min), 0.5f)));
        target = reference::Add(center, reference::From(camera.target));
        auto direction = reference::Sub(reference::From(camera.position), reference::From(camera.target));
        if (reference::Length(direction) < 1e-6f) direction = { 4.f, 3.f, 6.f };
        direction = reference::Normalize(direction, "camera position");
        auto halfFovY = fovY * 0.5f;
        auto halfFovX = std::atan(std::tan(halfFovY) * aspect);
        auto limitingHalfFov = std::min(halfFovY, halfFovX);
        auto distance = radius * camera.frameMargin / std::sin(limitingHalfFov);
        eye = reference::Add(target, reference::Mul(direction, distance));
    }
    auto view = reference::LookAtRH(eye, target, reference::From(camera.up));
    auto projection = reference::PerspectiveFovRH(fovY, aspect, camera.nearPlane, camera.farPlane);
    return { reference::Multiply(view, projection), eye };
}

void CheckCameras(Checks& check) {
    reference::Bounds3 const referenceBounds{ { -3, -2, -1 }, { 7, 4, 9 } };
    Bounds3 const bounds{ Stored(referenceBounds.min), Stored(referenceBounds.max) };
    for (int i = 0; i < 8; ++i) {
        FbxGpuFrameBaker::Options options;
        options.camera.autoFrame = i < 5;
        if (i == 1) options.camera.position = options.camera.target;
        if (i == 2) { options.camera.target = { 1, 2, -1 }; options.camera.frameMargin = 0.75f; }
        if (i == 3) options.camera.up = { 0.2f, 1, 0.1f };
        if (i == 4) options.camera.verticalFovDegrees = 1.1f;
        if (i == 6) options.camera.position = options.camera.target;
        if (i == 7) { options.camera.target = {}; options.camera.position = { 0, 1, 0 }; options.camera.up = { 0, 1, 0 }; }
        float aspect = i == 2 ? 0.45f : 1.5f;
        ++check.cases;
        bool expectedReject{};
        ReferenceCamera expected{};
        try { expected = CameraReference(options, referenceBounds, aspect); }
        catch (std::invalid_argument const&) { expectedReject = true; }
        bool actualReject{};
        CameraConstants actual{};
        try { actual = MakeCameraConstants(options, bounds, aspect); }
        catch (std::invalid_argument const&) { actualReject = true; }
        auto label = "camera[" + std::to_string(i) + "]";
        check.Require(expectedReject == actualReject, label + " rejection");
        if (!expectedReject && !actualReject) {
            check.Matrix(dx::XMLoadFloat4x4(&actual.viewProjection), expected.vp, label + " VP");
            check.Vector(dx::XMLoadFloat4(&actual.cameraPosition), expected.eye, label + " position");
        }
    }
}

void CheckBounds(Checks& check) {
    auto nan = std::numeric_limits<float>::quiet_NaN();
    reference::Vec3 const points[] = {
        { nan, nan, nan }, { 0.f, -0.f, 2.f }, { -0.f, 0.f, 2.f },
        { -3.f, 4.f, -1.f }, { nan, -2.f, 8.f }, { 7.f, nan, nan },
    };
    reference::Bounds3 expected;
    Bounds3 actual;
    for (auto p : points) {
        ++check.cases;
        reference::AccumulateBounds(expected, p);
        AccumulateBounds(actual, Load(p));
        check.Vector(dx::XMLoadFloat3(&actual.min), expected.min, "bounds min");
        check.Vector(dx::XMLoadFloat3(&actual.max), expected.max, "bounds max");
        if (expected.min.x == 0 && actual.min.x == 0) {
            check.Require(std::bit_cast<uint32_t>(actual.min.x) == std::bit_cast<uint32_t>(expected.min.x), "bounds zero sign x");
        }
        if (expected.min.y == 0 && actual.min.y == 0) {
            check.Require(std::bit_cast<uint32_t>(actual.min.y) == std::bit_cast<uint32_t>(expected.min.y), "bounds zero sign y");
        }
    }
}

void CheckConstants(Checks& check) {
    FbxGpuFrameBaker::Options options;
    options.camera.autoFrame = false;
    options.lightDirection = { -0.7f, 0.3f, 0.4f };
    options.ambientColor = { 0.11f, 0.23f, 0.37f }; options.ambientIntensity = 0.41f;
    options.diffuseColor = { 0.43f, 0.59f, 0.67f }; options.diffuseIntensity = 0.73f;
    options.specularColor = { 0.79f, 0.83f, 0.97f }; options.specularIntensity = 0.31f;
    options.exposure = 1.37f;
    options.lightingEnabled = false; options.toneMapping = false;
    options.pointLightCount = 4;
    for (size_t i = 0; i < options.pointLights.size(); ++i) {
        auto f = static_cast<float>(i + 1);
        auto& light = options.pointLights[i];
        light.position = { f * 1.1f, f * -2.3f, f * 3.7f };
        light.color = { f * 0.13f, f * 0.29f, f * 0.47f };
        light.intensity = f * 0.61f; light.range = f * 5.3f;
    }
    auto constants = MakeCameraConstants(options, Bounds3{ { -1, -2, -3 }, { 4, 5, 6 } }, 1.5f);
    ++check.cases;
    auto p = options.camera.position;
    auto n = reference::Normalize(reference::From(options.lightDirection));
    check.Float4(constants.cameraPosition, { p.x, p.y, p.z, 0 }, "camera constants position");
    check.Float4(constants.lightDirection, { n.x, n.y, n.z, 0 }, "camera constants direction");
    check.Float4(constants.ambient, { 0.11f * 0.41f, 0.23f * 0.41f, 0.37f * 0.41f, 0 }, "camera constants ambient");
    check.Float4(constants.diffuse, { 0.43f * 0.73f, 0.59f * 0.73f, 0.67f * 0.73f, 0 }, "camera constants diffuse");
    check.Float4(constants.specular, { 0.79f, 0.83f, 0.97f, 0.31f }, "camera constants specular");
    check.Float4(constants.renderSettings, { 0, 1.37f, 0, 0 }, "camera constants render");
    check.Float4(constants.pointLightCount, { 4, 0, 0, 0 }, "camera constants count");
    for (size_t i = 0; i < options.pointLights.size(); ++i) {
        auto const& light = options.pointLights[i];
        auto label = "camera point[" + std::to_string(i) + "]";
        check.Float4(constants.pointLightPositionRange[i],
            { light.position.x, light.position.y, light.position.z, light.range }, label + " position/range");
        check.Float4(constants.pointLightColorIntensity[i],
            { light.color.x, light.color.y, light.color.z, light.intensity }, label + " color/intensity");
    }
    options.pointLightCount = 0;
    options.lightingEnabled = true; options.toneMapping = true;
    constants = MakeCameraConstants(options, Bounds3{ { -1, -2, -3 }, { 4, 5, 6 } }, 1.5f);
    ++check.cases;
    check.Float4(constants.pointLightCount, {}, "camera zero lights");
    check.Float4(constants.renderSettings, { 1, 1.37f, 1, 0 }, "camera enabled settings");
    for (size_t i = 0; i < options.pointLights.size(); ++i) {
        check.Float4(constants.pointLightPositionRange[i], {}, "camera unused light position");
        check.Float4(constants.pointLightColorIntensity[i], {}, "camera unused light color");
    }

    // No D3D resources are necessary to test material slots. A non-null GPU
    // holder is exactly the old EffectiveTextureMask eligibility condition.
    auto texture = std::make_shared<GpuTexture>();
    unsigned const masks[] = { 0, 1, 2, 4, 8, 16, 32, 64, 0x55, 0x7f };
    for (unsigned mask : masks) {
        DrawBatch batch;
        auto& surface = batch.surface;
        surface.baseColor = { 0.17f, 0.31f, 0.53f, 0.71f };
        surface.specular = { 0.23f, 0.41f, 0.67f, 0.89f };
        surface.emissive = { 0.37f, 0.59f, 0.79f, 0.97f };
        surface.roughness = -0.1f; surface.metalness = 1.2f; surface.opacity = 0.63f;
        for (size_t i = 0; i < surface.maps.size(); ++i) {
            surface.maps[i].enabled = (mask & (1u << i)) != 0;
            surface.maps[i].gpu = texture;
        }
        // Texture eligibility also requires a real holder, even if enabled.
        if (mask == 0) surface.maps[6].enabled = true, surface.maps[6].gpu.reset();
        for (unsigned mode = 0; mode < 3; ++mode) {
            options.useFbxMaterials = mode != 2;
            options.useFbxTextures = mode != 1;
            options.normalMapScale = 1.23f;
            options.alphaClip = true; options.alphaCutoff = 0.27f;
            auto actual = MakeMaterialConstants(batch, options);
            auto eligible = mode == 0 ? mask : 0u;
            ++check.cases;
            auto label = "material mask[" + std::to_string(mask) + "] mode[" + std::to_string(mode) + "]";
            check.Require(EffectiveTextureMask(surface, options) == eligible, label + " eligibility");
            check.Float4(actual.baseColor, mode == 2 ? dx::XMFLOAT4{ 1, 1, 1, 1 } : surface.baseColor, label + " baseColor");
            check.Float4(actual.specular, mode == 2 ? dx::XMFLOAT4{ 1, 1, 1, 1 } : surface.specular, label + " specular");
            check.Float4(actual.emissive, mode == 2 ? dx::XMFLOAT4{} : surface.emissive, label + " emissive");
            check.Float4(actual.surface, mode == 2
                ? dx::XMFLOAT4{ std::sqrt(2.f / (options.shininess + 2.f)), 0, 1, 1.23f }
                : dx::XMFLOAT4{ 0.04f, 1, 0.63f, 1.23f }, label + " surface");
            check.Float4(actual.maps0, { float(eligible & 1u), float((eligible >> 1) & 1u),
                float((eligible >> 2) & 1u), float((eligible >> 3) & 1u) }, label + " maps0");
            check.Float4(actual.maps1, { float((eligible >> 4) & 1u), float((eligible >> 5) & 1u), 1, 0.27f }, label + " maps1");
            check.Float4(actual.maps2, { float((eligible >> 6) & 1u), 0, 0, 0 }, label + " maps2");
        }
    }
}

} // namespace

int main() try {
    Checks check;
    CheckModels(check);
    CheckNormalization(check);
    CheckNodeNormals(check);
    CheckProjections(check);
    CheckCameras(check);
    CheckBounds(check);
    CheckConstants(check);
    std::cout << "FBX numerical regression: cases=" << check.cases << " values=" << check.values
        << " failures=" << check.failures << " maxAbsolute=" << std::setprecision(9) << check.maxAbsolute
        << " maxRelative=" << check.maxRelative << '\n';
    return check.failures ? 1 : 0;
}
catch (std::exception const& error) {
    std::cerr << "FBX numerical regression failed: " << error.what() << '\n';
    return 2;
}
