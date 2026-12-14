#pragma once
#include <string_view>

namespace xx::quadHlsl {
    inline constexpr std::string_view vs = R"(
cbuffer View : register(b0) {
    float2 uCxy;
    float2 _pad;
};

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
    nointerpolation float colorplus : TEXCOORD1;
    nointerpolation float4 color : COLOR0;
};

O main(I i) {
    O o;
    float2 wh = float2(i.scaleRotation.xy) * float2(i.rect.zw);
    float s, c;
    sincos(i.scaleRotation.z, s, c);
    float2 off = (i.corner - i.posAnchor.zw) * wh;
    float2 p = i.posAnchor.xy + float2(
        off.x * c - off.y * s,
        off.x * s + off.y * c);
    o.position = float4(p * uCxy, 0, 1);
    o.color = i.color;
    o.colorplus = i.scaleRotation.w;
    uint w, h;
    tex0.GetDimensions(w, h);
    o.uv = float2(i.rect.x + i.corner.x * i.rect.z, i.rect.y + i.rect.w - i.corner.y * i.rect.w) / float2(w, h);
    return o;
})";
    inline constexpr std::string_view ps = R"(
Texture2D tex0 : register(t0);
SamplerState samp0 : register(s0);

struct I {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation float colorplus : TEXCOORD1;
    nointerpolation float4 color : COLOR0;
};

float4 main(I i) : SV_TARGET {
    float4 c = i.color * tex0.Sample(samp0, i.uv);
    return float4((c.rgb + 0.00001) * i.colorplus, c.a);
})";
}
