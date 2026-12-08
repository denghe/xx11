#include "pch.h"
#include "voxel_renderer.h"
#include "voxel_mesh_tasks.h"

// Checker shading and barycentric wireframe adapted from Vercidium's meshing
// demo, Copyright (c) 2024 Vercidium. MIT license in
// third_party/licenses/vercidium-meshing-MIT.txt.
// Checker and wireframe shaders adapted from Vercidium's meshing demo.
// Copyright (c) 2024 Vercidium; see third_party/licenses/vercidium-meshing-MIT.txt.
#include <chrono>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace meshing {
namespace {

using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

void Check(HRESULT result, char const* operation) {
    if (FAILED(result)) throw std::runtime_error(operation);
}

double Milliseconds(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

Float3 Subtract(Float3 a, Float3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
float Dot(Float3 a, Float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Float3 Cross(Float3 a, Float3 b) {
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
Float3 Normalize(Float3 value) {
    auto length = std::sqrt(Dot(value, value));
    if (!std::isfinite(length) || length < 1e-6f) throw std::invalid_argument("Invalid voxel camera direction");
    return { value.x / length, value.y / length, value.z / length };
}

struct Matrix4 { float m[4][4]{}; };

Matrix4 Multiply(Matrix4 const& a, Matrix4 const& b) {
    Matrix4 result{};
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c)
        for (int k = 0; k < 4; ++k) result.m[r][c] += a.m[r][k] * b.m[k][c];
    return result;
}

Matrix4 ViewProjection(Camera const& camera, float aspect) {
    if (!(camera.verticalFovDegrees > 1.f && camera.verticalFovDegrees < 179.f)
        || !(camera.nearPlane > 0.f && camera.farPlane > camera.nearPlane)
        || !std::isfinite(camera.farPlane)
        || !std::isfinite(camera.position.x) || !std::isfinite(camera.position.y) || !std::isfinite(camera.position.z)
        || !std::isfinite(camera.target.x) || !std::isfinite(camera.target.y) || !std::isfinite(camera.target.z)) {
        throw std::invalid_argument("Invalid voxel camera parameters");
    }
    auto z = Normalize(Subtract(camera.position, camera.target));
    auto x = Normalize(Cross(camera.up, z));
    auto y = Cross(z, x);
    Matrix4 view{};
    view.m[0][0] = x.x; view.m[0][1] = y.x; view.m[0][2] = z.x;
    view.m[1][0] = x.y; view.m[1][1] = y.y; view.m[1][2] = z.y;
    view.m[2][0] = x.z; view.m[2][1] = y.z; view.m[2][2] = z.z;
    view.m[3][0] = -Dot(x, camera.position);
    view.m[3][1] = -Dot(y, camera.position);
    view.m[3][2] = -Dot(z, camera.position);
    view.m[3][3] = 1.f;
    auto f = 1.f / std::tan(camera.verticalFovDegrees * std::numbers::pi_v<float> / 360.f);
    Matrix4 projection{};
    projection.m[0][0] = f / aspect;
    projection.m[1][1] = f;
    projection.m[2][2] = camera.farPlane / (camera.nearPlane - camera.farPlane);
    projection.m[2][3] = -1.f;
    projection.m[3][2] = camera.nearPlane * camera.farPlane / (camera.nearPlane - camera.farPlane);
    return Multiply(view, projection);
}

struct alignas(16) SceneConstants {
    Matrix4 viewProjection;
    float wireframe{};
    float padding[3]{};
};
struct alignas(16) ChunkConstants { float worldPosition[4]{}; };

constexpr std::string_view vertexShader = R"(
cbuffer Scene : register(b0) {
    row_major float4x4 viewProjection;
    float showWireframe;
    float3 padding;
};
cbuffer Chunk : register(b1) { float4 worldPosition; };
struct Input {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 bary : TEXCOORD0;
    int material : MATERIAL;
};
struct Output {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float2 bary : TEXCOORD1;
    nointerpolation float brightness : COLOR0;
};
Output main(Input i) {
    Output o;
    float3 p = i.position + worldPosition.xyz;
    o.position = mul(float4(p, 1.0), viewProjection);
    o.bary = i.bary;
    if (i.normal.y > 0.5) { o.brightness = 1.0; o.uv = p.xz; }
    else if (i.normal.y < -0.5) { o.brightness = 0.25; o.uv = p.xz; }
    else if (abs(i.normal.x) > 0.5) { o.brightness = 0.75; o.uv = p.zy; }
    else { o.brightness = 0.5; o.uv = p.xy; }
    o.uv *= 2.0;
    return o;
})";

constexpr std::string_view pixelShader = R"(
cbuffer Scene : register(b0) {
    row_major float4x4 viewProjection;
    float showWireframe;
    float3 padding;
};
struct Input {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float2 bary : TEXCOORD1;
    nointerpolation float brightness : COLOR0;
};
float4 main(Input i) : SV_TARGET {
    bool gridX = frac(i.uv.x) > 0.5;
    bool gridY = frac(i.uv.y) > 0.5;
    float3 color = i.brightness * (gridX != gridY ? 1.0 : 0.7);
    if (showWireframe > 0.5) {
        float3 bary = float3(i.bary, 1.0 - i.bary.x - i.bary.y);
        float3 d = max(fwidth(bary), 0.000001);
        float3 a = smoothstep(d * 0.5, d * 1.5, bary);
        color = color * 0.25 + 1.0 - min(min(a.x, a.y), a.z);
    }
    // These checker brightness values are display encoded, matching the
    // sprite renderer and the final SDR/HDR compositor's input convention.
    return float4(saturate(color), 1.0);
})";

// FrameBuffer restores framework bookkeeping. This guard also preserves the
// D3D states changed by the 3D pass, including bindings cleared by FrameBuffer.
class StateRestore {
    ID3D11DeviceContext* context;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> targetDepth;
    int targetWidth{}, targetHeight{};
    ComPtr<ID3D11BlendState> blend;
    FLOAT blendFactor[4]{};
    UINT sampleMask{}, stencilRef{};
    ComPtr<ID3D11DepthStencilState> depth;
    ComPtr<ID3D11RasterizerState> rasterizer;
    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
    UINT viewportCount{ D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE };
    D3D11_RECT scissors[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
    UINT scissorCount{ D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE };
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ID3D11Buffer* vertices[2]{};
    UINT strides[2]{}, offsets[2]{};
    ComPtr<ID3D11Buffer> indices;
    DXGI_FORMAT indexFormat{};
    UINT indexOffset{};
    D3D11_PRIMITIVE_TOPOLOGY topology{};
    ID3D11Buffer* vsConstants[2]{};
    ID3D11Buffer* psConstants[2]{};
    ID3D11ShaderResourceView* vsResources[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT]{};
    ID3D11ShaderResourceView* psResources[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT]{};

public:
    explicit StateRestore(ID3D11DeviceContext* context_) : context(context_) {
        context->OMGetRenderTargets(1, &target, &targetDepth);
        xx::DX11GetRenderTargetSize(targetWidth, targetHeight);
        context->OMGetBlendState(&blend, blendFactor, &sampleMask);
        context->OMGetDepthStencilState(&depth, &stencilRef);
        context->RSGetState(&rasterizer);
        context->RSGetViewports(&viewportCount, viewports);
        context->RSGetScissorRects(&scissorCount, scissors);
        context->IAGetInputLayout(&layout);
        context->VSGetShader(&vs, nullptr, nullptr);
        context->PSGetShader(&ps, nullptr, nullptr);
        context->IAGetVertexBuffers(0, 2, vertices, strides, offsets);
        context->IAGetIndexBuffer(&indices, &indexFormat, &indexOffset);
        context->IAGetPrimitiveTopology(&topology);
        context->VSGetConstantBuffers(0, 2, vsConstants);
        context->PSGetConstantBuffers(0, 2, psConstants);
        context->VSGetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, vsResources);
        context->PSGetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, psResources);
    }

    ~StateRestore() {
        if (target) xx::DX11BindRenderTarget(target.Get(), targetWidth, targetHeight);
        auto originalTarget = target.Get();
        context->OMSetRenderTargets(1, &originalTarget, targetDepth.Get());
        context->OMSetBlendState(blend.Get(), blendFactor, sampleMask);
        context->OMSetDepthStencilState(depth.Get(), stencilRef);
        D3D11_RASTERIZER_DESC rasterDesc{};
        if (rasterizer) rasterizer->GetDesc(&rasterDesc);
        xx::DX11SetScissorEnabled(rasterDesc.ScissorEnable != FALSE);
        context->RSSetState(rasterizer.Get());
        context->RSSetViewports(viewportCount, viewports);
        context->RSSetScissorRects(scissorCount, scissors);
        context->IASetInputLayout(layout.Get());
        context->VSSetShader(vs.Get(), nullptr, 0);
        context->PSSetShader(ps.Get(), nullptr, 0);
        context->IASetVertexBuffers(0, 2, vertices, strides, offsets);
        context->IASetIndexBuffer(indices.Get(), indexFormat, indexOffset);
        context->IASetPrimitiveTopology(topology);
        context->VSSetConstantBuffers(0, 2, vsConstants);
        context->PSSetConstantBuffers(0, 2, psConstants);
        context->VSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, vsResources);
        context->PSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, psResources);
        for (auto* buffer : vertices) if (buffer) buffer->Release();
        for (auto* buffer : vsConstants) if (buffer) buffer->Release();
        for (auto* buffer : psConstants) if (buffer) buffer->Release();
        for (auto* resource : vsResources) if (resource) resource->Release();
        for (auto* resource : psResources) if (resource) resource->Release();
    }
};

}

