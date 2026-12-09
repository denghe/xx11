#pragma once

#include "voxel_mesher.h"
#include <exception>
#include <functional>
#include <limits>
#include <memory>

namespace meshing {

struct MeshResult {
    std::uint64_t mapId{}, revision{};
    std::size_t chunkIndex{};
    Int3 position;
    std::vector<VoxelVertex> vertices;
    std::exception_ptr error;
    double meshMilliseconds{};
};

// All methods and destruction belong to the creating/render thread. Workers
// receive owned CPU snapshots only. Completed results occupy a slot until Poll.
class MeshTaskQueue {
public:
    using BuildFunction = std::function<void(MeshSnapshot const&, std::vector<VoxelVertex>&)>;
    // Zero chooses hardware concurrency minus the caller, clamped to [1, 4].
    // Each worker may queue [1, 16] jobs, including completed unclaimed results.
    explicit MeshTaskQueue(std::uint32_t workers = 0, BuildFunction build = {},
        std::uint32_t jobsPerWorker = 1);
    ~MeshTaskQueue();
    MeshTaskQueue(MeshTaskQueue const&) = delete;
    MeshTaskQueue& operator=(MeshTaskQueue const&) = delete;

    bool Submit(Map const& map, std::size_t chunkIndex);
    struct PollStats {
        std::size_t completed{}, discarded{}, failed{};
        double meshMilliseconds{};
    };
    // Nonblocking. Only matching map/chunk revisions reach accept, including
    // errors. At most maxResults completed jobs are claimed. The slot is freed
    // even if accept throws; dirty is caller-owned.
    PollStats Poll(Map const& map, std::function<void(MeshResult const&)> const& accept,
        std::size_t maxResults = std::numeric_limits<std::size_t>::max());
    [[nodiscard]] std::size_t Pending() const;
    [[nodiscard]] std::size_t Capacity() const;
    void CancelAll() noexcept;
    // Cancel, drain and join before freeing snapshots, outputs or task objects.
    void Shutdown() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace meshing
