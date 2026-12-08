#include "voxel_mesher.h"

#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>

int main() {
    meshing::Map map(64, 64, 64);
    int voxelCount = 0;
    // Same hill formula and x/z ordering as the original MapRenderer.cs.
    for (int x = 0; x < 64; ++x) for (int z = 0; z < 64; ++z) {
        int const height = 1 + static_cast<int>((std::sin(x / 8.0f) + 1) * 4)
            + static_cast<int>((std::sin(z / 4.0f) + 1) * 4);
        for (int y = 0; y < height; ++y) {
            map.SetVoxel(z, y, x, 1);
            ++voxelCount;
        }
    }
    std::vector<std::vector<meshing::VoxelVertex>> outputs(map.Chunks().size());
    auto generate = [&] {
        for (std::size_t i = 0; i < outputs.size(); ++i) {
            if (map.Chunks()[i]) meshing::Mesher::Generate(map, *map.Chunks()[i], outputs[i]);
        }
    };
    for (int i = 0; i < 10; ++i) generate();
    constexpr int iterations = 200;
    auto const started = std::chrono::steady_clock::now();
    for (int i = 0; i < iterations; ++i) generate();
    auto const elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    std::size_t vertices = 0, capacity = 0, chunks = 0;
    for (std::size_t i = 0; i < outputs.size(); ++i) {
        if (!map.Chunks()[i]) continue;
        ++chunks;
        vertices += outputs[i].size();
        capacity += outputs[i].capacity();
    }
    std::cout << std::fixed << std::setprecision(4)
        << "scene=original_64_hills allocated_chunks=" << chunks << " voxels=" << voxelCount
        << " vertices=" << vertices << " quads=" << vertices / 6
        << " vertex_bytes=" << vertices * sizeof(meshing::VoxelVertex)
        << " retained_vertex_capacity_bytes=" << capacity * sizeof(meshing::VoxelVertex)
        << " iterations=" << iterations << " mean_generate_all_chunks_ms=" << elapsed / iterations << '\n';
}
