#include "xx_gamebase.h"

namespace xx {

void Shader_HPBarData::Fill(XY p, XY s, RGBA8 b, RGBA8 bg, RGBA8 fg, float v) {
    pos = p;
    size = s;
    colorBorder = b;
    colorBackground = bg;
    colorForeground = fg;
    value = v;
}

void Shader_HPBar::Init() {
    static constexpr XY corners[4] = { {0, 0}, {0, 1}, {1, 0}, {1, 1} };
    static constexpr std::string_view vs = R"(
cbuffer View : register(b0) {
    float2 uCxy;
    float2 _pad;
}

struct I {
    float2 corner : POSITION;
    float4 posSize : POSSIZE;
    float4 border : BORDER;
    float4 background : BACKGROUND;
    float4 foreground : FOREGROUND;
    float value : VALUE;
};

struct O {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation float2 size : TEXCOORD1;
    nointerpolation float4 border : COLOR0;
    nointerpolation float4 background : COLOR1;
    nointerpolation float4 foreground : COLOR2;
    nointerpolation float value : TEXCOORD2;
};

O main(I i) {
    O o;
    o.position = float4((i.posSize.xy + i.posSize.zw * i.corner) * uCxy, 0, 1);
    o.uv = i.posSize.zw * i.corner;
    o.size = i.posSize.zw;
    o.border = i.border;
    o.background = i.background;
    o.foreground = i.foreground;
    o.value = i.value;
    return o;
})";
    static constexpr std::string_view ps = R"(
struct I {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation float2 size : TEXCOORD1;
    nointerpolation float4 border : COLOR0;
    nointerpolation float4 background : COLOR1;
    nointerpolation float4 foreground : COLOR2;
    nointerpolation float value : TEXCOORD2;
};

float4 main(I i) : SV_TARGET {
    if (i.uv.x < 2 || i.uv.x >= i.size.x - 2 || i.uv.y < 2 || i.uv.y >= i.size.y - 2) return i.border;
    return i.uv.x / i.size.x <= i.value ? i.foreground : i.background;
})";
    pipeline.Init(vs, ps, {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, false, 0},
        {"POSSIZE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, true, 1},
        {"BORDER", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 16, true, 1},
        {"BACKGROUND", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 20, true, 1},
        {"FOREGROUND", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 24, true, 1},
        {"VALUE", 0, DXGI_FORMAT_R32_FLOAT, 1, 28, true, 1}
    }, sizeof(XY), sizeof(Shader_HPBarData));
    pipeline.UpdateVertices(corners, 4);
}

void Shader_HPBar::Begin() {
    assert(!GameBase::instance->shader);
    pipeline.Bind(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    SetCxy(GameBase::instance->windowSize, GameBase::instance->flipY);
}

void Shader_HPBar::End() {
    assert(GameBase::instance->shader == this);
    if (count) Commit();
}

void Shader_HPBar::Commit() {
    if (!count) return;
    pipeline.UpdateInstances(data.get(), static_cast<UINT>(count));
    pipeline.Draw(4, static_cast<UINT>(count));
    GameBase::instance->drawVerts += count * 6;
    ++GameBase::instance->drawCall;
    count = 0;
}

Shader_HPBarData* Shader_HPBar::Alloc() {
    assert(GameBase::instance->shader == this);
    if (count + 1 > maxNums) Commit();
    return &data[count++];
}

}
