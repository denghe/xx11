#include "xx_gamebase.h"

namespace xx {

namespace {
constexpr XY quadExCorners[4] = { {0, 0}, {0, 1}, {1, 0}, {1, 1} };
}

void Shader_QuadExData::Fill(UVRect rect, XY p, XY a, XY s, float r, float cp, RGBA8 c, XY t, XY o) {
    pos = p;
    anchor = a;
    scale = s;
    radians = r;
    colorplus = cp;
    color = c;
    texRect = rect;
    tiling = t;
    offset = o;
}

void Shader_QuadEx::Init() {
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
    float4 tilingOffset : TILE;
};

struct O {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation float cp : TEXCOORD1;
    nointerpolation float4 color : COLOR0;
    nointerpolation float4 rect : TEXCOORD2;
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
    // Keep the continuous tile coordinates until the pixel shader wraps them.
    o.uv = (float2(i.corner.x * i.rect.z, i.rect.w - i.corner.y * i.rect.w) + i.tilingOffset.zw) * i.tilingOffset.xy / float2(i.rect.zw);
    uint w, h;
    tex0.GetDimensions(w, h);
    o.rect = float4(i.rect) / float2(w, h).xyxy;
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
    nointerpolation float4 rect : TEXCOORD2;
};

float4 main(I i) : SV_TARGET {
    // frac also wraps negative offsets/tiling into the selected atlas rect.
    float2 uv = i.rect.xy + frac(i.uv) * i.rect.zw;
    float4 c = i.color * tex0.Sample(samp0, uv);
    return float4((c.rgb + .00001) * i.cp, c.a);
})";
    pipeline.Init(vs, ps, {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, false, 0},
        {"POSANCHOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(Shader_QuadExData, pos), true, 1},
        {"SCALE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(Shader_QuadExData, scale), true, 1},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, offsetof(Shader_QuadExData, color), true, 1},
        {"RECT", 0, DXGI_FORMAT_R16G16B16A16_UINT, 1, offsetof(Shader_QuadExData, texRect), true, 1},
        {"TILE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(Shader_QuadExData, tiling), true, 1}
    }, sizeof(XY), sizeof(Shader_QuadExData));
    pipeline.UpdateVertices(quadExCorners, 4);
}

void Shader_QuadEx::Begin() {
    assert(!GameBase::instance->shader);
    pipeline.Bind(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    SetCxy(GameBase::instance->windowSize, GameBase::instance->flipY);
}

void Shader_QuadEx::End() {
    assert(GameBase::instance->shader == this);
    if (count) Commit();
}

void Shader_QuadEx::Commit() {
    if (!count) return;
    pipeline.UpdateInstances(data.get(), static_cast<UINT>(count));
    BindTexture(0, lastTexture);
    pipeline.Draw(4, static_cast<UINT>(count));
    GameBase::instance->drawVerts += count * 6;
    ++GameBase::instance->drawCall;
    lastTexture = nullptr;
    count = 0;
}

Shader_QuadExData* Shader_QuadEx::Alloc(TextureHandle t, int32_t n) {
    assert(GameBase::instance->shader == this && t && n > 0 && n <= maxNums);
    if (count + n > maxNums || (lastTexture && lastTexture != t)) Commit();
    lastTexture = t;
    auto out = &data[count];
    count += n;
    return out;
}

void Shader_QuadEx::Draw(TextureHandle t, UVRect r, XY p, XY a, XY s, XY til, XY off,
    float rad, float cp, RGBA8 c) {
    Alloc(t, 1)->Fill(r, p, a, s, rad, cp, c, til, off);
}

void Shader_QuadEx::DrawTinyFrame(TinyFrame& f, XY p, XY a, XY s, XY til, XY off,
    float rad, float cp, RGBA8 c) {
    Alloc(f, 1)->Fill(f, p, a, s, rad, cp, c, til, off);
}

void Shader_QuadEx::DrawFrame(Frame& f, XY p, XY s, XY til, XY off, float rad, float cp, RGBA8 c) {
    Alloc(f.tex.pointer, 1)->Fill(f, p, f.anchor, s, rad, cp, c, til, off);
}

}
