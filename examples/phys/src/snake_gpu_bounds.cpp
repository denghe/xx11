#include "pch.h"
#include "snake_gpu.h"
#include "snake_motion.h"
#include <bit>
#if XX_DX_VERSION == 11
#include <stdexcept>
#endif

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
#if XX_DX_VERSION == 11

    void Check(HRESULT hr, char const* operation) {
        if (FAILED(hr)) throw std::runtime_error(std::format("Snake GPU bounds {} failed: 0x{:08X}", operation, uint32_t(hr)));
    }
#endif
}

void GpuSolver::InitBounds() {
#if XX_DX_VERSION == 11
    auto device = xx::DX11GetDevice();
    ComPtr<ID3DBlob> code, errors;
    auto hr = D3DCompile(boundsSource.data(), boundsSource.size(), "snake_bounds", nullptr, nullptr,
        "main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr)) {
        auto detail = errors ? std::string(static_cast<char const*>(errors->GetBufferPointer()), errors->GetBufferSize()) : "no diagnostics";
        throw std::runtime_error("Snake GPU bounds compile: " + detail);
    }
    Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &boundsShader),
        "create shader");
    D3D11_BUFFER_DESC description{};
    description.ByteWidth = 4 * sizeof(uint32_t);
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    description.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    description.StructureByteStride = sizeof(uint32_t);
    Check(device->CreateBuffer(&description, nullptr, &boundsResult), "create result buffer");
    Check(device->CreateUnorderedAccessView(boundsResult.Get(), nullptr, &boundsWrite), "create result view");

    description.Usage = D3D11_USAGE_STAGING;
    description.BindFlags = 0;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    description.MiscFlags = 0;
    description.StructureByteStride = 0;
    Check(device->CreateBuffer(&description, nullptr, &boundsStaging), "create staging buffer");
#else
    boundsShader.Init(boundsSource);
    boundsResult.Init(4 * sizeof(uint32_t), true);
#endif
}

TrackBounds GpuSolver::ReadBounds() {
    if (!prepared || !activeCount) return {};
    xx::GameBase::instance->ShaderEnd();
#if XX_DX_VERSION == 11
    auto context = xx::DX11GetContext();
    auto constants = dispatchConstants.Get();
    auto output = boundsWrite.Get();
    UINT zeros[4]{};
    context->ClearUnorderedAccessViewUint(output, zeros);
    context->CSSetConstantBuffers(0, 1, &constants);
    ID3D11ShaderResourceView* views[]{descriptors.view.Get(), stateView.Get()};
    context->CSSetShaderResources(0, 2, views);
    context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
    context->CSSetShader(boundsShader.Get(), nullptr, 0);
    context->Dispatch((activeCount + 63) / 64, 1, 1);
    output = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
    ID3D11ShaderResourceView* nullViews[2]{};
    context->CSSetShaderResources(0, 2, nullViews);
    context->CSSetShader(nullptr, nullptr, 0);

    context->CopyResource(boundsStaging.Get(), boundsResult.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context->Map(boundsStaging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read result");
    auto keys = static_cast<uint32_t const*>(mapped.pData);
#else
    uint32_t keys[4]{};
    boundsResult.Upload(keys, sizeof(keys));
    uint32_t constants[4]{activeCount, stateStride};
    boundsShader.Dispatch((activeCount + 63) / 64, 1, {descriptors.buffer, state}, {boundsResult},
        constants, sizeof(constants));
    boundsResult.Read(keys, sizeof(keys));
#endif
    TrackBounds bounds{{-DecodeBound(keys[0]), -DecodeBound(keys[1])}, {DecodeBound(keys[2]), DecodeBound(keys[3])}};
#if XX_DX_VERSION == 11
    context->Unmap(boundsStaging.Get(), 0);
#endif
    return bounds;
}
}
