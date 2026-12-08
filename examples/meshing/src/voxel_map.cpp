#include "voxel_map.h"
#include <atomic>
#include <stdexcept>
#include <utility>

namespace meshing {
namespace {
std::atomic<std::uint64_t> nextMapId{1};
}

Map::Map(int sx, int sy, int sz) : voxelCounts_{sx, sy, sz}, id_(nextMapId.fetch_add(1, std::memory_order_relaxed)) {
    auto valid = [](int size) { return size > 0 && size <= 1024 && size % Chunk::Size == 0; };
    if (!valid(sx) || !valid(sy) || !valid(sz)) {
        throw std::invalid_argument("Voxel map dimensions must be multiples of 32 in [32, 1024]");
    }
    chunkCounts_ = {sx / Chunk::Size, sy / Chunk::Size, sz / Chunk::Size};
    chunks_.resize(static_cast<std::size_t>(chunkCounts_.x * chunkCounts_.y * chunkCounts_.z));
}

Map::Map(Map&& other) noexcept
    : voxelCounts_(std::exchange(other.voxelCounts_, {})),
      chunkCounts_(std::exchange(other.chunkCounts_, {})), chunks_(std::move(other.chunks_)),
      meshExterior_(other.meshExterior_), meshBetweenChunks_(other.meshBetweenChunks_),
      id_(std::exchange(other.id_, 0)) {}

Map& Map::operator=(Map&& other) noexcept {
    if (this == &other) return *this;
    voxelCounts_ = std::exchange(other.voxelCounts_, {});
    chunkCounts_ = std::exchange(other.chunkCounts_, {});
    chunks_ = std::move(other.chunks_);
    meshExterior_ = other.meshExterior_;
    meshBetweenChunks_ = other.meshBetweenChunks_;
    id_ = std::exchange(other.id_, 0);
    return *this;
}

bool Map::InBounds(int x, int y, int z) const noexcept {
    return static_cast<unsigned>(x) < static_cast<unsigned>(voxelCounts_.x)
        && static_cast<unsigned>(y) < static_cast<unsigned>(voxelCounts_.y)
        && static_cast<unsigned>(z) < static_cast<unsigned>(voxelCounts_.z);
}

std::size_t Map::ChunkIndex(int cx, int cy, int cz) const noexcept {
    return static_cast<std::size_t>(cy + cx * chunkCounts_.y + cz * chunkCounts_.x * chunkCounts_.y);
}

Chunk const* Map::GetChunk(int cx, int cy, int cz) const noexcept {
    if (static_cast<unsigned>(cx) >= static_cast<unsigned>(chunkCounts_.x)
        || static_cast<unsigned>(cy) >= static_cast<unsigned>(chunkCounts_.y)
        || static_cast<unsigned>(cz) >= static_cast<unsigned>(chunkCounts_.z)) return nullptr;
    return chunks_[ChunkIndex(cx, cy, cz)].get();
}

Chunk* Map::GetChunk(int cx, int cy, int cz) noexcept {
    return const_cast<Chunk*>(static_cast<Map const&>(*this).GetChunk(cx, cy, cz));
}

std::uint8_t Map::GetVoxel(int x, int y, int z) const noexcept {
    if (!InBounds(x, y, z)) return 0;
    auto chunk = GetChunk(x / Chunk::Size, y / Chunk::Size, z / Chunk::Size);
    return chunk ? chunk->GetVoxel(x % Chunk::Size, y % Chunk::Size, z % Chunk::Size) : 0;
}

void Map::MarkNeighborDirty(int cx, int cy, int cz) noexcept {
    if (auto chunk = GetChunk(cx, cy, cz)) chunk->InvalidateMesh();
}

void Map::SetVoxel(int x, int y, int z, std::uint8_t material) {
    if (!InBounds(x, y, z)) return;
    auto const cx = x / Chunk::Size, cy = y / Chunk::Size, cz = z / Chunk::Size;
    auto& chunk = chunks_[ChunkIndex(cx, cy, cz)];
    if (!chunk) {
        if (material == 0) return;
        chunk = std::make_unique<Chunk>(Int3{cx, cy, cz});
        // Neighbors may already have meshes when this chunk becomes resident.
        MarkNeighborDirty(cx - 1, cy, cz);
        MarkNeighborDirty(cx + 1, cy, cz);
        MarkNeighborDirty(cx, cy - 1, cz);
        MarkNeighborDirty(cx, cy + 1, cz);
        MarkNeighborDirty(cx, cy, cz - 1);
        MarkNeighborDirty(cx, cy, cz + 1);
    }
    auto const lx = x % Chunk::Size, ly = y % Chunk::Size, lz = z % Chunk::Size;
    if (!chunk->SetVoxel(lx, ly, lz, material)) return;
    if (lx == 0) MarkNeighborDirty(cx - 1, cy, cz);
    if (lx == Chunk::Size - 1) MarkNeighborDirty(cx + 1, cy, cz);
    if (ly == 0) MarkNeighborDirty(cx, cy - 1, cz);
    if (ly == Chunk::Size - 1) MarkNeighborDirty(cx, cy + 1, cz);
    if (lz == 0) MarkNeighborDirty(cx, cy, cz - 1);
    if (lz == Chunk::Size - 1) MarkNeighborDirty(cx, cy, cz + 1);
}

void Map::MarkAllDirty() noexcept {
    for (auto const& chunk : chunks_) if (chunk) chunk->InvalidateMesh();
}

void Map::SetMeshExterior(bool value) noexcept {
    if (meshExterior_ == value) return;
    meshExterior_ = value;
    MarkAllDirty();
}

void Map::SetMeshBetweenChunks(bool value) noexcept {
    if (meshBetweenChunks_ == value) return;
    meshBetweenChunks_ = value;
    MarkAllDirty();
}

} // namespace meshing
