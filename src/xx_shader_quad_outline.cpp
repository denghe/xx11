#include <cstddef>
#include "xx_gamebase.h"

namespace xx {

namespace {
constexpr XY outlineCorners[4] = { {0, 0}, {0, 1}, {1, 0}, {1, 1} };
}

void Shader_QuadOutlineData::Fill(UVRect rect, XY pos_, XY anchor_, XY scale_, float radians_, float cp,
    RGBA8 color_, RGBA8 outline, XY thickness) {
    pos = pos_;
    anchor = anchor_;
    scale = scale_;
    radians = radians_;
    colorplus = cp;
    color = color_;
    texRect = rect;
    outlineColor = outline;
    outlineThickness = thickness;
}

void Shader_QuadOutline::Init() {
    static constexpr std::string_view vs = R"(
cbuffer View : register(b0) {
    float2 uCxy;
    float2 _pad;
}

struct I {
    float2 corner : POSITION;
    float4 posAnchor : POSANCHOR;
    float4 scaleRotation : SCALE;
    float4 color : COLOR;
    uint4 rect : RECT;
    float4 outlineColor : OUTCOLOR;
    float2 thickness : THICK;
};

struct O {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation float cp : TEXCOORD1;
    nointerpolation float4 color : COLOR0;
    nointerpolation float4 outlineColor : COLOR1;
    nointerpolation float2 thickness : TEXCOORD2;
};

O main(I i) {
    O o;
    float2 wh = i.scaleRotation.xy * float2(i.rect.zw);
    float a = -i.scaleRotation.z;
    float2 d = (i.corner - i.posAnchor.zw) * wh;
    float2 p = i.posAnchor.xy + float2(
        dot(d, float2(cos(a), sin(a))),
        dot(d, float2(-sin(a), cos(a))));
    o.position = float4(p * uCxy, 0, 1);
    o.uv = float2(i.rect.x + i.corner.x * i.rect.z, i.rect.y + i.rect.w - i.corner.y * i.rect.w);
    o.cp = i.scaleRotation.w;
    o.color = i.color;
    o.outlineColor = i.outlineColor;
    o.thickness = i.thickness;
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
    nointerpolation float4 outlineColor : COLOR1;
    nointerpolation float2 thickness : TEXCOORD2;
};

float4 main(I i) : SV_TARGET {
    uint w, h;
    tex0.GetDimensions(w, h);
    float2 sz = float2(w, h);
    float2 t = i.thickness;
    float a = 0;
    a += i.color.a * tex0.Sample(samp0, (i.uv + float2(-t.x, t.y)) / sz).a;
    a += i.color.a * tex0.Sample(samp0, (i.uv + float2(t.x, t.y)) / sz).a;
    a += i.color.a * tex0.Sample(samp0, (i.uv + float2(t.x, -t.y)) / sz).a;
    a += i.color.a * tex0.Sample(samp0, (i.uv + float2(-t.x, -t.y)) / sz).a;
    float4 c = i.color * tex0.Sample(samp0, i.uv / sz);
    c = float4(saturate((c.rgb + 0.00001) * i.cp), saturate(c.a));
    a = saturate(a) - c.a;
    return a > 0.5 ? i.outlineColor : c;
})";
    pipeline.Init(vs, ps, {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, false, 0},
        {"POSANCHOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(Shader_QuadOutlineData, pos), true, 1},
        {"SCALE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(Shader_QuadOutlineData, scale), true, 1},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, offsetof(Shader_QuadOutlineData, color), true, 1},
        {"RECT", 0, DXGI_FORMAT_R16G16B16A16_UINT, 1, offsetof(Shader_QuadOutlineData, texRect), true, 1},
        {"OUTCOLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, offsetof(Shader_QuadOutlineData, outlineColor), true, 1},
        {"THICK", 0, DXGI_FORMAT_R32G32_FLOAT, 1, offsetof(Shader_QuadOutlineData, outlineThickness), true, 1}
    }, sizeof(XY), sizeof(Shader_QuadOutlineData));
    pipeline.UpdateVertices(outlineCorners, 4);
}

void Shader_QuadOutline::Begin() {
    assert(!GameBase::instance->shader);
    pipeline.Bind(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    SetCxy(GameBase::instance->windowSize, GameBase::instance->flipY);
}

void Shader_QuadOutline::End() {
    assert(GameBase::instance->shader == this);
    if (count) Commit();
}

void Shader_QuadOutline::Commit() {
    if (!count) return;
    pipeline.UpdateInstances(data.get(), static_cast<UINT>(count));
    BindTexture(0, lastTexture);
    pipeline.Draw(4, static_cast<UINT>(count));
    GameBase::instance->drawVerts += count * 6;
    ++GameBase::instance->drawCall;
    lastTexture = nullptr;
    count = 0;
}

Shader_QuadOutlineData* Shader_QuadOutline::Alloc(TextureHandle tex, int32_t num) {
    assert(GameBase::instance->shader == this && tex && num > 0 && num <= maxNums);
    if (count + num > maxNums || (lastTexture && lastTexture != tex)) Commit();
    lastTexture = tex;
    auto out = &data[count];
    count += num;
    return out;
}

Shader_QuadOutlineData* Shader_QuadOutline::Alloc(TextureHandle tex, UVRect const& uv, float thickness, RGBA8 outline) {
    auto q = Alloc(tex, 1);
    q->pos = {};
    q->anchor = .5f;
    q->scale = 1;
    q->radians = 0;
    q->colorplus = 1;
    q->color = RGBA8_White;
    q->texRect.x = static_cast<uint16_t>(uv.x - thickness - 1.f);
    q->texRect.y = static_cast<uint16_t>(uv.y - thickness - 1.f);
    q->texRect.w = static_cast<uint16_t>(uv.w + (thickness + 1.f) * 2.f);
    q->texRect.h = static_cast<uint16_t>(uv.h + (thickness + 1.f) * 2.f);
    q->outlineColor = outline;
    q->outlineThickness = thickness;
    return q;
}

}
