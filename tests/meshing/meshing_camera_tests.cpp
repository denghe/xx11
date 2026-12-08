#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "voxel_camera.h"

namespace {

using meshing::Camera;
using meshing::Float3;
using meshing::Int3;

// Preserve the pre-migration scalar camera implementation as an independent
// reference. In particular, do not compute the oracle with XMMatrixLookAtRH.
struct ScalarMatrix { float m[4][4]{}; };
struct ScalarCamera { ScalarMatrix view, projection, viewProjection; };

Float3 Subtract(Float3 a, Float3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
float Dot(Float3 a, Float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Float3 Cross(Float3 a, Float3 b) {
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
Float3 Normalize(Float3 value) {
    auto length = std::sqrt(Dot(value, value));
    if (!std::isfinite(length) || length < 1e-6f) throw std::invalid_argument("Invalid voxel camera direction");
    return { value.x / length, value.y / length, value.z / length };
}

ScalarMatrix Multiply(ScalarMatrix const& a, ScalarMatrix const& b) {
    ScalarMatrix result{};
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c)
        for (int k = 0; k < 4; ++k) result.m[r][c] += a.m[r][k] * b.m[k][c];
    return result;
}

ScalarCamera ReferenceCamera(Camera const& camera, float aspect) {
    if (!(camera.verticalFovDegrees > 1.f && camera.verticalFovDegrees < 179.f)
        || !(camera.nearPlane > 0.f && camera.farPlane > camera.nearPlane)
        || !std::isfinite(camera.farPlane)
        || !std::isfinite(camera.position.x) || !std::isfinite(camera.position.y) || !std::isfinite(camera.position.z)
        || !std::isfinite(camera.target.x) || !std::isfinite(camera.target.y) || !std::isfinite(camera.target.z)) {
        throw std::invalid_argument("Invalid voxel camera parameters");
    }
    auto z = Normalize(Subtract(camera.position, camera.target));
    auto x = Normalize(Cross(camera.up, z));
    auto y = Cross(z, x);
    ScalarMatrix view{};
    view.m[0][0] = x.x; view.m[0][1] = y.x; view.m[0][2] = z.x;
    view.m[1][0] = x.y; view.m[1][1] = y.y; view.m[1][2] = z.y;
    view.m[2][0] = x.z; view.m[2][1] = y.z; view.m[2][2] = z.z;
    view.m[3][0] = -Dot(x, camera.position);
    view.m[3][1] = -Dot(y, camera.position);
    view.m[3][2] = -Dot(z, camera.position);
    view.m[3][3] = 1.f;
    auto f = 1.f / std::tan(camera.verticalFovDegrees * std::numbers::pi_v<float> / 360.f);
    ScalarMatrix projection{};
    projection.m[0][0] = f / aspect;
    projection.m[1][1] = f;
    projection.m[2][2] = camera.farPlane / (camera.nearPlane - camera.farPlane);
    projection.m[2][3] = -1.f;
    projection.m[3][2] = camera.nearPlane * camera.farPlane / (camera.nearPlane - camera.farPlane);
    return { view, projection, Multiply(view, projection) };
}

void Require(bool condition, std::string const& message) {
    if (!condition) throw std::runtime_error(message);
}

struct Results {
    std::size_t cameras{}, scalarValues{}, clipValues{}, rejectedInputs{};
    std::size_t legacyAcceptedNonfinite{};
    std::size_t boxes{}, rejectedBoxes{}, retainedBoxes{};
    double maxMatrixAbsolute{}, maxMatrixRelative{}, maxClipAbsolute{}, maxClipConditioned{};
} results;

ScalarMatrix Store(DirectX::FXMMATRIX matrix) {
    DirectX::XMFLOAT4X4 value;
    DirectX::XMStoreFloat4x4(&value, matrix);
    ScalarMatrix result;
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) result.m[r][c] = value.m[r][c];
    return result;
}

void CompareMatrix(ScalarMatrix const& old, ScalarMatrix const& current, char const* name) {
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) {
        auto error = std::abs(static_cast<double>(old.m[r][c]) - current.m[r][c]);
        auto scale = 1.0 + std::max(std::abs(static_cast<double>(old.m[r][c])), std::abs(static_cast<double>(current.m[r][c])));
        results.maxMatrixAbsolute = std::max(results.maxMatrixAbsolute, error);
        results.maxMatrixRelative = std::max(results.maxMatrixRelative, error / scale);
        ++results.scalarValues;
        Require(std::isfinite(current.m[r][c]) && error <= 5e-5 * scale,
            std::string(name) + " differs from scalar reference at " + std::to_string(r) + "," + std::to_string(c)
            + ": old=" + std::to_string(old.m[r][c]) + " new=" + std::to_string(current.m[r][c]));
    }
}

std::array<double, 4> Transform(std::array<double, 4> const& point, ScalarMatrix const& matrix) {
    std::array<double, 4> result{};
    for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) result[c] += point[r] * matrix.m[r][c];
    return result;
}

