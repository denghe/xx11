#pragma once

// Adapted from Vercidium's meshing demo, Copyright (c) 2024 Vercidium.
// MIT license: third_party/licenses/vercidium-meshing-MIT.txt.

#include "voxel_chunk.h"
#include <memory>
#include <span>
#include <vector>

namespace meshing {

class Map {
public:
    // All dimensions must be positive multiples of 32, at most 4096.
    Map(int sx, int sy, int sz);
    Map(Map const&) = delete;
    Map& operator=(Map const&) = delete;
    Map(Map&& other) noexcept;
    Map& operator=(Map&& other) noexcept;

    // Stable world identity, independent of this object's address. Moves transfer it.
    [[nodiscard]] std::uint64_t Id() const noexcept { return id_; }

    // Initializes an unallocated map from x + z * width column heights.
    // Heights must be in [0, map height]; zero material leaves the map empty.
    // Invalid input or an already allocated map is rejected before any writes.
    void InitializeHeightmap(std::span<int const> heights, std::uint8_t material = 1);
    void SetVoxel(int x, int y, int z, std::uint8_t material);
    [[nodiscard]] std::uint8_t GetVoxel(int x, int y, int z) const noexcept;
    [[nodiscard]] Chunk* GetChunk(int cx, int cy, int cz) noexcept;
    [[nodiscard]] Chunk const* GetChunk(int cx, int cy, int cz) const noexcept;
    [[nodiscard]] Int3 ChunkCounts() const noexcept { return chunkCounts_; }
    [[nodiscard]] Int3 VoxelCounts() const noexcept { return voxelCounts_; }
    [[nodiscard]] std::vector<std::unique_ptr<Chunk>> const& Chunks() const noexcept { return chunks_; }
    [[nodiscard]] std::vector<std::size_t> const& ResidentChunkIndices() const noexcept { return residentChunkIndices_; }

    void SetMeshExterior(bool value) noexcept;
    void SetMeshBetweenChunks(bool value) noexcept;
    [[nodiscard]] bool MeshExterior() const noexcept { return meshExterior_; }
    [[nodiscard]] bool MeshBetweenChunks() const noexcept { return meshBetweenChunks_; }

private:
    [[nodiscard]] bool InBounds(int x, int y, int z) const noexcept;
    [[nodiscard]] std::size_t ChunkIndex(int cx, int cy, int cz) const noexcept;
    void MarkNeighborDirty(int cx, int cy, int cz) noexcept;
    void MarkAllDirty() noexcept;

    Int3 voxelCounts_, chunkCounts_;
    std::vector<std::unique_ptr<Chunk>> chunks_;
    std::vector<std::size_t> residentChunkIndices_;
    bool meshExterior_ = true;
    bool meshBetweenChunks_ = false;
    std::uint64_t id_{};
};

} // namespace meshing
