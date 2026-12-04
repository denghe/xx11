#include "xx_gamebase.h"

namespace xx {
void Shader_Spine::Init() {
    static constexpr std::string_view vs = R"(
cbuffer View : register(b0) {
    float2 uCxy;
    float2 _pad;
}

Texture2D tex0 : register(t0);

struct I {
    float4 posUv : POSITION;
    float4 color : COLOR;
};

struct O {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};

O main(I i) {
    O o;
    o.position = float4(i.posUv.xy * uCxy, 0, 1);
    uint w, h;
    tex0.GetDimensions(w, h);
    o.uv = i.posUv.zw / float2(w, h);
    o.color = i.color;
    return o;
})";
    static constexpr std::string_view ps = R"(
Texture2D tex0 : register(t0);
SamplerState samp0 : register(s0);

struct I {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};

float4 main(I i) : SV_TARGET {
    return i.color * tex0.Sample(samp0, i.uv);
})";
    pipeline.Init(vs, ps, {
        {"POSITION",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,0,false,0},
        {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,16,false,0}
    }, sizeof(Shader_SpineData));
}
void Shader_Spine::Begin() {
    assert(!GameBase::instance->shader && count == 0);
    pipeline.Bind(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    SetCxy(GameBase::instance->windowSize, GameBase::instance->flipY);
}
void Shader_Spine::End() { assert(GameBase::instance->shader == this); if (count) Commit(); }
void Shader_Spine::Commit() {
    if (!count) return;
    pipeline.UpdateVertices(data.get(), static_cast<UINT>(count));
    BindTexture(0, lastTexture);
    pipeline.Draw(static_cast<UINT>(count));
    GameBase::instance->drawVerts += count; ++GameBase::instance->drawCall;
    lastTexture = nullptr; count = 0;
}
Shader_SpineData* Shader_Spine::Alloc(TextureHandle texture, int32_t num_) {
    assert(texture && num_ > 0 && num_ <= maxNums);
    if (count + num_ > maxNums || (lastTexture && lastTexture != texture)) Commit();
    lastTexture = texture;
    auto out = &data[count]; count += num_; return out;
}
}