void CompareCamera(Camera const& camera, float aspect) {
    auto old = ReferenceCamera(camera, aspect);
    auto current = meshing::CalculateCameraMatrices(camera, aspect);
    auto view = Store(current.view), projection = Store(current.projection), vp = Store(current.viewProjection);
    ++results.cameras;
    CompareMatrix(old.view, view, "view");
    CompareMatrix(old.projection, projection, "projection");
    CompareMatrix(old.viewProjection, vp, "viewProjection");

    std::array<std::array<double, 4>, 7> points{{
        {{0, 0, 0, 1}}, {{32, 0, 0, 1}}, {{0, 32, 0, 1}}, {{0, 0, 32, 1}},
        {{1024, 512, 1024, 1}}, {{camera.position.x, camera.position.y, camera.position.z, 1}},
        {{camera.target.x, camera.target.y, camera.target.z, 1}}
    }};
    for (auto const& point : points) {
        auto expected = Transform(point, old.viewProjection);
        auto projected = DirectX::XMVector4Transform(DirectX::XMVectorSet(static_cast<float>(point[0]),
            static_cast<float>(point[1]), static_cast<float>(point[2]), static_cast<float>(point[3])), current.viewProjection);
        DirectX::XMFLOAT4 actual;
        DirectX::XMStoreFloat4(&actual, projected);
        std::array<double, 4> components{ actual.x, actual.y, actual.z, actual.w };
        for (int c = 0; c < 4; ++c) {
            double scale = 1;
            for (int r = 0; r < 4; ++r) scale += std::abs(point[r] * old.viewProjection.m[r][c]);
            auto error = std::abs(components[c] - expected[c]);
            results.maxClipAbsolute = std::max(results.maxClipAbsolute, error);
            results.maxClipConditioned = std::max(results.maxClipConditioned, error / scale);
            ++results.clipValues;
            Require(std::isfinite(components[c]) && error <= 5e-5 * scale,
                "Transformed position differs from the old row-vector VP");
        }
    }
}

Camera AxisCamera() {
    Camera camera;
    camera.position = {16, 16, 16};
    camera.target = {16, 16, -16};
    camera.verticalFovDegrees = 90;
    camera.nearPlane = 1;
    camera.farPlane = 96;
    return camera;
}

void CheckNumerics() {
    CompareCamera(Camera{}, 1.6f);
    for (auto aspect : { 1.f / 16384.f, .125f, .5f, 1.f, 1.6f, 4.f, 16384.f }) {
        auto camera = AxisCamera();
        for (auto fov : { 1.01f, 30.f, 60.f, 90.f, 150.f, 178.99f }) {
            camera.verticalFovDegrees = fov;
            CompareCamera(camera, aspect);
        }
    }
    std::array<Float3, 6> eyes{{ {52,16,16}, {-20,16,16}, {16,52,16}, {16,-20,16}, {16,16,52}, {16,16,-20} }};
    for (std::size_t i = 0; i < eyes.size(); ++i) {
        auto camera = Camera{};
        camera.position = eyes[i];
        camera.target = {16,16,16};
        if (i == 2 || i == 3) camera.up = {0,0,1};
        CompareCamera(camera, 1.6f);
    }
    std::mt19937 random(0xcafe819u);
    std::uniform_real_distribution<float> position(-500.f, 500.f), yaw(-3.14f, 3.14f), pitch(-1.3f, 1.3f);
    std::uniform_real_distribution<float> fov(5.f, 170.f), aspect(.2f, 5.f), distance(1.f, 200.f);
    for (int i = 0; i < 1000; ++i) {
        Camera camera;
        camera.position = {position(random), position(random), position(random)};
        auto y = yaw(random), p = pitch(random), d = distance(random);
        camera.target = {camera.position.x + d * std::cos(p) * std::sin(y),
            camera.position.y + d * std::sin(p), camera.position.z + d * std::cos(p) * std::cos(y)};
        camera.up = { .1f * std::sin(y), 1.f, .1f * std::cos(y) };
        camera.verticalFovDegrees = fov(random);
        CompareCamera(camera, aspect(random));
    }
    for (auto nearPlane : {.000001f, .1f, 1.f, 100.f}) {
        auto camera = AxisCamera();
        camera.nearPlane = nearPlane;
        camera.farPlane = std::nextafter(nearPlane, std::numeric_limits<float>::infinity());
        CompareCamera(camera, 1.f);
        // An ill-conditioned projection may conservatively disable culling;
        // it must still support the old renderer's accepted near/far range.
        meshing::ChunkFrustum frustum(meshing::CalculateCameraMatrices(camera, 1.f));
        static_cast<void>(frustum.Intersects({0, 0, 0}));
    }
}

