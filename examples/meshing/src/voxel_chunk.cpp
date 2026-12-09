#include "voxel_chunk.h"
#include <algorithm>

namespace meshing {

Chunk::Chunk(Int3 position) : position(position) {
    minAltitude.fill(Size);
}

void Chunk::InitializeHeightmap(std::span<int const> heights, std::size_t rowStride,
    int baseY, std::uint8_t material) noexcept {
    for (int z = 0; z < Size; ++z) for (int x = 0; x < Size; ++x) {
        auto const height = std::clamp(heights[x + z * rowStride] - baseY, 0, Size);
        if (!height) continue;
        std::fill_n(voxels_.data() + Index(x, 0, z), height, material);
        auto const column = x + z * Size;
        minAltitude[column] = 0;
        maxAltitude[column] = static_cast<std::uint8_t>(height - 1);
    }
}

std::uint8_t Chunk::GetVoxel(int x, int y, int z) const noexcept {
    if (static_cast<unsigned>(x) >= Size || static_cast<unsigned>(y) >= Size
        || static_cast<unsigned>(z) >= Size) return 0;
    return voxels_[Index(x, y, z)];
}

bool Chunk::SetVoxel(int x, int y, int z, std::uint8_t material) noexcept {
    if (static_cast<unsigned>(x) >= Size || static_cast<unsigned>(y) >= Size
        || static_cast<unsigned>(z) >= Size) return false;
    auto& voxel = voxels_[Index(x, y, z)];
    if (voxel == material) return false;
    voxel = material;
    auto const column = static_cast<std::size_t>(x + z * Size);
    auto& minimum = minAltitude[column];
    auto& maximum = maxAltitude[column];
    if (material != 0) {
        if (y < minimum) minimum = static_cast<std::uint8_t>(y);
        if (y > maximum) maximum = static_cast<std::uint8_t>(y);
    } else {
        if (y == minimum) {
            int next = y + 1;
            while (next < Size && GetVoxel(x, next, z) == 0) ++next;
            minimum = static_cast<std::uint8_t>(next);
        }
        if (y == maximum) {
            int next = y - 1;
            while (next >= 0 && GetVoxel(x, next, z) == 0) --next;
            maximum = static_cast<std::uint8_t>(next < 0 ? 0 : next);
        }
    }
    InvalidateMesh();
    return true;
}

} // namespace meshing
