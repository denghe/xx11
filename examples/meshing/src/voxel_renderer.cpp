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
#include <optional>
#include <stdexcept>

namespace meshing {
using namespace xx::literals;

namespace {

using Clock = std::chrono::steady_clock;

double Milliseconds(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

struct alignas(16) SceneConstants {
    DirectX::XMFLOAT4X4 viewProjection;
    float wireframe{};
    float padding[3]{};
};
struct alignas(16) ChunkConstants { float worldPosition[4]{}; };
static_assert(sizeof(SceneConstants) == 80 && offsetof(SceneConstants, wireframe) == 64);
static_assert(sizeof(ChunkConstants) == 16);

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


}

struct VoxelRenderer::Impl {
    struct GpuChunkMesh {
        Chunk const* owner{};
        uint64_t revision{};
        xx::DX12Buffer vertices;
        UINT vertexCount{};
    };
    xx::DX12Pipeline pipeline;
    xx::FrameBuffer framebuffer;
    xx::Frame frame;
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
        auto device = xx::DX12GetDevice();
        if (!device) throw std::runtime_error("VoxelRenderer requires an initialized D3D12 device");
        static_assert(sizeof(VoxelVertex) == 36);
        pipeline.Init(vertexShader, pixelShader, {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(VoxelVertex, position), false, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(VoxelVertex, normal), false, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(VoxelVertex, bary), false, 0 },
            { "MATERIAL", 0, DXGI_FORMAT_R32_SINT, 0, offsetof(VoxelVertex, material), false, 0 }
        }, sizeof(VoxelVertex));
        framebuffer.Init();
        initialized = true;
    }

    void Resize(int width_, int height_) {
        if (width == width_ && height == height_) return;
        auto texture = xx::MakeShared<xx::GLTexture>();
        texture->Make({ static_cast<float>(width_), static_cast<float>(height_) }, false);
        texture->SetParm(xx::GL_LINEAR, xx::GL_CLAMP_TO_EDGE);
        frame = std::move(texture);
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
        auto accept = [&](MeshResult const& result) {
            if (result.error) return; // Still dirty; a later frame can retry.
            auto& chunk = *chunks[result.chunkIndex];
            auto& gpu = gpuChunks[result.chunkIndex];
            auto const start = Clock::now();
            try {
                if (result.vertices.size() > std::numeric_limits<UINT>::max() / sizeof(VoxelVertex))
                    throw std::length_error("Voxel chunk vertex buffer exceeds D3D12 limits");
                xx::DX12Buffer newBuffer;
                if (!result.vertices.empty()) {
                    auto const bytes = static_cast<UINT>(result.vertices.size() * sizeof(VoxelVertex));
                    newBuffer.Init(bytes);
                    if (!newBuffer) throw std::runtime_error("Could not allocate voxel chunk");
                    newBuffer.Upload(result.vertices.data(), bytes);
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
        auto available = tasks.Capacity() - tasks.Pending();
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
    if (width <= 0 || height <= 0 || width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION
        || height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION) {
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
    SceneConstants scene{};
    DirectX::XMStoreFloat4x4(&scene.viewProjection, matrices.viewProjection);
    scene.wireframe = wireframe ? 1.f : 0.f;
    impl->framebuffer.DrawTo(impl->frame.tex, 0x181F2B_rgb, [&] {
        if (!xx::DX12DepthTestBegin()) throw std::runtime_error("Could not bind voxel depth target");
        auto restore = xx::MakeScopeGuard([game] {
            xx::DX12SetDepth(false, false);
            xx::DX12DepthTestEnd();
            xx::DX12SetRasterizer();
            xx::DX12SetBlend(game->blend);
        });
        xx::DX12SetDepth(true, true);
        xx::DX12SetBlend({xx::GL_ONE, xx::GL_ZERO, xx::GL_FUNC_ADD});
        xx::DX12SetRasterizer(D3D12_CULL_MODE_BACK, true);
        impl->pipeline.Bind();
        impl->pipeline.SetConstants(0, &scene, sizeof(scene));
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
            ChunkConstants constants{ { static_cast<float>(position.x * Chunk::Size), static_cast<float>(position.y * Chunk::Size),
                static_cast<float>(position.z * Chunk::Size), 0.f } };
            impl->pipeline.SetConstants(1, &constants, sizeof(constants), true, false);
            impl->pipeline.SetVertexBuffer(gpu.vertices, sizeof(VoxelVertex));
            impl->pipeline.Draw(gpu.vertexCount);
            ++impl->stats.drawnChunkCount;
            impl->stats.drawnVertexCount += gpu.vertexCount;
            ++game->drawCall;
            game->drawVerts += static_cast<int32_t>(gpu.vertexCount);
        }
    });
    return impl->frame;
}

}