void CheckInputCompatibility() {
    auto base = AxisCamera();
    auto nan = std::numeric_limits<float>::quiet_NaN();
    auto inf = std::numeric_limits<float>::infinity();
    std::vector<Camera> invalid;
    auto add = [&](auto change) { auto camera = base; change(camera); invalid.push_back(camera); };
    for (auto value : {0.f, 1.f, 179.f, nan, inf}) add([&](Camera& c) { c.verticalFovDegrees = value; });
    for (auto value : {0.f, -1.f, nan, inf}) add([&](Camera& c) { c.nearPlane = value; });
    for (auto value : {.5f, 1.f, nan, inf}) add([&](Camera& c) { c.farPlane = value; });
    for (auto value : {nan, inf, -inf}) {
        add([&](Camera& c) { c.position.x = value; });
        add([&](Camera& c) { c.position.y = value; });
        add([&](Camera& c) { c.position.z = value; });
        add([&](Camera& c) { c.target.x = value; });
        add([&](Camera& c) { c.target.y = value; });
        add([&](Camera& c) { c.target.z = value; });
        add([&](Camera& c) { c.up.x = value; });
        add([&](Camera& c) { c.up.y = value; });
        add([&](Camera& c) { c.up.z = value; });
    }
    add([](Camera& c) { c.target = c.position; });
    add([](Camera& c) { c.up = {0, 0, 0}; });
    add([](Camera& c) { c.up = {0, 0, 1}; });
    add([](Camera& c) { c.up = {0, 1e-7f, 1}; });
    add([](Camera& c) { c.up = {0, 1e30f, 0}; });
    add([](Camera& c) { c.position = {}; c.target = {0, 0, 1e-7f}; });
    add([](Camera& c) { c.position = {}; c.target = {0, 0, 1e30f}; });
    add([](Camera& c) { c.position = {std::numeric_limits<float>::max(), 0, 0}; c.target = {-std::numeric_limits<float>::max(), 0, 0}; });
    for (std::size_t index = 0; index < invalid.size(); ++index) {
        auto const& camera = invalid[index];
        auto const finite3 = [](Float3 value) {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        };
        auto const allFinite = finite3(camera.position) && finite3(camera.target) && finite3(camera.up)
            && std::isfinite(camera.verticalFovDegrees) && std::isfinite(camera.nearPlane) && std::isfinite(camera.farPlane);
        bool oldRejected{}, newRejected{};
        try { static_cast<void>(ReferenceCamera(camera, 1.f)); } catch (std::invalid_argument const&) { oldRejected = true; }
        try { static_cast<void>(meshing::CalculateCameraMatrices(camera, 1.f)); } catch (std::invalid_argument const&) { newRejected = true; }
        // With /fp:fast the old comparison-only guard can accept NaN in Debug.
        // Preserve its finite-input boundaries, but require explicit rejection
        // of non-finite inputs instead of reproducing the old validation bug.
        if (!oldRejected && !allFinite) ++results.legacyAcceptedNonfinite;
        Require(newRejected && (!allFinite || oldRejected), "Camera input validation failed at invalid case " + std::to_string(index)
            + " (oldRejected=" + std::to_string(oldRejected) + ", newRejected=" + std::to_string(newRejected)
            + ", position=" + std::to_string(camera.position.x) + "," + std::to_string(camera.position.y) + "," + std::to_string(camera.position.z)
            + ", target=" + std::to_string(camera.target.x) + "," + std::to_string(camera.target.y) + "," + std::to_string(camera.target.z)
            + ", up=" + std::to_string(camera.up.x) + "," + std::to_string(camera.up.y) + "," + std::to_string(camera.up.z)
            + ", fov=" + std::to_string(camera.verticalFovDegrees)
            + ", near=" + std::to_string(camera.nearPlane) + ", far=" + std::to_string(camera.farPlane) + ")");
        ++results.rejectedInputs;
    }
    for (auto value : {0.f, -1.f, nan, inf}) {
        bool rejected{};
        try { static_cast<void>(meshing::CalculateCameraMatrices(base, value)); }
        catch (std::invalid_argument const&) { rejected = true; }
        Require(rejected, "Camera helper accepted an invalid aspect ratio");
        ++results.rejectedInputs;
    }
    for (auto magnitude : {1e-6f, 2e-6f, 1.f}) {
        auto camera = AxisCamera();
        camera.up = {0, magnitude, 1};
        CompareCamera(camera, 1.f);
        camera.position = {};
        camera.target = {0, 0, -magnitude};
        camera.up = {0, 1, 0};
        CompareCamera(camera, 1.f);
    }
}

