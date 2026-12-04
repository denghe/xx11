#include "xx_gamebase.h"

namespace xx {

void Shader_TexVert::Init() {
    static constexpr std::string_view vs = R"(
cbuffer View : register(b0) {
    float2 uCxy;
    float2 _pad;
}

Texture2D tex0 : register(t0);
Texture2D<float4> vertexData : register(t1);

struct I {
    float4 posScale : POS;
    int frameIndex : FRAME;
};

struct O {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

O main(I i, uint vertexId : SV_VertexID) {
    O o;
    int offset = int(vertexId) * 2;
    float4 xyuv = vertexData.Load(int3(offset, i.frameIndex, 0));
    o.color = vertexData.Load(int3(offset + 1, i.frameIndex, 0));
    uint w, h;
    tex0.GetDimensions(w, h);
    o.uv = xyuv.zw / float2(w, h);
    o.position = float4((i.posScale.xy + xyuv.xy * i.posScale.zw) * uCxy, 0, 1);
    return o;
})";
    static constexpr std::string_view ps = R"(
Texture2D tex0 : register(t0);
SamplerState samp0 : register(s0);

struct I {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

float4 main(I i) : SV_TARGET {
    return i.color * tex0.Sample(samp0, i.uv);
})";
    pipeline.Init(vs, ps, {
        {"POS", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, true, 1},
        {"FRAME", 0, DXGI_FORMAT_R32_SINT, 1, 16, true, 1}
    }, 0, sizeof(Shader_TexVertData));
}

void Shader_TexVert::Begin() {
    assert(!GameBase::instance->shader && !lastTexture && !lastVertTexture && count == 0);
    pipeline.Bind(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    SetCxy(GameBase::instance->windowSize, GameBase::instance->flipY);
}

void Shader_TexVert::End() {
    assert(GameBase::instance->shader == this);
    if (count) Commit();
}

void Shader_TexVert::Commit() {
    if (!count) return;
    pipeline.UpdateInstances(data.get(), static_cast<UINT>(count));
    BindTexture(0, lastTexture);
    DX11BindShaderResource(1, lastVertTexture->srv.Get(), lastVertTexture->sampler.Get());
    pipeline.Draw(numVerts, static_cast<UINT>(count));
    GameBase::instance->drawVerts += count * static_cast<int32_t>(numVerts);
    ++GameBase::instance->drawCall;
    lastTexture = nullptr;
    lastVertTexture = nullptr;
    count = 0;
}

Shader_TexVertData* Shader_TexVert::Alloc(Shared<GLTexture> tex, Shared<GLVertTexture> const& vertTex, int32_t num_) {
    assert(GameBase::instance->shader == this && tex && vertTex && num_ > 0 && num_ <= maxNums);
    auto texture = tex.pointer;
    auto vertexTexture = vertTex.pointer;
    if (count + num_ > maxNums || (lastTexture && lastTexture != texture)
        || (lastVertTexture && lastVertTexture != vertexTexture)) {
        Commit();
    }
    lastTexture = texture;
    lastVertTexture = vertexTexture;
    numVerts = static_cast<uint32_t>(vertexTexture->numVerts);
    assert(vertCap >= numVerts);
    auto out = &data[count];
    count += num_;
    return out;
}

}
