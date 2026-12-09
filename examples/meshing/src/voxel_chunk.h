#pragma once

// Adapted from Vercidium's meshing demo, Copyright (c) 2024 Vercidium.
// MIT license: third_party/licenses/vercidium-meshing-MIT.txt.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace meshing {

struct Int3 {
    int x{}, y{}, z{};
    bool operator==(Int3 const&) const = default;
};

class Chunk {
public:
    static constexpr int Size = 32;
    static constexpr int ColumnCount = Size * Size;
    static constexpr int VoxelCount = Size * Size * Size;

    explicit Chunk(Int3 position = {});

    // Coordinates are local to this chunk. Out-of-range reads return air.
    [[nodiscard]] std::uint8_t GetVoxel(int x, int y, int z) const noexcept;
    // Returns true only when a valid voxel changes; updates its column bounds.
    // World edits must use Map::SetVoxel so adjacent meshes are invalidated too.
    bool SetVoxel(int x, int y, int z, std::uint8_t material) noexcept;
    // Revision includes both local edits and changes to adjacent visibility.
    [[nodiscard]] std::uint64_t MeshRevision() const noexcept { return meshRevision_; }
    void InvalidateMesh() noexcept { ++meshRevision_; dirty = true; }

    Int3 position;
    bool dirty = true;
    // XZ column index: x + z * Size. An empty column has min=Size, max=0.
    std::array<std::uint8_t, ColumnCount> minAltitude{};
    std::array<std::uint8_t, ColumnCount> maxAltitude{};

private:
    friend class Map;
    // Only used before a newly allocated chunk is published by Map.
    void InitializeHeightmap(std::span<int const> heights, std::size_t rowStride,
        int baseY, std::uint8_t material) noexcept;

    static constexpr std::size_t Index(int x, int y, int z) noexcept {
        return static_cast<std::size_t>(y + x * Size + z * Size * Size);
    }

    std::array<std::uint8_t, VoxelCount> voxels_{};
    std::uint64_t meshRevision_ = 1;
};

} // namespace meshing
