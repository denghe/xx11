#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <functional>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <windows.h>
#include <wrl/client.h>

namespace gpu38 {
using Microsoft::WRL::ComPtr;
using Resource = ComPtr<ID3D12Resource>;
using Clock = std::chrono::steady_clock;
using uint = unsigned;
constexpr auto format = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr uint maxBatch = 32;
struct Range {
    uint start, count;
};
struct Bone {
    int parent;
    float x, y, rotation, sx, sy, hx, hy;
    Range rotate, translate, scale, shear;
    uint mode;
};
struct Key {
    float time, x, y, c1, c2, c3, c4;
};
struct Vertex {
    float u, v;
    uint first, count;
    Range rg, ba, visible;
    float red, green, blue, alpha;
    uint additive, clipped;
    Range alternate;
    uint colorLayer, visibilityLayer;
    Range darkRG, darkB;
    float darkR, darkG, darkBlue;
};
struct Weight {
    float x, y, factor;
    uint bone;
    Range deform, secondDeform;
};
struct World {
    float a, c, b, d, x, y;
};
struct Instance {
    float x, y, size, phase, speed, light;
    uint first, n, pose, layer;
    float duration, flip;
};
static_assert(sizeof(Instance) == 48);
struct Camera {
    float zoom = 1, x = 0, y = 0;

