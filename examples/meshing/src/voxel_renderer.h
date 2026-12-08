#pragma once
#include "voxel_mesher.h"
#include <xx_frame.h>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace meshing {

struct Camera {
    Float3 position{ 96.f, 60.f, 96.f };
    Float3 target{ 32.f, 8.f, 32.f };
    Float3 up{ 0.f, 1.f, 0.f };
    float verticalFovDegrees{ 60.f };
    float nearPlane{ 0.1f };
    float farPlane{ 2000.f };
};

struct RenderStats {
    size_t chunkCount{};
    size_t drawnChunkCount{};
    size_t meshedChunkCount{};
    uint64_t vertexCount{};
    uint64_t quadCount{};
    double meshMilliseconds{};
    double uploadMilliseconds{};
};

// The renderer and its GPU resources belong to the rendering thread. Each
// chunk retains its vertex buffer until a successful rebuild replaces it.
class VoxelRenderer {
public:
    VoxelRenderer();
    ~VoxelRenderer();
    VoxelRenderer(VoxelRenderer const&) = delete;
    VoxelRenderer& operator=(VoxelRenderer const&) = delete;

    xx::Frame const& Render(Map& map, Camera const& camera, int width, int height, bool wireframe);
    RenderStats const& Stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}
