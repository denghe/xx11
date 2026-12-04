#include "xx_gamebase.h"

namespace xx {
namespace {
    constexpr XY quadCorners[4] = { { 0,0 }, { 0,1 }, { 1,0 }, { 1,1 } };
}

void Shader_QuadData::Fill(UVRect rect_, XY pos_, XY anchor_, XY scale_, float radians_, float colorplus_, RGBA8 color_) {
    pos = pos_; anchor = anchor_; scale = scale_; radians = radians_; colorplus = colorplus_; color = color_; texRect = rect_;
}

void Shader_Quad::Init() {
    static constexpr std::string_view vs = R"(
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
    static constexpr std::string_view ps = R"(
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
    pipeline.Init(vs, ps, {
        {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,false,0},
        {"POSANCHOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,offsetof(Shader_QuadData, pos),true,1},
        {"SCALE",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,offsetof(Shader_QuadData, scale),true,1},
        {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,1,offsetof(Shader_QuadData, color),true,1},
        {"RECT",0,DXGI_FORMAT_R16G16B16A16_UINT,1,offsetof(Shader_QuadData, texRect),true,1}
    }, sizeof(XY), sizeof(Shader_QuadData));
    pipeline.UpdateVertices(quadCorners, 4);
}

void Shader_Quad::Begin() {
    assert(!GameBase::instance->shader && !lastTexture && count == 0);
    pipeline.Bind(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    SetCxy(GameBase::instance->windowSize, GameBase::instance->flipY);
}
void Shader_Quad::End() { assert(GameBase::instance->shader == this); if (count) Commit(); }
void Shader_Quad::Commit() {
    if (!count) return;
    pipeline.UpdateInstances(data.get(), static_cast<UINT>(count));
    BindTexture(0, lastTexture);
    pipeline.Draw(4, static_cast<UINT>(count));
    GameBase::instance->drawVerts += count * 6;
    ++GameBase::instance->drawCall;
    lastTexture = nullptr; count = 0;
}
Shader_QuadData* Shader_Quad::Alloc(TextureHandle texture, int32_t num_) {
    assert(GameBase::instance->shader == this && texture && num_ > 0 && num_ <= maxNums);
    if (count + num_ > maxNums || (lastTexture && lastTexture != texture)) Commit();
    lastTexture = texture;
    auto out = &data[count]; count += num_; return out;
}
void Shader_Quad::Draw(TextureHandle texture, UVRect rect_, XY pos_, XY anchor_, XY scale_, float radians_, float colorplus_, RGBA8 color_) {
    Alloc(texture, 1)->Fill(rect_, pos_, anchor_, scale_, radians_, colorplus_, color_);
}
void Shader_Quad::DrawTinyFrame(TinyFrame& frame, XY pos_, XY anchor_, XY scale_, float radians_, float colorplus_, RGBA8 color_) {
    Alloc(frame, 1)->Fill(frame, pos_, anchor_, scale_, radians_, colorplus_, color_);
}
void Shader_Quad::DrawFrame(Frame& frame, XY pos_, XY scale_, float radians_, float colorplus_, RGBA8 color_) {
    Alloc(frame.tex.pointer, 1)->Fill(frame, pos_, frame.anchor, scale_, radians_, colorplus_, color_);
}

}
