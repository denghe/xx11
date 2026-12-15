#include "pch.h"
#include "voxel_renderer.h"
#include "voxel_mesh_tasks.h"

// Checker shading and barycentric wireframe adapted from Vercidium's meshing
// demo, Copyright (c) 2024 Vercidium. MIT license in
// third_party/licenses/vercidium-meshing-MIT.txt.
// Checker and wireframe shaders adapted from Vercidium's meshing demo.
// Copyright (c) 2024 Vercidium; see third_party/licenses/vercidium-meshing-MIT.txt.
#include <chrono>
#include <climits>
#include <memory>
#include <optional>
#include <stdexcept>

namespace meshing {
using namespace xx::literals;

namespace {

using Clock = std::chrono::steady_clock;
constexpr auto terrainClear = 0x181F2B_rgb;

double Milliseconds(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

struct alignas(16) SceneConstants {
    DirectX::XMFLOAT4X4 viewProjection;
    float wireframe{};
    float padding[3]{};
};
static_assert(sizeof(SceneConstants) == 80 && offsetof(SceneConstants, wireframe) == 64);

constexpr std::string_view vertexShader = R"(
cbuffer Scene : register(b0) {
    row_major float4x4 viewProjection;
    float showWireframe;
    float3 padding;
};
struct Input { uint4 packed : POSITION; };
struct Output {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float2 bary : TEXCOORD1;
    nointerpolation float brightness : COLOR0;
};
Output main(Input i) {
    Output o;
    float3 p = i.packed.xyz;
    uint bits = i.packed.w;
    o.bary = float2(bits & 1, (bits >> 1) & 1);
    bool top = (bits & 4) != 0, bottom = (bits & 8) != 0, sideX = (bits & 16) != 0;
    o.position = mul(float4(p, 1.0), viewProjection);
    if (top) { o.brightness = 1.0; o.uv = p.xz; }
    else if (bottom) { o.brightness = 0.25; o.uv = p.xz; }
    else if (sideX) { o.brightness = 0.75; o.uv = p.zy; }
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

#if XX_DX_VERSION == 11
using Microsoft::WRL::ComPtr;
using VertexBuffer = ComPtr<ID3D11Buffer>;
constexpr int MaxTextureDimension = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION;

void Check(HRESULT result, char const* operation) {
    if (FAILED(result)) throw std::runtime_error(operation);
}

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
        xx::DXGetRenderTargetSize(targetWidth, targetHeight);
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
        xx::DXSetScissorEnabled(rasterDesc.ScissorEnable != FALSE);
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
#else
using VertexBuffer = xx::DX12Buffer;
constexpr int MaxTextureDimension = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION;
#endif

bool SamePage(VertexBuffer const& a, VertexBuffer const& b) {
#if XX_DX_VERSION == 11
    return a.Get() == b.Get();
#else
    return a.resource == b.resource;
#endif
}

// EmitQuad produces integer corners, axis normals and binary barycentrics.
// World coordinates (including the outer edge at 4096) fit in 16 bits.
struct PackedVertex {
    uint16_t x, y, z, bits;

    PackedVertex(VoxelVertex const& v, Int3 origin)
        : x(uint16_t(origin.x + v.position.x)), y(uint16_t(origin.y + v.position.y)),
          z(uint16_t(origin.z + v.position.z)),
          bits((v.bary.x ? 1 : 0) | (v.bary.y ? 2 : 0) | (v.normal.y > 0 ? 4 : 0)
              | (v.normal.y < 0 ? 8 : 0) | (v.normal.x ? 16 : 0)) {}
};
static_assert(sizeof(PackedVertex) == 8);
}

struct VoxelRenderer::Impl {
    struct GpuChunkMesh {
        Chunk const* owner{};
        uint64_t revision{};
        VertexBuffer vertices;
        UINT vertexCount{};
        UINT firstVertex{};
    };
    xx::DXPipeline pipeline;
    xx::FrameBuffer framebuffer;
    xx::Frame frame;
#if XX_DX_VERSION == 11
    ComPtr<ID3D11Texture2D> depthTexture;
    ComPtr<ID3D11DepthStencilView> depthView;
    ComPtr<ID3D11DepthStencilState> depthState;
    ComPtr<ID3D11RasterizerState> rasterizer;
#endif
    struct UploadRange {
        size_t index;
        uint64_t revision;
        UINT first, count;
    };
    std::vector<PackedVertex> staging;
    std::vector<UploadRange> ranges;
    bool initialized{};
    std::vector<GpuChunkMesh> gpuChunks;
    RenderStats stats;
    int width{}, height{};
    uint64_t mapId{};
    uint64_t discardedChunkTotal{};
    size_t nextChunk{};
    MeshTaskQueue tasks{0, {}, 16};

    ~Impl() { tasks.Shutdown(); } // Join CPU work before releasing any renderer resources.

    void Initialize() {
        if (initialized) return;
        auto device = xx::DXGetDevice();
        if (!device) throw std::runtime_error("VoxelRenderer requires an initialized Direct3D device");
        pipeline.Init(vertexShader, pixelShader, {
            { "POSITION", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0, 0, false, 0 }
        }, sizeof(PackedVertex));
        ranges.reserve(tasks.Capacity());
#if XX_DX_VERSION == 11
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
#endif
        framebuffer.Init();
        initialized = true;
    }

    void Resize(int width_, int height_) {
        if (width == width_ && height == height_) return;
        auto texture = xx::MakeShared<xx::GLTexture>();
#if XX_DX_VERSION == 11
        texture->Make({ static_cast<float>(width_), static_cast<float>(height_) }, false);
#else
        texture->size = { static_cast<float>(width_), static_cast<float>(height_) };
        texture->texture.Init(width_, height_, DXGI_FORMAT_R8G8B8A8_UNORM, true, 1, terrainClear);
#endif
        texture->SetParm(xx::GL_LINEAR, xx::GL_CLAMP_TO_EDGE);
#if XX_DX_VERSION == 11
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width_; desc.Height = height_;
        desc.MipLevels = 1; desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        ComPtr<ID3D11Texture2D> newDepth;
        ComPtr<ID3D11DepthStencilView> newDepthView;
        auto device = xx::DXGetDevice();
        Check(device->CreateTexture2D(&desc, nullptr, &newDepth), "Could not create voxel depth texture");
        Check(device->CreateDepthStencilView(newDepth.Get(), nullptr, &newDepthView), "Could not create voxel depth view");
        depthTexture = std::move(newDepth);
        depthView = std::move(newDepthView);
#endif
        frame = std::move(texture);
        width = width_; height = height_;
    }

    // Pages are immutable. Each live chunk owns a range through the buffer's
    // shared handle. A replacement is published only after the whole copy succeeds.
    void FlushPage(Map& map) {
        if (ranges.empty()) return;
        VertexBuffer page;
        try {
            auto bytes = static_cast<UINT>(staging.size() * sizeof(PackedVertex));
#if XX_DX_VERSION == 11
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = bytes;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA data{};
            data.pSysMem = staging.data();
            Check(xx::DXGetDevice()->CreateBuffer(&desc, &data, &page), "Could not upload voxel page");
#else
            page.Init(bytes);
            page.Upload(staging.data(), bytes);
#endif
            for (auto const& r : ranges) {
                auto& chunk = *map.Chunks()[r.index];
                gpuChunks[r.index] = { &chunk, r.revision, page, r.count, r.first };
                chunk.dirty = false;
                ++stats.meshedChunkCount;
            }
        } catch (std::string const&) {
            stats.failedChunkCount += ranges.size();
        } catch (std::exception const&) {
            stats.failedChunkCount += ranges.size();
        }
        ranges.clear();
        staging.clear();
    }

    void Stage(Map& map, MeshResult const& result) {
        if (result.vertices.empty()) {
            auto& chunk = *map.Chunks()[result.chunkIndex];
            gpuChunks[result.chunkIndex] = { &chunk, result.revision };
            chunk.dirty = false;
            ++stats.meshedChunkCount;
            return;
        }
        // Bound space pinned by a single surviving chunk after sparse edits.
        // An oversized mesh gets its own page. Poll recycles its input on return.
        constexpr size_t pageVertices = 512 * 1024 / sizeof(PackedVertex);
        if (result.vertices.size() > UINT_MAX / sizeof(PackedVertex))
            throw std::length_error("Voxel chunk exceeds Direct3D limits");
        if (staging.size() + result.vertices.size() > pageVertices) FlushPage(map);
        auto first = static_cast<UINT>(staging.size());
        auto count = static_cast<UINT>(result.vertices.size());
        staging.reserve(std::max(pageVertices, result.vertices.size()));
        auto p = result.position;
        Int3 origin{p.x * Chunk::Size, p.y * Chunk::Size, p.z * Chunk::Size};
        for (auto const& v : result.vertices) staging.emplace_back(v, origin);
        ranges.push_back({result.chunkIndex, result.revision, first, count});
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
        auto accept = [&](MeshResult const& result) {
            if (result.error) return; // Still dirty; a later frame can retry.
            auto const start = Clock::now();
            try {
                Stage(map, result);
            } catch (std::exception const&) {
                // Preserve the previous GPU mesh and dirty revision on failure.
                ++stats.failedChunkCount;
            }
            stats.uploadMilliseconds += Milliseconds(start);
        };
        // Claim a batch each frame instead of leaving workers idle until the
        // next Present. Bound render-thread uploads so loading remains usable.
        auto const uploadStart = Clock::now();
        for (size_t claimed = 0; claimed < tasks.Capacity(); ++claimed) {
            auto const completed = tasks.Poll(map, accept, 1);
            stats.discardedChunkCount += completed.discarded;
            stats.failedChunkCount += completed.failed;
            stats.meshMilliseconds += completed.meshMilliseconds;
            if (!completed.completed || Milliseconds(uploadStart) >= 4.0) break;
        }
        if (!ranges.empty()) {
            auto start = Clock::now();
            FlushPage(map);
            stats.uploadMilliseconds += Milliseconds(start);
        }
        discardedChunkTotal += stats.discardedChunkCount;
        stats.discardedChunkTotal = discardedChunkTotal;
        auto const& resident = map.ResidentChunkIndices();
        stats.chunkCount = resident.size();
        for (auto i : resident) {
            auto& gpu = gpuChunks[i];
            auto& chunk = *chunks[i];
            if (chunk.dirty || gpu.owner != &chunk || gpu.revision != chunk.MeshRevision()) ++stats.pendingChunkCount;
            stats.vertexCount += gpu.vertexCount;
        }
        // Round-robin admission prevents continuous edits of early slots from
        // starving later chunks. Only resident chunks need inspection, and a
        // small snapshot budget prevents a large batch from blocking input.
        auto const submitStart = Clock::now();
        auto available = stats.pendingChunkCount ? tasks.Capacity() - tasks.Pending() : 0;
        for (size_t scanned = 0; scanned < resident.size() && available; ++scanned) {
            nextChunk %= resident.size();
            auto const i = resident[nextChunk++];
            auto const& chunk = chunks[i];
            auto const& gpu = gpuChunks[i];
            if ((chunk->dirty || gpu.owner != chunk.get() || gpu.revision != chunk->MeshRevision())
                && tasks.Submit(map, i)) --available;
            if (Milliseconds(submitStart) >= 2.0) break;
        }
        stats.pendingTaskCount = tasks.Pending();
        stats.taskCapacity = tasks.Capacity();
        stats.quadCount = stats.vertexCount / 6;
    }
};

VoxelRenderer::VoxelRenderer() : impl(std::make_unique<Impl>()) {}
VoxelRenderer::~VoxelRenderer() = default;
RenderStats const& VoxelRenderer::Stats() const { return impl->stats; }

xx::Frame const& VoxelRenderer::Render(Map& map, Camera const& camera, int width, int height,
    bool wireframe, bool frustumCulling) {
    if (width <= 0 || height <= 0 || width > MaxTextureDimension || height > MaxTextureDimension) {
        throw std::invalid_argument("Invalid voxel render target dimensions");
    }
    auto const matrices = CalculateCameraMatrices(camera, static_cast<float>(width) / height);
    auto const frustum = frustumCulling ? std::optional<ChunkFrustum>{matrices} : std::nullopt;
    impl->Initialize();
    impl->Resize(width, height);
    impl->Rebuild(map);
    auto game = xx::GameBase::instance;
    if (!game) throw std::runtime_error("VoxelRenderer requires an active GameBase");
    game->ShaderEnd();
#if XX_DX_VERSION == 11
    auto context = xx::DX11GetContext();
    StateRestore restore(context);
#endif
    SceneConstants scene{};
    DirectX::XMStoreFloat4x4(&scene.viewProjection, matrices.viewProjection);
    scene.wireframe = wireframe ? 1.f : 0.f;
    impl->framebuffer.DrawTo(impl->frame.tex, terrainClear, [&] {
#if XX_DX_VERSION == 11
        auto target = impl->frame.tex->rtv.Get();
        context->OMSetRenderTargets(1, &target, impl->depthView.Get());
        context->ClearDepthStencilView(impl->depthView.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
        context->OMSetDepthStencilState(impl->depthState.Get(), 0);
        context->OMSetBlendState(nullptr, nullptr, 0xffffffff);
        context->RSSetState(impl->rasterizer.Get());
#else
        if (!xx::DXDepthTestBegin()) throw std::runtime_error("Could not bind voxel depth target");
        auto restore = xx::MakeScopeGuard([game] {
            xx::DX12SetDepth(false, false);
            xx::DXDepthTestEnd();
            xx::DX12SetRasterizer();
            xx::DXSetBlend(game->blend);
        });
        xx::DX12SetDepth(true, true);
        xx::DXSetBlend({xx::GL_ONE, xx::GL_ZERO, xx::GL_FUNC_ADD});
        xx::DX12SetRasterizer(D3D12_CULL_MODE_BACK, true);
#endif
        impl->pipeline.Bind();
        impl->pipeline.SetConstants(0, &scene, sizeof(scene));
        VertexBuffer const* page{};
        UINT first{}, count{};
        auto flush = [&] {
            if (!count) return;
#if XX_DX_VERSION == 11
            auto vertices = page->Get();
            UINT stride = sizeof(PackedVertex), offset{};
            context->IASetVertexBuffers(0, 1, &vertices, &stride, &offset);
#else
            impl->pipeline.SetVertexBuffer(*page, sizeof(PackedVertex));
#endif
            impl->pipeline.Draw(count, 1, first);
            ++impl->stats.drawCallCount;
            count = 0;
        };
        auto const& chunks = map.Chunks();
        for (auto i : map.ResidentChunkIndices()) {
            auto const& gpu = impl->gpuChunks[i];
            if (!gpu.vertexCount) continue;
            auto position = chunks[i]->position;
            // Use the complete fixed chunk bounds: edits may still display the
            // previous GPU mesh until a current worker result is uploaded.
            if (frustum && !frustum->Intersects(position)) {
                ++impl->stats.culledChunkCount;
                continue;
            }
            // Keep resident order. Never bridge a culled or superseded range.
            if (!page || !SamePage(*page, gpu.vertices) || first + count != gpu.firstVertex) {
                flush();
                page = std::addressof(gpu.vertices); // ComPtr overloads operator&.
                first = gpu.firstVertex;
            }
            count += gpu.vertexCount;
            ++impl->stats.drawnChunkCount;
            impl->stats.drawnVertexCount += gpu.vertexCount;
            game->drawVerts += static_cast<int32_t>(gpu.vertexCount);
        }
        flush();
        game->drawCall += static_cast<int32_t>(impl->stats.drawCallCount);
    });
    return impl->frame;
}

}
