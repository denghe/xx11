#include "pch.h"
#include "snake_gpu.h"
#include "snake_motion.h"
#include <bit>

namespace snake {
namespace {
    constexpr std::string_view boundsSource = R"(
struct Input {
    uint headOffset, headCount, partCount, operation;
    float scale, minimum, maximum, pad;
    float2 center; float2 padding;
};
StructuredBuffer<Input> inputs : register(t0);
StructuredBuffer<float4> poses : register(t1);
RWStructuredBuffer<uint> result : register(u0);
cbuffer DispatchInfo : register(b0) { uint snakeCount, stateStride; uint2 dispatchPadding; };

// Map IEEE floats to unsigned keys in numeric order for SM5 integer atomics.
uint ordered(float value) {
    uint bits = asuint(value);
    return bits ^ ((bits & 0x80000000u) ? 0xffffffffu : 0x80000000u);
}

// Each row reads adjacent snakes from part-major storage. Four rows split
// each chain, including the head and tail, without touching unused slots.
groupshared float4 sides[256];
[numthreads(64,4,1)]
void main(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    float4 bounds = -3.402823e38;
    if (id.x < snakeCount) {
        Input input = inputs[id.x];
        for (uint part = id.y; part < input.partCount; part += 4) {
            float2 p = input.center + poses[part * stateStride + id.x].xy;
            bounds = max(bounds, float4(-p, p));
        }
        bounds += length(float2(96, 64)) * input.scale;
    }
    // Negated minima let all four sides use the same max reduction.
    sides[lane] = bounds;
    [unroll] for (uint width = 128; width > 0; width >>= 1) {
        GroupMemoryBarrierWithGroupSync();
        if (lane < width) sides[lane] = max(sides[lane], sides[lane + width]);
    }
    if (lane == 0) {
        InterlockedMax(result[0], ordered(sides[0].x));
        InterlockedMax(result[1], ordered(sides[0].y));
        InterlockedMax(result[2], ordered(sides[0].z));
        InterlockedMax(result[3], ordered(sides[0].w));
    }
})";

    float DecodeBound(uint32_t key) {
        return std::bit_cast<float>(key ^ ((key & 0x80000000u) ? 0x80000000u : 0xffffffffu));
    }
}

void GpuSolver::InitBounds() {
    boundsShader.Init(boundsSource);
    boundsResult.Init(4 * sizeof(uint32_t), true);
}

TrackBounds GpuSolver::ReadBounds() {
    if (!prepared || !activeCount) return {};
    xx::GameBase::instance->ShaderEnd();
    uint32_t keys[4]{};
    boundsResult.Upload(keys, sizeof(keys));
    uint32_t constants[4]{activeCount, stateStride};
    boundsShader.Dispatch((activeCount + 63) / 64, 1, {descriptors.buffer, state}, {boundsResult},
        constants, sizeof(constants));
    boundsResult.Read(keys, sizeof(keys));
    TrackBounds bounds{{-DecodeBound(keys[0]), -DecodeBound(keys[1])}, {DecodeBound(keys[2]), DecodeBound(keys[3])}};
    return bounds;
}
}
