#pragma once

// Adapted from Vercidium's meshing demo, Copyright (c) 2024 Vercidium.
// MIT license: third_party/licenses/vercidium-meshing-MIT.txt.

#include "voxel_map.h"
#include <type_traits>

namespace meshing {

struct Float2 { float x{}, y{}; };
struct Float3 { float x{}, y{}, z{}; };

struct VoxelVertex {
    Float3 position;
    Float3 normal;
    Float2 bary;
    std::int32_t material;
};

static_assert(std::is_standard_layout_v<VoxelVertex>);
static_assert(sizeof(VoxelVertex) == 36);
static_assert(offsetof(VoxelVertex, position) == 0);
static_assert(offsetof(VoxelVertex, normal) == 12);
static_assert(offsetof(VoxelVertex, bary) == 24);
static_assert(offsetof(VoxelVertex, material) == 32);

// Captured on the editing/render thread. Workers read only this owned data:
// the center chunk and six 1 KiB neighbor border slabs. Exterior and between-
// chunk policies are resolved into those slabs while capturing the snapshot.
struct MeshSnapshot {
    Chunk chunk;
    std::array<std::array<std::uint8_t, Chunk::ColumnCount>, 6> neighbors{};

    [[nodiscard]] static MeshSnapshot Capture(Map const& map, Chunk const& chunk);
};

class Mesher {
public:
    // Emits local-space triangles with outward geometric normals. The caller
    // owns the output and retains its capacity; successful GPU upload clears dirty.
    static void Generate(Map const& map, Chunk const& chunk, std::vector<VoxelVertex>& out);
    static void Generate(MeshSnapshot const& snapshot, std::vector<VoxelVertex>& out);
};

} // namespace meshing