// Independent conservative oracle: transform all eight corners into D3D clip
// space, then reject only if every corner is outside the same clip plane.
// The double accumulation does not reuse DirectXCollision's plane extraction
// or BoundingBox test. Convert the tiny comparison tolerance to world units.
bool OutsideClip(ScalarMatrix const& vp, Int3 position) {
    std::array<double, 6> maxima;
    maxima.fill(-std::numeric_limits<double>::infinity());
    for (int bits = 0; bits < 8; ++bits) {
        auto p = Transform({static_cast<double>(position.x * 32 + ((bits & 1) ? 32 : 0)),
            static_cast<double>(position.y * 32 + ((bits & 2) ? 32 : 0)),
            static_cast<double>(position.z * 32 + ((bits & 4) ? 32 : 0)), 1}, vp);
        std::array<double, 6> distances{p[2], p[3] - p[2], p[3] - p[0], p[3] + p[0], p[3] - p[1], p[3] + p[1]};
        for (std::size_t i = 0; i < maxima.size(); ++i) maxima[i] = std::max(maxima[i], distances[i]);
    }
    for (int plane = 0; plane < 6; ++plane) {
        double normSquared{};
        for (int axis = 0; axis < 3; ++axis) {
            double coefficient{};
            switch (plane) {
                case 0: coefficient = vp.m[axis][2]; break;
                case 1: coefficient = static_cast<double>(vp.m[axis][3]) - vp.m[axis][2]; break;
                case 2: coefficient = static_cast<double>(vp.m[axis][3]) - vp.m[axis][0]; break;
                case 3: coefficient = static_cast<double>(vp.m[axis][3]) + vp.m[axis][0]; break;
                case 4: coefficient = static_cast<double>(vp.m[axis][3]) - vp.m[axis][1]; break;
                default: coefficient = static_cast<double>(vp.m[axis][3]) + vp.m[axis][1]; break;
            }
            normSquared += coefficient * coefficient;
        }
        if (maxima[plane] <= 1e-4 * std::sqrt(normSquared)) return true;
    }
    return false;
}

void CheckBox(meshing::CameraMatrices const& matrices, Int3 position, bool mustRetain = false, bool mustReject = false) {
    meshing::ChunkFrustum frustum(matrices);
    bool retained = frustum.Intersects(position);
    ++results.boxes;
    if (retained) ++results.retainedBoxes;
    else {
        ++results.rejectedBoxes;
        Require(OutsideClip(Store(matrices.viewProjection), position),
            "Frustum rejected a box not excluded by the eight-corner clip oracle at "
            + std::to_string(position.x) + "," + std::to_string(position.y) + "," + std::to_string(position.z));
    }
    Require(!mustRetain || retained, "Frustum rejected a known visible/intersecting chunk");
    Require(!mustReject || !retained, "Frustum retained a chunk well outside the view");
}