    void zoomAt(float px, float py, float steps) {
        float next = std::clamp(zoom * std::pow(1.2f, steps), 0.25f, 256.f);
        x += (px - x) * (1 - next / zoom);
        y += (py - y) * (1 - next / zoom);
        zoom = next;
    }
};

struct Bounds {
    float x, y, w, h;
};
struct ProbePoint {
    float x, y, visible, r, g, b, a, dr, dg, db;
};
// Track zero can alternate between two clips. Higher tracks replace keyed properties only.
enum Playback : uint { Single, Transition, Overlay, Triple, TransitionOverlay, Queued };
struct Frame {
    uint count, bones, columns, rows;
    float cycles, duration, cw, ch;
    Camera camera{};
    uint commandCount;
    uint vertexCount, clipBone, morphs, clipFirst;
    Bounds bounds;
    uint clipSize, scratch, sampleBase;
    uint mode;
    float secondDuration, thirdDuration, elapsed, fade;
    float targetX, targetY;
    int targetBone = -1;
    float switchAt = -1, previousAt = -1;
    uint reverse = 0;
    float alpha = 1, firstSwitch = -1;
    int followX = -1;
    Range order{};
    uint orderLayer = 0;
    uint queueBase = 0, queueSize = 0, queueStart = 0;
    float delta = -1;
    uint eventStride = 0;
    void switchClip(float now) {
        if (mode != Transition && mode != TransitionOverlay)
            return;
        if (switchAt >= 0 && (now - switchAt) * (count == 1 ? 1.f : .8f) < fade)
            return;
        if (firstSwitch < 0)
            firstSwitch = now;
        previousAt = switchAt;
        reverse = 1 - reverse;
        switchAt = now;
    }
    void aimAt(int bone, float x, float y, float width, float height) {
        targetBone = bone;
        targetX = 2 * x / width - 1;
        targetY = 1 - 2 * y / height;
    }
};
constexpr uint frameWords = sizeof(Frame) / sizeof(uint);
static_assert(sizeof(Bone) == 68 && sizeof(World) == 24 && sizeof(Frame) == 180 && sizeof(Vertex) == 108);

inline void require(bool ok, const char *why) {
    if (!ok)
        throw std::runtime_error(why);
}
inline void check(HRESULT hr) {
    if (FAILED(hr)) {
        char msg[80];
        snprintf(msg, sizeof msg, "D3D failure 0x%08lx", hr);
        throw std::runtime_error(msg);
    }
}
inline std::string_view resource(int id, const char *name) {
    auto info = FindResource(nullptr, MAKEINTRESOURCE(id), RT_RCDATA);
    require(info != nullptr, name);
    auto handle = LoadResource(nullptr, info);
    auto bytes = static_cast<const char *>(LockResource(handle));
    auto size = SizeofResource(nullptr, info);
    require(bytes && size, name);
    return {bytes, size};
}

inline D3D12_SHADER_BYTECODE dxil(int id) {
    auto bytes = resource(id, "Missing SM 6.0 shader");
    return {bytes.data(), bytes.size()};
}

struct Runtime {
    ComPtr<IDXGIFactory6> factory;
    ComPtr<IDXGIAdapter3> memoryAdapter;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> cs, probe, draw;
    ComPtr<ID3D12DescriptorHeap> srv, rtv;
    ComPtr<ID3D12QueryHeap> queries;
    Resource pathData, commands, weights, target, texture, defs, keys, vertices, indices, poses;
    UINT64 ticket = 0, hz = 0;
    uint width, height, indexCount;
    Frame frame{};
    static constexpr auto poseRead =
        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    Runtime(uint w, uint h, uint indicesCount) : width(w), height(h), indexCount(indicesCount) {}
    Runtime(const Runtime &) = delete;
    void initDevice() {
        check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)));
        ComPtr<IDXGIAdapter1> adapter;
        check(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                  IID_PPV_ARGS(&adapter)));
        check(adapter.As(&memoryAdapter));
        DXGI_ADAPTER_DESC1 desc{};
        check(adapter->GetDesc1(&desc));
        require(!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE), "Hardware adapter required");
        if (!frame.columns)
            printf("GPU %ls, %ux%u, %u instances, %u triangles\n", desc.Description, width, height, frame.count,
                   indexCount / 3);
        else
            printf("GPU %ls, %ux%u, %u instances, %ux%u grid, %u triangles\n", desc.Description, width, height,
                   frame.count, frame.columns, frame.rows, indexCount / 3 * (frame.columns ? frame.count : 1));
        check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q{};
        check(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
        check(queue->GetTimestampFrequency(&hz));
        D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_0};
        check(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof sm));
        require(sm.HighestShaderModel >= D3D_SHADER_MODEL_6_0, "SM 6.0 required");
        check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    }
    Resource create(D3D12_RESOURCE_DESC desc, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) {
        Resource res;
        D3D12_HEAP_PROPERTIES heap{type};
        check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                              IID_PPV_ARGS(&res)));
        return res;
    }
    Resource buffer(UINT64 size, D3D12_HEAP_TYPE type) {
        D3D12_RESOURCE_DESC d{D3D12_RESOURCE_DIMENSION_BUFFER, 0, size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                              D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
        if (type == D3D12_HEAP_TYPE_DEFAULT)
            d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return create(d, type,
                      type == D3D12_HEAP_TYPE_UPLOAD     ? D3D12_RESOURCE_STATE_GENERIC_READ
                      : type == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST
                                                         : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    void transition(ID3D12Resource *res, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after,
                    ID3D12GraphicsCommandList *list = nullptr) {
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {res, 0, before, after};
        (list ? list : cmd.Get())->ResourceBarrier(1, &b);
    }
    template <class T> Resource upload(const T *data, size_t count) {
        size_t size = count * sizeof(T);
        auto res = buffer(size, D3D12_HEAP_TYPE_UPLOAD);
        void *mapped;
        check(res->Map(0, nullptr, &mapped));
        memcpy(mapped, data, size);
        res->Unmap(0, nullptr);
        return res;
    }

    void pipeline(int animate, int vertex, int pixel, int validation = 0) {
        D3D12_ROOT_PARAMETER params[11]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants = {0, 0, frameWords};
        for (uint i = 0; i < 4; i++) {
            params[i + 1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            params[i + 1].Descriptor = {i, 0};
        }
        params[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 4};
        params[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[6].DescriptorTable = {1, &range};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxAnisotropy = 1;
        for (uint i = 7; i <= 8; i++) {
            params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            params[i].Descriptor = {i - 2, 0};
        }
        params[9].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[9].Descriptor = {1, 0};
        params[10].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[10].Descriptor = {7, 0};
        D3D12_ROOT_SIGNATURE_DESC desc{11, params, 1, &sampler};
        ComPtr<ID3DBlob> blob;
        check(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr));
        check(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                          IID_PPV_ARGS(&root)));
        cs = computeState(animate);
        if (validation)
            probe = computeState(validation);
        draw = graphicsState(vertex, pixel);
    }
    ComPtr<ID3D12PipelineState> computeState(int id) {
        ComPtr<ID3D12PipelineState> state;
        D3D12_COMPUTE_PIPELINE_STATE_DESC cp{};
        cp.pRootSignature = root.Get();
        cp.CS = dxil(id);
        check(device->CreateComputePipelineState(&cp, IID_PPV_ARGS(&state)));
        return state;
    }
    enum class Depth { Off, WriteOpaque, Test };
    ComPtr<ID3D12PipelineState> graphicsState(int vertex, int pixel, Depth depthMode = Depth::Off) {
        ComPtr<ID3D12PipelineState> state;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC gp{};
        gp.pRootSignature = root.Get();
        gp.VS = dxil(vertex);
        gp.PS = dxil(pixel);
        gp.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        gp.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        gp.RasterizerState.DepthClipEnable = TRUE;
        gp.BlendState.RenderTarget[0] = {TRUE,
                                         FALSE,
                                         D3D12_BLEND_ONE,
                                         D3D12_BLEND_INV_SRC_ALPHA,
                                         D3D12_BLEND_OP_ADD,
                                         D3D12_BLEND_ONE,
                                         D3D12_BLEND_INV_SRC_ALPHA,
                                         D3D12_BLEND_OP_ADD,
                                         D3D12_LOGIC_OP_NOOP,
                                         D3D12_COLOR_WRITE_ENABLE_ALL};
        gp.SampleMask = UINT_MAX;
        gp.SampleDesc.Count = 1;
        gp.NumRenderTargets = 1;
        gp.RTVFormats[0] = format;
        gp.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        if (depthMode != Depth::Off) {
            gp.DSVFormat = DXGI_FORMAT_D32_FLOAT;
            gp.DepthStencilState.DepthEnable = TRUE;
            gp.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL;
            if (depthMode == Depth::WriteOpaque) {
                gp.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
                gp.NumRenderTargets = 0;
                gp.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
            }
        }
        check(device->CreateGraphicsPipelineState(&gp, IID_PPV_ARGS(&state)));
        return state;
    }
    void dispatchPose(const Frame &dispatch) {
        cmd->SetComputeRoot32BitConstants(0, frameWords, &dispatch, 0);
        // Bind valid fallback buffers on rigs without path commands.
        cmd->SetComputeRootShaderResourceView(10, (pathData ? pathData : defs)->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(8, (weights ? weights : defs)->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(1, defs->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(2, keys->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(7, commands->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(5, poses->GetGPUVirtualAddress());
        cmd->Dispatch((dispatch.count + 63) / 64, 1, 1);
        transition(poses.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, poseRead);
    }
    void bindScene() {
        ID3D12DescriptorHeap *heaps[] = {srv.Get()};
        cmd->SetDescriptorHeaps(1, heaps);
        cmd->SetGraphicsRootSignature(root.Get());
        cmd->SetPipelineState(draw.Get());
        cmd->SetGraphicsRoot32BitConstants(0, frameWords, &frame, 0);
        cmd->SetGraphicsRootShaderResourceView(2, keys->GetGPUVirtualAddress());
        cmd->SetGraphicsRootShaderResourceView(8, weights->GetGPUVirtualAddress());
        cmd->SetGraphicsRootShaderResourceView(3, vertices->GetGPUVirtualAddress());
        cmd->SetGraphicsRootShaderResourceView(4, poses->GetGPUVirtualAddress());
        cmd->SetGraphicsRootDescriptorTable(6, srv->GetGPUDescriptorHandleForHeapStart());
        D3D12_VIEWPORT vp{0, 0, float(width), float(height), 0, 1};
        D3D12_RECT rect{0, 0, LONG(width), LONG(height)};
        cmd->RSSetViewports(1, &vp);
        cmd->RSSetScissorRects(1, &rect);
        auto handle = rtv->GetCPUDescriptorHandleForHeapStart();
        cmd->OMSetRenderTargets(1, &handle, FALSE, nullptr);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }
};
} // namespace gpu38
