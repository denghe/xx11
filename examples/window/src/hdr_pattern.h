#pragma once
#include <xx_dx11.h>

// Sample-only, steady linear-light patches. Coordinates are design units from p7.
struct HDRPattern {
	static constexpr float left{ 448.f }, width{ 808.f }, gap{ 8.f };
	static constexpr float grayTop{ 104.f }, rgbTop{ 320.f }, whiteTop{ 536.f };
	static constexpr float grayHeight{ 88.f }, rgbHeight{ 88.f }, whiteHeight{ 96.f };
	static constexpr std::array<float, 8> grayLevels{ 0.f, 0.001f, 0.003f, 0.01f, 0.05f, 0.18f, 0.5f, 1.f };
	xx::DX11Pipeline pipeline;

	static constexpr float PatchWidth(unsigned count) {
		return (width - gap * (count - 1)) / count;
	}

	static constexpr float PatchCenter(unsigned index, unsigned count) {
		return left + (PatchWidth(count) + gap) * index + PatchWidth(count) * 0.5f;
	}

	void Init() {
		pipeline.Init(R"(
struct VOut { float4 position : SV_POSITION; float2 uv : TEXCOORD0; };
VOut main(uint id : SV_VertexID) {
    VOut o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.position = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
)", R"(
cbuffer Pattern : register(b0) {
    float4 layout;       // visible design width/height, patch left/width
    float4 rows;         // gray/RGB/white top, column gap
    float4 heights;      // gray/RGB/white height, unused
    float4 grayLevels[2];
};
bool InPatch(float2 p, float top, float height, uint count, out uint index) {
    float x = p.x - layout.z;
    float cellWidth = (layout.w - rows.w * (count - 1)) / count;
    index = (uint)max(0.0, floor(x / (cellWidth + rows.w)));
    return p.y >= top && p.y < top + height && x >= 0 && x < layout.w
        && index < count && x - index * (cellWidth + rows.w) < cellWidth;
}
float Encode(float value) {
    return value <= 0.0031308 ? 12.92 * value : 1.055 * pow(value, 1.0 / 2.4) - 0.055;
}
float4 main(float4 position : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET {
    float2 p = uv * layout.xy;
    float3 linearColor = float3(0.012, 0.012, 0.012);
    uint i;
    if (InPatch(p, rows.x, heights.x, 8, i)) {
        float level = grayLevels[i / 4][i % 4];
        linearColor = float3(level, level, level);
    }
    if (InPatch(p, rows.y, heights.y, 3, i)) {
        linearColor = i == 0 ? float3(1, 0, 0) : (i == 1 ? float3(0, 1, 0) : float3(0, 0, 1));
    }
    if (InPatch(p, rows.z, heights.z, 4, i)) {
        float level = (float)(1u << i);
        linearColor = float3(level, level, level);
    }
    // Keep extended sRGB values > 1 in the FP16 scene. The final pass decodes
    // gamma and multiplies by paperWhiteNits / 80; do not apply that scale here.
    return float4(Encode(linearColor.r), Encode(linearColor.g), Encode(linearColor.b), 1);
}
)");
	}

	void Draw(float visibleWidth, float visibleHeight) {
		std::array<float, 20> constants{
			visibleWidth, visibleHeight, left, width,
			grayTop, rgbTop, whiteTop, gap,
			grayHeight, rgbHeight, whiteHeight, 0.f,
			grayLevels[0], grayLevels[1], grayLevels[2], grayLevels[3],
			grayLevels[4], grayLevels[5], grayLevels[6], grayLevels[7]
		};
		pipeline.Bind();
		pipeline.SetConstants(0, constants.data(), static_cast<UINT>(sizeof(constants)), false, true);
		pipeline.Draw(3);
	}
};