struct VoxelRenderer::Impl {
    struct GpuChunkMesh {
        Chunk const* owner{};
        uint64_t revision{};
        ComPtr<ID3D11Buffer> vertices;
        UINT vertexCount{};
    };
    xx::DX11Pipeline pipeline;
    xx::FrameBuffer framebuffer;
    xx::Frame frame;
    ComPtr<ID3D11Texture2D> depthTexture;
    ComPtr<ID3D11DepthStencilView> depthView;
    ComPtr<ID3D11DepthStencilState> depthState;
    ComPtr<ID3D11RasterizerState> rasterizer;
    std::vector<GpuChunkMesh> gpuChunks;
    RenderStats stats;
    int width{}, height{};
    uint64_t mapId{};
    uint64_t discardedChunkTotal{};
    size_t nextChunk{};
    MeshTaskQueue tasks;

    ~Impl() { tasks.Shutdown(); } // Join CPU work before releasing any renderer resources.

    void Initialize() {
        if (pipeline.vertexShader && depthState && rasterizer) return;
        auto device = xx::DX11GetDevice();
        if (!device) throw std::runtime_error("VoxelRenderer requires an initialized D3D11 device");
        static_assert(sizeof(VoxelVertex) == 36);
        pipeline.Init(vertexShader, pixelShader, {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(VoxelVertex, position), false, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(VoxelVertex, normal), false, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(VoxelVertex, bary), false, 0 },
            { "MATERIAL", 0, DXGI_FORMAT_R32_SINT, 0, offsetof(VoxelVertex, material), false, 0 }
        }, sizeof(VoxelVertex));
        D3D11_DEPTH_STENCIL_DESC depthDesc{};
        depthDesc.DepthEnable = TRUE;
        depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        depthDesc.DepthFunc = D3D11_COMPARISON_LESS;
        Check(device->CreateDepthStencilState(&depthDesc, &depthState), "Could not create voxel depth state");
        D3D11_RASTERIZER_DESC rasterDesc{};
        rasterDesc.FillMode = D3D11_FILL_SOLID;
        rasterDesc.CullMode = D3D11_CULL_BACK;
        rasterDesc.FrontCounterClockwise = TRUE;
        rasterDesc.DepthClipEnable = TRUE;
        Check(device->CreateRasterizerState(&rasterDesc, &rasterizer), "Could not create voxel rasterizer");
        framebuffer.Init();
    }

    void Resize(int width_, int height_) {
        if (width == width_ && height == height_) return;
        auto texture = xx::MakeShared<xx::GLTexture>();
        texture->Make({ static_cast<float>(width_), static_cast<float>(height_) }, false);
        texture->SetParm(xx::GL_LINEAR, xx::GL_CLAMP_TO_EDGE);
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width_; desc.Height = height_;
        desc.MipLevels = 1; desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        ComPtr<ID3D11Texture2D> newDepth;
        ComPtr<ID3D11DepthStencilView> newDepthView;
        auto device = xx::DX11GetDevice();
        Check(device->CreateTexture2D(&desc, nullptr, &newDepth), "Could not create voxel depth texture");
        Check(device->CreateDepthStencilView(newDepth.Get(), nullptr, &newDepthView), "Could not create voxel depth view");
        frame = std::move(texture);
        depthTexture = std::move(newDepth);
        depthView = std::move(newDepthView);
        width = width_; height = height_;
    }

    void Rebuild(Map& map) {
        stats = {};
        auto const& chunks = map.Chunks();
        if (mapId != map.Id()) {
            tasks.CancelAll();
            gpuChunks.clear();
            mapId = map.Id();
            nextChunk = 0;
        }
        gpuChunks.resize(chunks.size());
        auto completed = tasks.Poll(map, [&](MeshResult const& result) {
            if (result.error) return; // Still dirty; a later frame can retry.
            auto& chunk = *chunks[result.chunkIndex];
            auto& gpu = gpuChunks[result.chunkIndex];
            auto const start = Clock::now();
            try {
                if (result.vertices.size() > std::numeric_limits<UINT>::max() / sizeof(VoxelVertex))
                    throw std::length_error("Voxel chunk vertex buffer exceeds D3D11 limits");
                ComPtr<ID3D11Buffer> newBuffer;
                if (!result.vertices.empty()) {
                    D3D11_BUFFER_DESC desc{};
                    desc.ByteWidth = static_cast<UINT>(result.vertices.size() * sizeof(VoxelVertex));
                    desc.Usage = D3D11_USAGE_IMMUTABLE;
                    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                    D3D11_SUBRESOURCE_DATA data{};
                    data.pSysMem = result.vertices.data();
                    Check(xx::DX11GetDevice()->CreateBuffer(&desc, &data, &newBuffer), "Could not upload voxel chunk");
                }
                gpu.vertices = std::move(newBuffer);
                gpu.vertexCount = static_cast<UINT>(result.vertices.size());
                gpu.owner = &chunk;
                gpu.revision = result.revision;
                chunk.dirty = false;
                ++stats.meshedChunkCount;
            } catch (std::exception const&) {
                // Preserve the previous GPU mesh and dirty revision on failure.
                ++stats.failedChunkCount;
            }
            stats.uploadMilliseconds += Milliseconds(start);
        });
        stats.discardedChunkCount = completed.discarded;
        discardedChunkTotal += completed.discarded;
        stats.discardedChunkTotal = discardedChunkTotal;
        stats.failedChunkCount += completed.failed;
        stats.meshMilliseconds = completed.meshMilliseconds;
        for (size_t i = 0; i < chunks.size(); ++i) {
            auto& gpu = gpuChunks[i];
            if (!chunks[i]) { gpu = {}; continue; }
            auto& chunk = *chunks[i];
            ++stats.chunkCount;
            if (chunk.dirty || gpu.owner != &chunk || gpu.revision != chunk.MeshRevision()) ++stats.pendingChunkCount;
            stats.vertexCount += gpu.vertexCount;
        }
        // Round-robin admission prevents continuous edits of early slots from
        // starving later chunks. At most one snapshot/result per worker exists.
        for (size_t scanned = 0; scanned < chunks.size() && tasks.Pending() < tasks.Capacity(); ++scanned) {
            auto const i = nextChunk;
            nextChunk = (nextChunk + 1) % chunks.size();
            auto const& chunk = chunks[i];
            auto const& gpu = gpuChunks[i];
            if (chunk && (chunk->dirty || gpu.owner != chunk.get() || gpu.revision != chunk->MeshRevision()))
                tasks.Submit(map, i);
        }
        stats.pendingTaskCount = tasks.Pending();
        stats.taskCapacity = tasks.Capacity();
        stats.quadCount = stats.vertexCount / 6;
    }
};

