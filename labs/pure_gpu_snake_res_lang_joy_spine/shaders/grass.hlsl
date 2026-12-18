#define MIXED_RIGS
#define MAX_INFLUENCES 5
#include "../../gpu_spine38/spine.hlsl"

Texture2D<float4> plants[6] : register(t8);
// Board layout mirrors shaders/game.h. The virtual field adds a one-cell apron
// on every side; the rasterizer crops it to the visible board.
static const float2 boardSize = float2(33, 17) * 36;
static const float2 fieldOrigin = float2(36, 36);
struct GrassPixel {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation uint layer : TEXCOORD1;
    nointerpolation float light : TEXCOORD2;
    nointerpolation float rootY : TEXCOORD3;
    nointerpolation float hue : TEXCOORD4;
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
    // Depth is the screen Y of the rig root bone in the virtual field, normalized
    // by the field height (cw/ch) so apron roots keep values past the board edge.
    float rootY = plant.base.y - poses[plant.pose].pos.y * scale;
    GrassPixel o;
    // Center the visible board inside the field; anything in the apron is clipped.
    o.position = float4((xy - fieldOrigin) / boardSize * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = v.uv;
    o.layer = plant.layer;
    // Brightness comes from the scatter light value; phase seeds the hue shift.
    o.light = plant.light;
    o.rootY = saturate(rootY / cellHeight);
    o.hue = plant.phase;
    return o;
}

float3 ShiftHue(float3 rgb, float seed) {
    float maxc = max(rgb.r, max(rgb.g, rgb.b));
    float minc = min(rgb.r, min(rgb.g, rgb.b));
    float delta = maxc - minc;
    if (delta <= 1e-5) return rgb;
    float h = maxc == rgb.r ? (rgb.g - rgb.b) / delta :
              maxc == rgb.g ? 2 + (rgb.b - rgb.r) / delta :
                              4 + (rgb.r - rgb.g) / delta;
    // Shift hue by up to ±0.10 turns (±36 degrees) around the sampled color.
    h = frac(h / 6 + (seed * 2 - 1) * 0.10);
    float s = delta / maxc;
    float3 p = saturate(abs(frac(h + float3(1, 2.0 / 3.0, 1.0 / 3.0)) * 6 - 3) - 1);
    return (p * s + (1 - s)) * maxc;
}

GrassTargets GrassPS(GrassPixel p) {
    float4 c = plants[NonUniformResourceIndex(p.layer)].SampleLevel(linearClamp, p.uv, 0);
    GrassTargets o;
    o.color = float4(ShiftHue(c.rgb, p.hue) * p.light * c.a, c.a);
    // Max blending keeps the front-most (largest) root Y under each pixel.
    o.root = c.a > 0.002 ? p.rootY : 0;
    return o;
}
