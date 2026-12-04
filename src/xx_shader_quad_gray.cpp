#include "xx_gamebase.h"

namespace xx {

namespace {
constexpr XY corners[4] = { {0, 0}, {0, 1}, {1, 0}, {1, 1} };
}

void Shader_QuadGray::Init() {
    static constexpr std::string_view vs = R"(
cbuffer View : register(b0) {
    float2 uCxy;
    float2 _pad;
}

Texture2D tex0 : register(t0);

struct I {
    float2 corner : POSITION;
    float4 posAnchor : POSANCHOR;
    float4 scaleRotation : SCALE;
    float4 color : COLOR;
    uint4 rect : RECT;
};

struct O {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation float cp : TEXCOORD1;
    nointerpolation float4 color : COLOR0;
};

O main(I i) {
    O o;
    float2 wh = i.scaleRotation.xy * float2(i.rect.zw);
    float s, c;
    sincos(i.scaleRotation.z, s, c);
    float2 d = (i.corner - i.posAnchor.zw) * wh;
    float2 p = i.posAnchor.xy + float2(
        d.x * c - d.y * s,
        d.x * s + d.y * c);
    o.position = float4(p * uCxy, 0, 1);
    uint w, h;
    tex0.GetDimensions(w, h);
    o.uv = float2(i.rect.x + i.corner.x * i.rect.z, i.rect.y + i.rect.w - i.corner.y * i.rect.w) / float2(w, h);
    o.cp = i.scaleRotation.w;
    o.color = i.color;
    return o;
})";
    static constexpr std::string_view ps = R"(
Texture2D tex0 : register(t0);
SamplerState samp0 : register(s0);

struct I {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation float cp : TEXCOORD1;
    nointerpolation float4 color : COLOR0;
};

float4 main(I i) : SV_TARGET {
    float4 c = i.color * tex0.Sample(samp0, i.uv);
    float gray = dot(float3(.299, .587, .114), c.rgb);
    return float4(gray.xxx * i.cp, c.a);
})";
    pipeline.Init(vs, ps, {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, false, 0},
        {"POSANCHOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(Shader_QuadData, pos), true, 1},
        {"SCALE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(Shader_QuadData, scale), true, 1},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, offsetof(Shader_QuadData, color), true, 1},
        {"RECT", 0, DXGI_FORMAT_R16G16B16A16_UINT, 1, offsetof(Shader_QuadData, texRect), true, 1}
    }, sizeof(XY), sizeof(Shader_QuadData));
    pipeline.UpdateVertices(corners, 4);
}

void Shader_QuadGray::Begin() {
    assert(!GameBase::instance->shader);
    pipeline.Bind(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    SetCxy(GameBase::instance->windowSize, GameBase::instance->flipY);
}

void Shader_QuadGray::End() {
    assert(GameBase::instance->shader == this);
    if (count) Commit();
}

void Shader_QuadGray::Commit() {
    if (!count) return;
    pipeline.UpdateInstances(data.get(), static_cast<UINT>(count));
    BindTexture(0, lastTexture);
    pipeline.Draw(4, static_cast<UINT>(count));
    GameBase::instance->drawVerts += count * 6;
    ++GameBase::instance->drawCall;
    lastTexture = nullptr;
    count = 0;
}

Shader_QuadData* Shader_QuadGray::Alloc(TextureHandle tex, int32_t num) {
    assert(GameBase::instance->shader == this && tex && num > 0 && num <= maxNums);
    if (count + num > maxNums || (lastTexture && lastTexture != tex)) Commit();
    lastTexture = tex;
    auto out = &data[count];
    count += num;
    return out;
}

void Shader_QuadGray::Draw(TextureHandle t, UVRect r, XY p, XY a, XY s, float rad, float cp, RGBA8 c) {
    Alloc(t, 1)->Fill(r, p, a, s, rad, cp, c);
}

void Shader_QuadGray::DrawTinyFrame(TinyFrame& f, XY p, XY a, XY s, float r, float cp, RGBA8 c) {
    Alloc(f, 1)->Fill(f, p, a, s, r, cp, c);
}

void Shader_QuadGray::DrawFrame(Frame& f, XY p, XY s, float r, float cp, RGBA8 c) {
    Alloc(f.tex.pointer, 1)->Fill(f, p, f.anchor, s, r, cp, c);
}

}
