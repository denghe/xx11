cbuffer View : register(b0) {
    float2 cxy;
    float2 offset;
    uint count;
    uint first;
    uint materialCount;
    uint side;
};

ByteAddressBuffer instances : register(t0);
#if SPRITES
ByteAddressBuffer materials : register(t1);
#endif

struct Vertex {
    float4 position : SV_Position;
#if SPRITES
    float2 uv : TEXCOORD0;
#endif
};

struct Primitive {
    nointerpolation float4 color : COLOR0;
#if SPRITES
    nointerpolation float colorplus : TEXCOORD1;
    nointerpolation uint textureIndex : TEXCOORD2;
    nointerpolation uint samplerIndex : TEXCOORD3;
#endif
};

[outputtopology("triangle")]
[numthreads(32, 1, 1)]
void MeshMain(uint3 group : SV_GroupID, out vertices Vertex verticesOut[128],
              out indices uint3 triangles[64], out primitives Primitive attributes[64]) {
    // One wave per group. Use lane order for both input and output, including
    // when the hardware packs the 32 threads into a partially active wave.
    uint lane = WaveGetLaneCount() == 32 ? WaveGetLaneIndex() : WavePrefixCountBits(true);
    uint index = first + group.x * 32 + lane;
    bool visible = index < count;
    Vertex corners[4];
    Primitive attr;
    uint rgba;
    if (visible) {
#if SPRITES
        uint4 item = instances.Load4(index * 16);
        float2 position = asfloat(item.xy) + offset;
        rgba = item.z;
        visible = item.w < materialCount;
        if (visible) {
            uint base = item.w * 48;
            float4 anchorScale = asfloat(materials.Load4(base));
            float2 angleGain = asfloat(materials.Load2(base + 16));
            float4 rect = float4(materials.Load<uint16_t4>(base + 24));
            uint4 binding = materials.Load4(base + 32);
            float2 textureSize = asfloat(binding.xy);
            attr.colorplus = angleGain.y;
            attr.textureIndex = binding.z;
            attr.samplerIndex = binding.w;
            float s, c;
            sincos(angleGain.x, s, c);
            float2 wh = anchorScale.zw * rect.zw;
            [unroll] for (uint i = 0; i < 4; ++i) {
                float2 corner = float2(i >> 1, i & 1);
                float2 d = (corner - anchorScale.xy) * wh;
                float2 p = position + float2(d.x * c - d.y * s, d.x * s + d.y * c);
                corners[i].position = float4(p * cxy, 0, 1);
                corners[i].uv = float2(rect.x + corner.x * rect.z,
                                       rect.y + rect.w - corner.y * rect.w) / textureSize;
            }
        }
#else
        float2 position = float2(instances.Load<int16_t2>(index * 8)) + offset;
        rgba = instances.Load(index * 8 + 4);
        [unroll] for (uint i = 0; i < 4; ++i) {
            float2 p = position + float2(i >> 1, i & 1) * side;
            corners[i].position = float4(p * cxy, 0, 1);
        }
#endif
    }
    if (visible) {
#if SPRITES
        float2 lo = corners[0].position.xy, hi = lo;
        [unroll] for (uint i = 1; i < 4; ++i) {
            lo = min(lo, corners[i].position.xy);
            hi = max(hi, corners[i].position.xy);
        }
#else
        float2 lo = min(corners[0].position.xy, corners[3].position.xy);
        float2 hi = max(corners[0].position.xy, corners[3].position.xy);
#endif
        visible = all(float4(lo, -hi) <= 1);
    }

    uint slot = WavePrefixCountBits(visible);
    uint live = WaveActiveCountBits(visible);
    SetMeshOutputCounts(live * 4, live * 2);
    if (visible) {
        uint v = slot * 4, t = slot * 2;
        [unroll] for (uint i = 0; i < 4; ++i) verticesOut[v + i] = corners[i];
        triangles[t] = v + uint3(0, 1, 2);
        triangles[t + 1] = v + uint3(2, 1, 3);
        attr.color = float4((rgba >> uint4(0, 8, 16, 24)) & 255) * (1.0 / 255.0);
        attributes[t] = attr;
        attributes[t + 1] = attr;
    }
}

float4 PixelMain(Vertex v, Primitive attr) : SV_Target {
    float4 c = attr.color;
#if SPRITES
    Texture2D<float4> tex = ResourceDescriptorHeap[NonUniformResourceIndex(attr.textureIndex)];
    SamplerState samp = SamplerDescriptorHeap[NonUniformResourceIndex(attr.samplerIndex)];
    c *= tex.Sample(samp, v.uv);
    return float4((c.rgb + 0.00001) * attr.colorplus, c.a);
#else
    return float4(c.rgb + 0.00001, c.a);
#endif
}