void CheckFrustum() {
    auto camera = AxisCamera();
    auto matrices = meshing::CalculateCameraMatrices(camera, 1.f);
    CheckBox(matrices, {0, 0, 0}, true); // Camera is inside.
    CheckBox(matrices, {0, 0, -1}, true);
    CheckBox(matrices, {0, 0, -3}, true); // Crosses far plane.
    CheckBox(matrices, {1, 0, -1}, true); // Crosses right plane.
    CheckBox(matrices, {0, 0, 1}, false, true); // Entirely behind camera.
    CheckBox(matrices, {0, 0, -5}, false, true);
    CheckBox(matrices, {6, 0, -1}, false, true);
    CheckBox(matrices, {-6, 0, -1}, false, true);
    CheckBox(matrices, {0, 6, -1}, false, true);
    CheckBox(matrices, {0, -6, -1}, false, true);
    camera.nearPlane = 48;
    CheckBox(meshing::CalculateCameraMatrices(camera, 1.f), {0, 0, -1}, true); // Touches near plane.
    camera = AxisCamera();
    camera.farPlane = 80;
    CheckBox(meshing::CalculateCameraMatrices(camera, 1.f), {0, 0, -3}, true); // Touches far plane.
    camera.nearPlane = .1f;
    camera.farPlane = 2000;
    CheckBox(meshing::CalculateCameraMatrices(camera, 1.f), {0, 0, -63}, true);
    camera = AxisCamera();
    camera.position = {};
    camera.target = {0, 0, -32};
    matrices = meshing::CalculateCameraMatrices(camera, 1.f);
    CheckBox(matrices, {1, 0, -1}, true); // Touches right plane along an edge.
    CheckBox(matrices, {-2, 0, -1}, true);
    CheckBox(matrices, {0, 1, -1}, true);
    CheckBox(matrices, {0, -2, -1}, true);

    std::mt19937 random(0xc0111deu);
    std::uniform_real_distribution<float> position(-1000.f, 1000.f), yaw(-3.14f, 3.14f), pitch(-1.3f, 1.3f);
    std::uniform_real_distribution<float> aspect(.25f, 4.f), fov(15.f, 155.f), farPlane(64.f, 2500.f);
    std::uniform_int_distribution<int> chunk(-80, 80);
    for (int i = 0; i < 150; ++i) {
        camera = Camera{};
        camera.position = {position(random), position(random), position(random)};
        auto y = yaw(random), p = pitch(random);
        camera.target = {camera.position.x + std::cos(p) * std::sin(y) * 50,
            camera.position.y + std::sin(p) * 50, camera.position.z + std::cos(p) * std::cos(y) * 50};
        camera.verticalFovDegrees = fov(random);
        camera.farPlane = farPlane(random);
        matrices = meshing::CalculateCameraMatrices(camera, aspect(random));
        for (int j = 0; j < 300; ++j) CheckBox(matrices, {chunk(random), chunk(random), chunk(random)});
        CheckBox(matrices, {static_cast<int>(std::floor(camera.position.x / 32)),
            static_cast<int>(std::floor(camera.position.y / 32)), static_cast<int>(std::floor(camera.position.z / 32))}, true);
    }
    Require(results.rejectedBoxes > 10000 && results.retainedBoxes > 100,
        "Frustum coverage did not exercise both rejection and retention");
}

}

int main() {
    try {
        CheckNumerics();
        CheckInputCompatibility();
        CheckFrustum();
        std::cout << std::setprecision(9)
            << "meshing camera passed: cameras=" << results.cameras << " matrix_values=" << results.scalarValues
            << " clip_values=" << results.clipValues << " invalid_inputs=" << results.rejectedInputs
            << " legacy_accepted_nonfinite=" << results.legacyAcceptedNonfinite
            << " max_matrix_absolute=" << results.maxMatrixAbsolute << " max_matrix_relative=" << results.maxMatrixRelative
            << " max_clip_absolute=" << results.maxClipAbsolute << " max_clip_conditioned=" << results.maxClipConditioned
            << " boxes=" << results.boxes << " rejected=" << results.rejectedBoxes << " retained=" << results.retainedBoxes << '\n';
        return 0;
    } catch (std::exception const& error) {
        std::cerr << "meshing camera failed: " << error.what() << '\n';
        return 1;
    }
}
