#pragma once

#include "voxel_mesher.h"
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <DirectXMath.h>
#include <DirectXCollision.h>

namespace meshing {

struct Camera {
    Float3 position{96.f, 60.f, 96.f};
    Float3 target{32.f, 8.f, 32.f};
    Float3 up{0.f, 1.f, 0.f};
    float verticalFovDegrees{60.f};
    float nearPlane{0.1f};
    float farPlane{2000.f};
};

struct CameraMatrices {
    DirectX::XMMATRIX view;
    DirectX::XMMATRIX projection;
    DirectX::XMMATRIX viewProjection;
};

inline CameraMatrices CalculateCameraMatrices(Camera const& camera, float aspect) {
    using namespace DirectX;
    if (!std::isfinite(camera.verticalFovDegrees) || !std::isfinite(camera.nearPlane)
        || !(camera.verticalFovDegrees > 1.f && camera.verticalFovDegrees < 179.f)
        || !(camera.nearPlane > 0.f && camera.farPlane > camera.nearPlane)
        || !std::isfinite(camera.farPlane) || !(aspect > 0.f) || !std::isfinite(aspect)
        || !std::isfinite(camera.position.x) || !std::isfinite(camera.position.y) || !std::isfinite(camera.position.z)
        || !std::isfinite(camera.target.x) || !std::isfinite(camera.target.y) || !std::isfinite(camera.target.z)) {
        throw std::invalid_argument("Invalid voxel camera parameters");
    }
    auto const load = [](Float3 value) { return XMVectorSet(value.x, value.y, value.z, 0.f); };
    auto const validateDirection = [](FXMVECTOR value) {
        auto const length = XMVectorGetX(XMVector3Length(value));
        if (!std::isfinite(length) || length < 1e-6f)
            throw std::invalid_argument("Invalid voxel camera direction");
    };
    auto const eye = load(camera.position), target = load(camera.target), up = load(camera.up);
    auto const backward = XMVectorSubtract(eye, target);
    validateDirection(backward);
    validateDirection(XMVector3Cross(up, XMVector3Normalize(backward)));
    auto const view = XMMatrixLookAtRH(eye, target, up);

    XMMATRIX projection;
    if (camera.farPlane - camera.nearPlane <= 1e-5f || aspect <= 1e-5f) {
        // Preserve the original legal parameter range beyond the library's
        // Debug assertions for a very narrow depth interval or aspect ratio.
        auto const f = 1.f / std::tan(camera.verticalFovDegrees * std::numbers::pi_v<float> / 360.f);
        projection = XMMatrixSet(f / aspect, 0, 0, 0, 0, f, 0, 0,
            0, 0, camera.farPlane / (camera.nearPlane - camera.farPlane), -1,
            0, 0, camera.nearPlane * camera.farPlane / (camera.nearPlane - camera.farPlane), 0);
    } else {
        projection = XMMatrixPerspectiveFovRH(XMConvertToRadians(camera.verticalFovDegrees),
            aspect, camera.nearPlane, camera.farPlane);
    }
    return {view, projection, XMMatrixMultiply(view, projection)};
}

class ChunkFrustum {
    DirectX::XMVECTOR planes_[6]{};
    bool valid_ = true;

public:
    explicit ChunkFrustum(CameraMatrices const& camera) {
        using namespace DirectX;
        // Extract the D3D clip inequalities from the exact VP uploaded to the
        // shader. Reconstructing a frustum through inverse(projection) loses
        // far-plane precision for large far/near ratios. Inside is <= 0.
        auto const columns = XMMatrixTranspose(camera.viewProjection);
        planes_[0] = XMVectorNegate(columns.r[2]);
        planes_[1] = XMVectorSubtract(columns.r[2], columns.r[3]);
        planes_[2] = XMVectorSubtract(columns.r[0], columns.r[3]);
        planes_[3] = XMVectorNegate(XMVectorAdd(columns.r[0], columns.r[3]));
        planes_[4] = XMVectorSubtract(columns.r[1], columns.r[3]);
        planes_[5] = XMVectorNegate(XMVectorAdd(columns.r[1], columns.r[3]));
        for (auto& plane : planes_) {
            auto const length = XMVectorGetX(XMVector3Length(plane));
            if (!(length > 0.f) || !std::isfinite(length)) { valid_ = false; break; }
            plane = XMPlaneNormalize(plane);
            auto const distance = XMVectorGetW(plane);
            if (!std::isfinite(distance)) { valid_ = false; break; }
            // Expand outwards to retain boxes touching a clip plane despite
            // float dot-product/normalization rounding. Degenerate matrices
            // conservatively disable culling instead of hiding geometry.
            auto const margin = 0.001f + 32.f * std::numeric_limits<float>::epsilon() * std::abs(distance);
            plane = XMVectorSetW(plane, distance - margin);
        }
    }

    [[nodiscard]] bool Intersects(Int3 position) const {
        if (!valid_) return true;
        constexpr float half = Chunk::Size * 0.5f;
        DirectX::BoundingBox const box{
            {position.x * static_cast<float>(Chunk::Size) + half,
             position.y * static_cast<float>(Chunk::Size) + half,
             position.z * static_cast<float>(Chunk::Size) + half}, {half, half, half}};
        return box.ContainedBy(planes_[0], planes_[1], planes_[2], planes_[3], planes_[4], planes_[5])
            != DirectX::DISJOINT;
    }
};

} // namespace meshing
