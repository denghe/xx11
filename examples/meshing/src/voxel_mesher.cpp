#include "voxel_mesher.h"
#include <algorithm>
#include <array>

namespace meshing {
namespace {

void EmitQuad(std::vector<VoxelVertex>& out, int axis, int sign, int layer,
              int u, int v, int width, int height, std::int32_t material) {
    int const uAxis = (axis + 1) % 3, vAxis = (axis + 2) % 3;
    std::array<float, 3> p{};
    p[axis] = static_cast<float>(layer + (sign > 0 ? 1 : 0));
    p[uAxis] = static_cast<float>(u);
    p[vAxis] = static_cast<float>(v);
    auto pu = p, pv = p, puv = p;
    pu[uAxis] += static_cast<float>(width);
    pv[vAxis] += static_cast<float>(height);
    puv[uAxis] += static_cast<float>(width);
    puv[vAxis] += static_cast<float>(height);
    std::array<std::array<float, 3>, 6> positions{p, pu, pv, pu, puv, pv};
    if (sign < 0) {
        std::swap(positions[1], positions[2]);
        std::swap(positions[4], positions[5]);
    }
    std::array<float, 3> n{};
    n[axis] = static_cast<float>(sign);
    constexpr std::array<Float2, 3> bary{{{0, 0}, {0, 1}, {1, 0}}};
    for (std::size_t i = 0; i < positions.size(); ++i) {
        auto const& position = positions[i];
        out.push_back({{position[0], position[1], position[2]},
                       {n[0], n[1], n[2]}, bary[i % 3], material});
    }
}

bool FaceVisible(Map const& map, Chunk const& chunk, std::array<int, 3> coordinate,
                 int axis, int sign) {
    coordinate[axis] += sign;
    if (coordinate[axis] >= 0 && coordinate[axis] < Chunk::Size) {
        return chunk.GetVoxel(coordinate[0], coordinate[1], coordinate[2]) == 0;
    }
    // This deliberately overrides the exterior policy, matching the source option.
    if (map.MeshBetweenChunks()) return true;
    int const x = chunk.position.x * Chunk::Size + coordinate[0];
    int const y = chunk.position.y * Chunk::Size + coordinate[1];
    int const z = chunk.position.z * Chunk::Size + coordinate[2];
    auto const size = map.VoxelCounts();
    if (x < 0 || x >= size.x || y < 0 || y >= size.y || z < 0 || z >= size.z) {
        return map.MeshExterior();
    }
    return map.GetVoxel(x, y, z) == 0;
}

template<typename Visibility>
void GenerateMesh(Chunk const& chunk, std::vector<VoxelVertex>& out, Visibility&& visible) {
    out.clear();
    std::array<std::uint8_t, Chunk::ColumnCount> mask{};
    for (int axis = 0; axis < 3; ++axis) {
        int const uAxis = (axis + 1) % 3, vAxis = (axis + 2) % 3;
        for (int sign : {-1, 1}) {
            for (int layer = 0; layer < Chunk::Size; ++layer) {
                for (int v = 0; v < Chunk::Size; ++v) {
                    for (int u = 0; u < Chunk::Size; ++u) {
                        std::array<int, 3> coordinate{};
                        coordinate[axis] = layer;
                        coordinate[uAxis] = u;
                        coordinate[vAxis] = v;
                        auto const column = static_cast<std::size_t>(coordinate[0] + coordinate[2] * Chunk::Size);
                        if (coordinate[1] < chunk.minAltitude[column] || coordinate[1] > chunk.maxAltitude[column]) {
                            mask[u + v * Chunk::Size] = 0;
                            continue;
                        }
                        auto const material = chunk.GetVoxel(coordinate[0], coordinate[1], coordinate[2]);
                        mask[u + v * Chunk::Size] = material != 0
                            && visible(coordinate, axis, sign) ? material : 0;
                    }
                }
                for (int v = 0; v < Chunk::Size; ++v) {
                    for (int u = 0; u < Chunk::Size;) {
                        auto const material = mask[u + v * Chunk::Size];
                        if (material == 0) { ++u; continue; }
                        int width = 1;
                        while (u + width < Chunk::Size
                            && mask[u + width + v * Chunk::Size] == material) ++width;
                        int height = 1;
                        while (v + height < Chunk::Size) {
                            bool identical = true;
                            for (int offset = 0; offset < width; ++offset) {
                                if (mask[u + offset + (v + height) * Chunk::Size] != material) {
                                    identical = false;
                                    break;
                                }
                            }
                            if (!identical) break;
                            ++height;
                        }
                        EmitQuad(out, axis, sign, layer, u, v, width, height, material);
                        for (int row = 0; row < height; ++row) {
                            std::fill_n(mask.begin() + u + (v + row) * Chunk::Size, width, std::uint8_t{0});
                        }
                        u += width;
                    }
                }
            }
        }
    }
}

} // namespace

MeshSnapshot MeshSnapshot::Capture(Map const& map, Chunk const& chunk) {
    MeshSnapshot snapshot;
    snapshot.chunk = chunk;
    auto const counts = map.ChunkCounts();
    std::array<int, 3> const dimensions{counts.x, counts.y, counts.z};
    for (int axis = 0; axis < 3; ++axis) {
        int const uAxis = (axis + 1) % 3, vAxis = (axis + 2) % 3;
        for (int sign : {-1, 1}) {
            auto& slab = snapshot.neighbors[axis * 2 + (sign > 0)];
            // Resolve the face policy and locate the adjacent chunk once,
            // rather than repeating a world-coordinate lookup per cell.
            if (map.MeshBetweenChunks()) {
                slab.fill(0);
                continue;
            }
            std::array<int, 3> neighborPosition{chunk.position.x, chunk.position.y, chunk.position.z};
            neighborPosition[axis] += sign;
            bool const outside = neighborPosition[0] < 0 || neighborPosition[0] >= dimensions[0]
                || neighborPosition[1] < 0 || neighborPosition[1] >= dimensions[1]
                || neighborPosition[2] < 0 || neighborPosition[2] >= dimensions[2];
            if (outside) {
                slab.fill(map.MeshExterior() ? 0 : 1);
                continue;
            }
            auto const neighbor = map.GetChunk(neighborPosition[0], neighborPosition[1], neighborPosition[2]);
            if (!neighbor) {
                slab.fill(0);
                continue;
            }
            for (int v = 0; v < Chunk::Size; ++v) {
                for (int u = 0; u < Chunk::Size; ++u) {
                    std::array<int, 3> coordinate{};
                    coordinate[axis] = sign < 0 ? Chunk::Size - 1 : 0;
                    coordinate[uAxis] = u;
                    coordinate[vAxis] = v;
                    // Only occupancy affects visibility. Encoding the already
                    // resolved policy keeps snapshots independent of the map.
                    slab[u + v * Chunk::Size] = neighbor->GetVoxel(coordinate[0], coordinate[1], coordinate[2]) != 0;
                }
            }
        }
    }
    return snapshot;
}

void Mesher::Generate(Map const& map, Chunk const& chunk, std::vector<VoxelVertex>& out) {
    GenerateMesh(chunk, out, [&](std::array<int, 3> coordinate, int axis, int sign) {
        return FaceVisible(map, chunk, coordinate, axis, sign);
    });
}

void Mesher::Generate(MeshSnapshot const& snapshot, std::vector<VoxelVertex>& out) {
    GenerateMesh(snapshot.chunk, out, [&](std::array<int, 3> coordinate, int axis, int sign) {
        int const adjacent = coordinate[axis] + sign;
        if (adjacent >= 0 && adjacent < Chunk::Size) {
            coordinate[axis] = adjacent;
            return snapshot.chunk.GetVoxel(coordinate[0], coordinate[1], coordinate[2]) == 0;
        }
        int const uAxis = (axis + 1) % 3, vAxis = (axis + 2) % 3;
        return snapshot.neighbors[axis * 2 + (sign > 0)]
            [coordinate[uAxis] + coordinate[vAxis] * Chunk::Size] == 0;
    });
}

} // namespace meshing
