#pragma once
#include "voxel_camera.h"
#include <xx_frame.h>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace meshing {

struct RenderStats {
    size_t chunkCount{};
    size_t drawnChunkCount{};
    size_t drawCallCount{}; // Multiple visible chunks can share a draw.
    size_t culledChunkCount{};
    size_t meshedChunkCount{};
    size_t pendingChunkCount{};
    size_t pendingTaskCount{};
    size_t taskCapacity{};
    size_t discardedChunkCount{};
    size_t failedChunkCount{};
    uint64_t vertexCount{};
    uint64_t drawnVertexCount{};
    uint64_t quadCount{};
    // Total discarded results over this renderer's lifetime, including world switches.
    uint64_t discardedChunkTotal{};
    double meshMilliseconds{};
    double uploadMilliseconds{};
};

// The renderer and its GPU resources belong to the rendering thread. Each
// chunk retains its vertex range until a successful rebuild replaces it.
class VoxelRenderer {
public:
    VoxelRenderer();
    ~VoxelRenderer();
    VoxelRenderer(VoxelRenderer const&) = delete;
    VoxelRenderer& operator=(VoxelRenderer const&) = delete;

    // The culling switch supports fixed-camera validation and measurement.
    xx::Frame const& Render(Map& map, Camera const& camera, int width, int height,
        bool wireframe, bool frustumCulling = true);
    RenderStats const& Stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}
