#include <cstddef>
#include "xx_gamebase.h"

namespace xx {

namespace {
constexpr XY quadLightCorners[4] = { {0, 0}, {0, 1}, {1, 0}, {1, 1} };
}

void Shader_QuadLight::Init() {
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
};

struct O {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation float colorplus : TEXCOORD1;
    nointerpolation float4 color : COLOR0;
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
    o.color = i.color;
    o.colorplus = i.scaleRotation.w;
    return o;
})";
    static constexpr std::string_view ps = R"(
Texture2D tex0 : register(t0);
SamplerState samp0 : register(s0);
Texture2D tex1 : register(t1);
SamplerState samp1 : register(s1);

struct I {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation float colorplus : TEXCOORD1;
    nointerpolation float4 color : COLOR0;
};

float4 main(I i) : SV_TARGET {
    uint w, h;
    tex0.GetDimensions(w, h);
    float2 uv = i.uv / float2(w, h);
    float4 c = i.color * tex0.Sample(samp0, uv);
    float4 l = tex1.Sample(samp1, uv);
    return float4(c.rgb * i.colorplus * l.rgb, c.a);
})";
    pipeline.Init(vs, ps, {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, false, 0},
        {"POSANCHOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(Shader_QuadData, pos), true, 1},
        {"SCALE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(Shader_QuadData, scale), true, 1},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, offsetof(Shader_QuadData, color), true, 1},
        {"RECT", 0, DXGI_FORMAT_R16G16B16A16_UINT, 1, offsetof(Shader_QuadData, texRect), true, 1}
    }, sizeof(XY), sizeof(Shader_QuadData));
    pipeline.UpdateVertices(quadLightCorners, 4);
}

void Shader_QuadLight::Begin() {
    assert(!GameBase::instance->shader && !lastTexture && !lastLightTexture && !count);
    pipeline.Bind(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    SetCxy(GameBase::instance->windowSize, GameBase::instance->flipY);
}

void Shader_QuadLight::End() {
    assert(GameBase::instance->shader == this);
    if (count) Commit();
}

void Shader_QuadLight::Commit() {
    if (!count) return;
    pipeline.UpdateInstances(data.get(), static_cast<UINT>(count));
    BindTexture(0, lastTexture);
    BindTexture(1, lastLightTexture);
    pipeline.Draw(4, static_cast<UINT>(count));
    GameBase::instance->drawVerts += count * 6;
    ++GameBase::instance->drawCall;
    lastTexture = lastLightTexture = nullptr;
    count = 0;
}

Shader_QuadData* Shader_QuadLight::Alloc(TextureHandle texture, TextureHandle lightTexture, int32_t num_) {
    assert(GameBase::instance->shader == this && texture && lightTexture && num_ > 0 && num_ <= maxNums);
    if (count + num_ > maxNums || (lastTexture && lastTexture != texture)
        || (lastLightTexture && lastLightTexture != lightTexture)) {
        Commit();
    }
    lastTexture = texture;
    lastLightTexture = lightTexture;
    auto out = &data[count];
    count += num_;
    return out;
}

void Shader_QuadLight::Draw(Shared<GLTexture> tex, Shared<GLTexture> lightTex, RGBA8 color, float colorplus) {
    Alloc(tex.pointer, lightTex.pointer, 1)->Fill(tex->Rect(), 0, 0.5f, 1.f, 0, colorplus, color);
}

}