VoxelRenderer::VoxelRenderer() : impl(std::make_unique<Impl>()) {}
VoxelRenderer::~VoxelRenderer() = default;
RenderStats const& VoxelRenderer::Stats() const { return impl->stats; }

xx::Frame const& VoxelRenderer::Render(Map& map, Camera const& camera, int width, int height, bool wireframe) {
    if (width <= 0 || height <= 0 || width > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION
        || height > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION) {
        throw std::invalid_argument("Invalid voxel render target dimensions");
    }
    auto projection = ViewProjection(camera, static_cast<float>(width) / height);
    impl->Initialize();
    impl->Resize(width, height);
    impl->Rebuild(map);
    auto context = xx::DX11GetContext();
    auto game = xx::GameBase::instance;
    if (!game) throw std::runtime_error("VoxelRenderer requires an active GameBase");
    game->ShaderEnd();
    StateRestore restore(context);
    SceneConstants scene{ projection, wireframe ? 1.f : 0.f, {} };
    impl->framebuffer.DrawTo(impl->frame.tex, xx::RGBA8{ 24, 31, 43, 255 }, [&] {
        auto target = impl->frame.tex->rtv.Get();
        context->OMSetRenderTargets(1, &target, impl->depthView.Get());
        context->ClearDepthStencilView(impl->depthView.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
        context->OMSetDepthStencilState(impl->depthState.Get(), 0);
        context->OMSetBlendState(nullptr, nullptr, 0xffffffff);
        context->RSSetState(impl->rasterizer.Get());
        impl->pipeline.Bind();
        impl->pipeline.SetConstants(0, &scene, sizeof(scene));
        UINT stride = sizeof(VoxelVertex), offset{};
        auto const& chunks = map.Chunks();
        for (size_t i = 0; i < chunks.size(); ++i) {
            auto const& gpu = impl->gpuChunks[i];
            if (!gpu.vertexCount) continue;
            auto position = chunks[i]->position;
            ChunkConstants constants{ { static_cast<float>(position.x * Chunk::Size), static_cast<float>(position.y * Chunk::Size),
                static_cast<float>(position.z * Chunk::Size), 0.f } };
            impl->pipeline.SetConstants(1, &constants, sizeof(constants), true, false);
            auto vertices = gpu.vertices.Get();
            context->IASetVertexBuffers(0, 1, &vertices, &stride, &offset);
            impl->pipeline.Draw(gpu.vertexCount);
            ++impl->stats.drawnChunkCount;
            ++game->drawCall;
            game->drawVerts += static_cast<int32_t>(gpu.vertexCount);
        }
    });
    return impl->frame;
}

}
