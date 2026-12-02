#include "xx_gamebase.h"

namespace xx {

void Shader_Line::Init() {
    static constexpr std::string_view vs = R"(
cbuffer View : register(b0) {
    float2 uCxy;
    float2 _pad;
}

struct I {
    float2 pos : POSITION;
    float4 color : COLOR;
};

struct O {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
};

O main(I i) {
    O o;
    o.position = float4(i.pos * uCxy, 0, 1);
    o.color = i.color;
    return o;
})";
    static constexpr std::string_view ps = R"(
struct I {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
};

float4 main(I i) : SV_TARGET {
    return i.color;
})";
    pipeline.Init(vs, ps, {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, false, 0},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 8, false, 0}
    }, sizeof(Shader_LineData));
}

void Shader_Line::Begin() {
    assert(!GameBase::instance->shader && pointsCount == 0 && indexsCount == 0);
    pipeline.Bind(D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);
    SetCxy(GameBase::instance->windowSize, GameBase::instance->flipY);
}

void Shader_Line::End() {
    assert(GameBase::instance->shader == this);
    if (indexsCount) {
        assert(pointsCount);
        Commit();
    }
}

void Shader_Line::Commit() {
    if (!indexsCount) return;
    pipeline.UpdateVertices(points.get(), static_cast<UINT>(pointsCount));
    pipeline.UpdateIndices(indexs.get(), static_cast<UINT>(indexsCount));
    size_t begin = 0;
    for (size_t i = 0; i <= indexsCount; ++i) {
        if (i == indexsCount || indexs[i] == 0xffffu) {
            if (i > begin) {
                pipeline.DrawIndexed(static_cast<UINT>(i - begin), 1, static_cast<UINT>(begin));
                GameBase::instance->drawVerts += static_cast<int32_t>(i - begin);
                ++GameBase::instance->drawCall;
            }
            begin = i + 1;
        }
    }
    pointsCount = indexsCount = 0;
}

Shader_LineData* Shader_Line::Alloc(int32_t num_) {
    assert(num_ > 0 && num_ < static_cast<int32_t>(maxVertNums));
    auto next = pointsCount + static_cast<size_t>(num_);
    if (next > maxVertNums / 2 || indexsCount + static_cast<size_t>(num_) + 1 > maxIndexNums) {
        Commit();
        next = num_;
    }
    auto out = &points[pointsCount];
    for (size_t i = pointsCount; i < next; ++i) {
        indexs[indexsCount++] = static_cast<uint16_t>(i);
    }
    indexs[indexsCount++] = 0xffffu;
    pointsCount = next;
    return out;
}

void Shader_Line::Fill(Shader_LineData const* buf_, int32_t num_) {
    std::memcpy(Alloc(num_), buf_, sizeof(Shader_LineData) * num_);
}

void Shader_Line::DrawCircle(XY centerPos_, float radius_, std::optional<float> radians_, int32_t segments_, RGBA8 color_) {
    auto len = segments_ + 1;
    float a{};
    if (radians_) {
        ++len;
        a = -*radians_;
    }
    auto pts = Alloc(len);
    auto coef = 2.f * static_cast<float>(M_PI) / segments_;
    for (int32_t i = 0; i <= segments_; ++i) {
        auto& p = pts[i];
        auto r = i * coef + a;
        p.x = radius_ * cosf(r) + centerPos_.x;
        p.y = radius_ * sinf(r) + centerPos_.y;
        reinterpret_cast<uint32_t&>(p.r) = reinterpret_cast<uint32_t const&>(color_);
    }
    if (radians_) {
        auto& p = pts[len - 1];
        p.x = centerPos_.x;
        p.y = centerPos_.y;
        reinterpret_cast<uint32_t&>(p.r) = reinterpret_cast<uint32_t const&>(color_);
    }
}

void Shader_Line::DrawRect(XY pos, XY size, RGBA8 color) {
    auto pts = Alloc(5);
    pts[0].x = pts[4].x = pos.x;
    pts[0].y = pts[4].y = pos.y;
    pts[1].x = pos.x;
    pts[1].y = pos.y + size.y;
    pts[2].x = pos.x + size.x;
    pts[2].y = pos.y + size.y;
    pts[3].x = pos.x + size.x;
    pts[3].y = pos.y;
    for (int i = 0; i < 5; ++i) {
        reinterpret_cast<RGBA8&>(pts[i].r) = color;
    }
}

}
