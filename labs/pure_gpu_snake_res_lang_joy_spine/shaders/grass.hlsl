#define MIXED_RIGS
#define MAX_INFLUENCES 5
#include "../../gpu_spine38/spine.hlsl"

Texture2D<float4> plants[6] : register(t8);
StructuredBuffer<uint> cells : register(t7);
// Cell layout mirrors shaders/game.h.
static const uint COLS = 33, ROWS = 17, CELL_SIZE = 36, CELL_KIND_MASK = 0xe0000000u;
struct GrassPixel {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation uint layer : TEXCOORD1;
    nointerpolation float light : TEXCOORD2;
    nointerpolation float rootY : TEXCOORD3;
    nointerpolation float onSnake : TEXCOORD4;
};

struct GrassTargets {
    float4 color : SV_Target0;
    float root : SV_Target1;
};

GrassPixel GrassVS(uint code : SV_VertexID, uint batch : SV_InstanceID) {
    // Reuse the shared frame fields for the first plant, the batch stride and the scale slider.
    Instance plant = instances[clipFirst + batch * columns + (code >> 16)];
    Vertex v = vertices[code & 65535];
    // Gpu::drawGrass stores the user's size multiplier in the unused fade field.
    float scale = plant.scale * fade;
    float2 xy = plant.base + skin(plant.pose, v, (State)0) * float2(plant.flip, -1) * scale;
    // Depth is the screen Y of the rig root bone, normalized by the board height.
    float rootY = plant.base.y - poses[plant.pose].pos.y * scale;
    GrassPixel o;
    o.position = float4(xy / float2(cellWidth, cellHeight) * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = v.uv;
    o.layer = plant.layer;
    o.light = plant.light;
    o.rootY = saturate(rootY / cellHeight);
    int2 rootCell = clamp(int2(plant.base / CELL_SIZE), int2(0, 0), int2(COLS - 1, ROWS - 1));
    uint rootValue = cells[rootCell.y * COLS + rootCell.x];
    o.onSnake = rootValue != 0 && (rootValue & CELL_KIND_MASK) == 0 ? 1.0 : 0.0;
    return o;
}

GrassTargets GrassPS(GrassPixel p) {
    float4 c = plants[NonUniformResourceIndex(p.layer)].SampleLevel(linearClamp, p.uv, 0);
    GrassTargets o;
    o.color = float4(c.rgb * p.light * c.a, c.a);
    // Pack root Y (15 bits) and the snake-cell root flag (1 bit) into one
    // monotonic key so max blending keeps the flag of the front-most root.
    uint key = uint(floor(p.rootY * 32767.0)) * 2u + uint(p.onSnake > 0.5);
    o.root = c.a > 0.002 ? float(key) / 65535.0 : 0;
    return o;
}
