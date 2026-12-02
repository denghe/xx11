#include "xx_gamebase.h"

namespace xx {

int32_t Shader_NumbersData::FillTxt(std::string_view s) {
    assert(!s.empty() && s.size() <= 15);
    auto bytes = reinterpret_cast<uint8_t*>(numbers);
    for (size_t i = 0; i < s.size(); ++i) {
        bytes[i] = static_cast<uint8_t>(s[i] - '0');
    }
    bytes[15] = static_cast<uint8_t>(s.size());
    return static_cast<int32_t>(s.size());
}

int32_t Shader_NumbersData::FillTxt(int32_t n, bool includeSignal) {
    std::string s;
    if (includeSignal) {
        s.push_back(n >= 0 ? char(58) : char(59));
        Append(s, static_cast<uint32_t>(n >= 0 ? n : -static_cast<int64_t>(n)));
    } else {
        Append(s, static_cast<uint32_t>(n >= 0 ? n : -static_cast<int64_t>(n)));
    }
    return FillTxt(s);
}

void Shader_NumbersData::FillBase(XY p, XY s, RGBA8 c) {
    pos = p;
    scale = s;
    color = c;
}

int32_t Shader_NumbersData::Fill(XY p, XY s, RGBA8 c, std::string_view n) {
    FillBase(p, s, c);
    return FillTxt(n);
}

int32_t Shader_NumbersData::Fill(XY p, XY s, RGBA8 c, int32_t n, bool includeSignal) {
    FillBase(p, s, c);
    return FillTxt(n, includeSignal);
}

void Shader_Numbers::Init() {
    static constexpr XY corners[4] = { {0, 0}, {0, 1}, {1, 0}, {1, 1} };
    static constexpr std::string_view vs = R"(
cbuffer View : register(b0) {
    float2 uCxy;
    float2 _pad;
}

struct I {
    float2 corner : POSITION;
    float4 posScale : POSSCALE;
    float4 color : COLOR;
    uint4 numbers : NUMBERS;
};

struct O {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    nointerpolation uint4 numbers : TEXCOORD1;
};

O main(I i) {
    O o;
    float len = float(i.numbers.w >> 24);
    float2 sz = float2(9 * len, 13);
    o.position = float4((i.posScale.xy + sz * i.corner * i.posScale.zw) * uCxy, 0, 1);
    o.color = i.color;
    o.uv = float2(9 * len * i.corner.x, 13 - 13 * i.corner.y);
    o.numbers = i.numbers;
    return o;
})";
    static constexpr std::string_view ps = R"(
Texture2D tex0 : register(t0);
SamplerState samp0 : register(s0);

struct I {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    nointerpolation uint4 numbers : TEXCOORD1;
};

float4 main(I i) : SV_TARGET {
    uint nchar = uint(i.uv.x / 9);
    uint row = nchar >> 2;
    uint col = nchar - (row << 2);
    uint n = (i.numbers[row] >> (col << 3)) & 255;
    float2 uv = float2(10 * n + i.uv.x - nchar * 9, i.uv.y) / float2(120, 13);
    return i.color * tex0.Sample(samp0, uv);
})";
    pipeline.Init(vs, ps, {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, false, 0},
        {"POSSCALE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, true, 1},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 16, true, 1},
        {"NUMBERS", 0, DXGI_FORMAT_R32G32B32A32_UINT, 1, 20, true, 1}
    }, sizeof(XY), sizeof(Shader_NumbersData));
    pipeline.UpdateVertices(corners, 4);
}

void Shader_Numbers::Begin() {
    assert(!GameBase::instance->shader);
    pipeline.Bind(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    SetCxy(GameBase::instance->windowSize, GameBase::instance->flipY);
}

void Shader_Numbers::End() {
    assert(GameBase::instance->shader == this);
    if (count) Commit();
}

void Shader_Numbers::Commit() {
    if (!count) return;
    pipeline.UpdateInstances(data.get(), static_cast<UINT>(count));
    BindTexture(0, &GameBase::instance->embed.png_numbers);
    pipeline.Draw(4, static_cast<UINT>(count));
    GameBase::instance->drawVerts += count * 6;
    ++GameBase::instance->drawCall;
    count = 0;
}

Shader_NumbersData* Shader_Numbers::Alloc(int32_t num) {
    assert(GameBase::instance->shader == this && num > 0 && num <= maxNums);
    if (count + num > maxNums) Commit();
    auto out = &data[count];
    count += num;
    return out;
}

void Shader_Numbers::Draw(Shader_NumbersData const* buf, int32_t len) {
    std::memcpy(Alloc(len), buf, sizeof(Shader_NumbersData) * len);
}

void Shader_Numbers::Draw(Shader_NumbersData const& d) {
    Draw(&d, 1);
}

}
