#include "voxel_mesher.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using Clock = std::chrono::steady_clock;

// Hash slots in index order: incremental edits and bulk initialization may
// publish resident chunks in different orders while producing the same map.
std::uint64_t HashContents(meshing::Map const& map) {
    std::uint64_t hash = 14695981039346656037ull;
    auto append = [&](std::uint64_t value) { hash = (hash ^ value) * 1099511628211ull; };
    auto const size = map.VoxelCounts();
    append(static_cast<std::uint64_t>(size.x));
    append(static_cast<std::uint64_t>(size.y));
    append(static_cast<std::uint64_t>(size.z));
    for (auto const& chunk : map.Chunks()) {
        append(chunk ? 1 : 0);
        if (!chunk) continue;
        append(static_cast<std::uint64_t>(chunk->position.x));
        append(static_cast<std::uint64_t>(chunk->position.y));
        append(static_cast<std::uint64_t>(chunk->position.z));
        for (auto value : chunk->minAltitude) append(value);
        for (auto value : chunk->maxAltitude) append(value);
        for (int z = 0; z < meshing::Chunk::Size; ++z)
            for (int x = 0; x < meshing::Chunk::Size; ++x)
                for (int y = 0; y < meshing::Chunk::Size; ++y)
                    append(chunk->GetVoxel(x, y, z));
    }
    return hash;
}

struct InitializationResult {
    double milliseconds{};
    std::size_t residentChunks{};
    std::uint64_t voxels{}, hash{};
};

InitializationResult MeasureLargeInitialization(bool bulk) {
    constexpr int width = 4096, height = 512;
    InitializationResult result;
    auto const started = Clock::now();
    meshing::Map map(width, height, width);
    if (bulk) {
        // Match the scene's float expressions and integer truncation exactly.
        std::array<int, width> heightsX, heightsZ;
        for (int x = 0; x < width; ++x)
            heightsX[x] = static_cast<int>((std::sin(x / 14.f) + 1.f) * 11.f);
        for (int z = 0; z < width; ++z)
            heightsZ[z] = 8 + static_cast<int>((std::sin(z / 18.f) + 1.f) * 11.f);
        std::vector<int> heights(static_cast<std::size_t>(width) * width);
        for (int z = 0; z < width; ++z) for (int x = 0; x < width; ++x) {
            int const columnHeight = heightsX[x] + heightsZ[z];
            heights[x + static_cast<std::size_t>(z) * width] = columnHeight;
            result.voxels += static_cast<std::uint64_t>(columnHeight);
        }
        map.InitializeHeightmap(heights);
    } else {
        for (int z = 0; z < width; ++z) for (int x = 0; x < width; ++x) {
            int const columnHeight = 8 + static_cast<int>((std::sin(z / 18.f) + 1.f) * 11.f)
                + static_cast<int>((std::sin(x / 14.f) + 1.f) * 11.f);
            result.voxels += static_cast<std::uint64_t>(columnHeight);
            for (int y = 0; y < columnHeight; ++y) map.SetVoxel(x, y, z, 1);
        }
    }
    result.milliseconds = std::chrono::duration<double, std::milli>(Clock::now() - started).count();
    // Full voxel and column-bound validation is deliberately outside the timer.
    result.residentChunks = map.ResidentChunkIndices().size();
    result.hash = HashContents(map);
    return result;
} // Each map is destroyed before the next measurement allocates its data.

int LargeInitializationBenchmark() {
    auto const original = MeasureLargeInitialization(false);
    auto const bulk = MeasureLargeInitialization(true);
    auto print = [](std::string_view method, InitializationResult const& result) {
        std::cout << std::fixed << std::setprecision(4)
            << "scene=4096x512x4096 method=" << method
            << " heightmap_and_fill_ms=" << result.milliseconds
            << " resident_chunks=" << result.residentChunks << " voxels=" << result.voxels
            << " contents_hash64=0x" << std::hex << result.hash << std::dec << '\n';
    };
    print("SetVoxel", original);
    print("InitializeHeightmap", bulk);
    if (original.residentChunks != bulk.residentChunks || original.voxels != bulk.voxels
        || original.hash != bulk.hash)
        throw std::runtime_error("Large initialization paths produced different voxel or column data");
    std::cout << "large_init_equal=true speedup=" << original.milliseconds / bulk.milliseconds << '\n';
    return 0;
}

int OriginalMeshingBenchmark() {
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
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 1) return OriginalMeshingBenchmark();
        if (argc == 2 && std::string_view(argv[1]) == "--large-init") return LargeInitializationBenchmark();
        throw std::invalid_argument("Usage: meshing_cpu_benchmark [--large-init]");
    } catch (std::exception const& error) {
        std::cerr << "Meshing benchmark failure: " << error.what() << '\n';
        return 1;
    }
}
