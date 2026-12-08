#pragma once

// Frozen scalar reference from fbx_gpu_frame_baker.cpp before DirectXMath migration.
// Keep the operation order and float/double conversion boundaries intact: these
// routines are an independent oracle for the migration's numerical regression.
#include "../../ufbx/ufbx.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>

namespace fbx_math_reference {

struct Vec3 {
    float x{}, y{}, z{};
};

struct Matrix4 {
    float m[4][4]{};
};

struct Bounds3 {
    Vec3 min{ std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max() };
    Vec3 max{ -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max() };
};

template<class V> inline Vec3 From(V const& v) { return { v.x, v.y, v.z }; }
inline Vec3 Add(Vec3 a, Vec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec3 Sub(Vec3 a, Vec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec3 Mul(Vec3 a, float b) { return { a.x * b, a.y * b, a.z * b }; }
inline Vec3 Hadamard(Vec3 a, Vec3 b) { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
inline float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(Vec3 a, Vec3 b) {
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
inline float Length(Vec3 v) { return std::sqrt(Dot(v, v)); }
inline Vec3 Normalize(Vec3 v, char const* what = "reference") {
    auto len = Length(v);
    if (!(len > 1e-8f) || !std::isfinite(len)) {
        throw std::invalid_argument(std::string("Invalid ") + what + " vector");
    }
    return Mul(v, 1.f / len);
}

inline Vec3 RotateEulerDegrees(Vec3 p, Vec3 degrees) {
    auto const d = std::numbers::pi_v<float> / 180.f;
    auto sx = std::sin(degrees.x * d), cx = std::cos(degrees.x * d);
    auto sy = std::sin(degrees.y * d), cy = std::cos(degrees.y * d);
    auto sz = std::sin(degrees.z * d), cz = std::cos(degrees.z * d);
    Vec3 x{ p.x, cx * p.y - sx * p.z, sx * p.y + cx * p.z };
    Vec3 y{ cy * x.x + sy * x.z, x.y, -sy * x.x + cy * x.z };
    return { cz * y.x - sz * y.y, sz * y.x + cz * y.y, y.z };
}

inline Vec3 ModelPosition(Vec3 p, Vec3 scale, Vec3 degrees, Vec3 translation) {
    return Add(RotateEulerDegrees(Hadamard(p, scale), degrees), translation);
}
inline Vec3 ModelNormal(Vec3 n, Vec3 scale, Vec3 degrees) {
    return Normalize(RotateEulerDegrees({ n.x / scale.x, n.y / scale.y, n.z / scale.z }, degrees), "scaled normal");
}

inline Vec3 ToVec3(ufbx_vec3 v) {
    return { static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) };
}
inline Vec3 TransformPosition(ufbx_matrix const& m, ufbx_vec3 p) {
    return ToVec3(ufbx_transform_position(&m, p));
}
inline Vec3 TransformNormal(ufbx_matrix const& m, ufbx_vec3 normal) {
    Vec3 x{ static_cast<float>(m.cols[0].x), static_cast<float>(m.cols[0].y), static_cast<float>(m.cols[0].z) };
    Vec3 y{ static_cast<float>(m.cols[1].x), static_cast<float>(m.cols[1].y), static_cast<float>(m.cols[1].z) };
    Vec3 z{ static_cast<float>(m.cols[2].x), static_cast<float>(m.cols[2].y), static_cast<float>(m.cols[2].z) };
    auto c0 = Cross(y, z), c1 = Cross(z, x), c2 = Cross(x, y);
    auto determinant = Dot(x, c0);
    if (std::abs(determinant) < 1e-10f) {
        return Normalize(ToVec3(ufbx_transform_direction(&m, normal)), "normal");
    }
    auto n = ToVec3(normal);
    return Normalize(Mul(Add(Add(Mul(c0, n.x), Mul(c1, n.y)), Mul(c2, n.z)), 1.f / determinant), "normal");
}

inline Matrix4 Multiply(Matrix4 const& a, Matrix4 const& b) {
    Matrix4 c{};
    for (int r = 0; r < 4; ++r) {
        for (int col = 0; col < 4; ++col) {
            for (int k = 0; k < 4; ++k) c.m[r][col] += a.m[r][k] * b.m[k][col];
        }
    }
    return c;
}
inline Matrix4 LookAtRH(Vec3 eye, Vec3 target, Vec3 up) {
    auto z = Normalize(Sub(eye, target), "camera forward");
    auto x = Normalize(Cross(up, z), "camera up/forward cross");
    auto y = Cross(z, x);
    Matrix4 m{};
    m.m[0][0] = x.x; m.m[0][1] = y.x; m.m[0][2] = z.x;
    m.m[1][0] = x.y; m.m[1][1] = y.y; m.m[1][2] = z.y;
    m.m[2][0] = x.z; m.m[2][1] = y.z; m.m[2][2] = z.z;
    m.m[3][0] = -Dot(x, eye); m.m[3][1] = -Dot(y, eye); m.m[3][2] = -Dot(z, eye); m.m[3][3] = 1.f;
    return m;
}
inline Matrix4 PerspectiveFovRH(float fovYRadians, float aspect, float nearPlane, float farPlane) {
    auto y = 1.f / std::tan(fovYRadians * 0.5f);
    auto x = y / aspect;
    Matrix4 m{};
    m.m[0][0] = x;
    m.m[1][1] = y;
    m.m[2][2] = farPlane / (nearPlane - farPlane);
    m.m[2][3] = -1.f;
    m.m[3][2] = nearPlane * farPlane / (nearPlane - farPlane);
    return m;
}

inline void AccumulateBounds(Bounds3& bounds, Vec3 p) {
    bounds.min.x = std::min(bounds.min.x, p.x);
    bounds.min.y = std::min(bounds.min.y, p.y);
    bounds.min.z = std::min(bounds.min.z, p.z);
    bounds.max.x = std::max(bounds.max.x, p.x);
    bounds.max.y = std::max(bounds.max.y, p.y);
    bounds.max.z = std::max(bounds.max.z, p.z);
}

} // namespace fbx_math_reference
