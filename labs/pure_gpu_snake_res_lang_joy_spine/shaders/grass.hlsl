#define MIXED_RIGS
#define MAX_INFLUENCES 5
#include "../../gpu_spine38/spine.hlsl"

Texture2D<float4> plants[6] : register(t8);
struct GrassPixel {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation uint layer : TEXCOORD1;
    nointerpolation float light : TEXCOORD2;
};

GrassPixel GrassVS(uint code : SV_VertexID, uint batch : SV_InstanceID) {
    // Reuse the shared frame fields for the first plant, the batch stride and the scale slider.
    Instance plant = instances[clipFirst + batch * columns + (code >> 16)];
    Vertex v = vertices[code & 65535];
    // Gpu::drawGrass stores the user's size multiplier in the unused fade field.
    float2 xy = plant.base + skin(plant.pose, v, (State)0) * float2(plant.flip, -1) * (plant.scale * fade);
    GrassPixel o;
    o.position = float4(xy / float2(cellWidth, cellHeight) * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = v.uv;
    o.layer = plant.layer;
    o.light = plant.light;
    return o;
}

float4 GrassPS(GrassPixel p) : SV_Target {
    float4 c = plants[NonUniformResourceIndex(p.layer)].SampleLevel(linearClamp, p.uv, 0);
    return float4(c.rgb * p.light * c.a, c.a);
}
