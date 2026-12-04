#include "xx_gamebase.h"

namespace xx {

void Shader_TiledData::Fill(XY p, XY s, XY ts, XY ms) {
    pos = p;
    scale = s;
    tileSize = ts;
    if (ms.x > 0 || ms.y > 0) mapSize = ms;
}

void Shader_Tiled::Init() {
    static constexpr XY corners[4] = { {0, 0}, {0, 1}, {1, 0}, {1, 1} };
    static constexpr std::string_view vs = R"(
cbuffer View : register(b0) {
    float2 uCxy;
    float2 _pad;
}

Texture2D samples : register(t0);

struct I {
    float2 corner : POSITION;
    float4 posScale : POSSCALE;
    float4 tileMap : TILEMAP;
};

struct O {
    float4 position : SV_POSITION;
    float2 outUv : TEXCOORD0;
    nointerpolation float4 tileSizeOutSize : TEXCOORD1;
    nointerpolation float2 invTextureSize : TEXCOORD2;
};

O main(I i) {
    O o;
    float2 tile = i.tileMap.xy;
    float2 map = i.tileMap.zw;
    float2 size = map * tile;
    float2 uv = size * i.corner;
    float2 off = -size * .5;
    o.position = float4((i.posScale.xy + uv + off) * i.posScale.zw * uCxy, 0, 1);
    o.outUv = uv;
    o.tileSizeOutSize = float4(tile, size);
    uint w, h;
    samples.GetDimensions(w, h);
    o.invTextureSize = 1.0 / float2(w, h);
    return o;
})";
    static constexpr std::string_view ps = R"(
Texture2D samples : register(t0);
SamplerState sampleSamp : register(s0);
Texture2D<uint2> mapData : register(t1);
SamplerState mapSamp : register(s1);

struct I {
    float4 position : SV_POSITION;
    float2 outUv : TEXCOORD0;
    nointerpolation float4 tileSizeOutSize : TEXCOORD1;
    nointerpolation float2 invTextureSize : TEXCOORD2;
};

float4 main(I i) : SV_TARGET {
    float2 tile = i.tileSizeOutSize.xy;
    float2 size = i.tileSizeOutSize.zw;
    int2 index = int2(i.outUv / tile);
    index.y = int(size.y / tile.y) - 1 - index.y;
    uint2 d = mapData.Load(int3(index, 0));
    float mul = float(d.y) / 255;
    float2 tuv = i.outUv - float2(index) * tile;
    float2 uv = float2(
        tuv.x * .999999 + d.x * tile.x,
        (tile.y - (tuv.y - tile.y * floor(tuv.y / tile.y))) * .999999
    );
    float4 c = samples.Sample(sampleSamp, uv * i.invTextureSize);
    return c * mul;
})";
    pipeline.Init(vs, ps, {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, false, 0},
        {"POSSCALE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, true, 1},
        {"TILEMAP", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, true, 1}
    }, sizeof(XY), sizeof(Shader_TiledData));
    pipeline.UpdateVertices(corners, 4);
}

void Shader_Tiled::Begin() {
    assert(!GameBase::instance->shader);
    pipeline.Bind(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    SetCxy(GameBase::instance->windowSize, GameBase::instance->flipY);
}

void Shader_Tiled::End() {
    assert(GameBase::instance->shader == this);
    if (count) Commit();
}

void Shader_Tiled::Commit() {
    if (!count) return;
    pipeline.UpdateInstances(data.get(), static_cast<UINT>(count));
    BindTexture(0, lastTexture);
    DX11BindShaderResource(1, lastTiledTexture->srv.Get(), lastTiledTexture->sampler.Get());
    pipeline.Draw(4, static_cast<UINT>(count));
    GameBase::instance->drawVerts += count * 6;
    ++GameBase::instance->drawCall;
    lastTexture = nullptr;
    lastTiledTexture = nullptr;
    count = 0;
}

Shader_TiledData* Shader_Tiled::Alloc(TextureHandle tex, GLTiledTexture* tiled) {
    assert(GameBase::instance->shader == this && tex && tiled);
    if (count + 1 > bufLen || (lastTexture && lastTexture != tex) || (lastTiledTexture && lastTiledTexture != tiled)) Commit();
    lastTexture = tex;
    lastTiledTexture = tiled;
    auto out = &data[count++];
    out->mapSize = { static_cast<float>(tiled->mapSize.x), static_cast<float>(tiled->mapSize.y) };
    return out;
}

Shader_TiledData* Shader_Tiled::Alloc(Shared<GLTexture> const& sample, Shared<GLTiledTexture> const& tiled) {
    return Alloc(sample.pointer, tiled.pointer);
}

}
