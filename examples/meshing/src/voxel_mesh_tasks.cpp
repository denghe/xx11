#include "voxel_mesh_tasks.h"
#include <TaskScheduler.h>
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>

namespace meshing {

struct MeshTaskQueue::Impl {
    struct Job : enki::IPinnedTask {
        MeshSnapshot snapshot;
        MeshResult result;
        BuildFunction const& build;
        std::atomic<bool> canceled{false};

        Job(std::uint32_t worker, Map const& map, std::size_t index, BuildFunction const& build)
            : enki::IPinnedTask(worker), snapshot(MeshSnapshot::Capture(map, *map.Chunks()[index])), build(build) {
            result.mapId = map.Id();
            result.revision = snapshot.chunk.MeshRevision();
            result.chunkIndex = index;
            result.position = snapshot.chunk.position;
        }

        void Execute() override {
            if (canceled.load(std::memory_order_relaxed)) return;
            auto const start = std::chrono::steady_clock::now();
            try { build(snapshot, result.vertices); }
            catch (...) { result.error = std::current_exception(); }
            result.meshMilliseconds = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count();
        }
    };

    enki::TaskScheduler scheduler;
    BuildFunction build;
    std::vector<std::unique_ptr<Job>> jobs;
    std::vector<std::vector<VoxelVertex>> cachedVertices;
    std::thread::id owner = std::this_thread::get_id();
    bool stopped{};

    Impl(std::uint32_t workers, BuildFunction function) : build(std::move(function)) {
        if (!build) build = [](MeshSnapshot const& snapshot, std::vector<VoxelVertex>& out) {
            Mesher::Generate(snapshot, out);
        };
        if (!workers) {
            auto const hardware = std::thread::hardware_concurrency();
            workers = hardware > 1 ? hardware - 1 : 1;
        }
        workers = std::clamp(workers, 1u, 4u);
        jobs.resize(workers);
        cachedVertices.resize(workers);
        scheduler.Initialize(workers + 1); // enki includes the initializing thread.
    }

    void CheckThread() const { assert(owner == std::this_thread::get_id()); }
};

MeshTaskQueue::MeshTaskQueue(std::uint32_t workers, BuildFunction build)
    : impl(std::make_unique<Impl>(workers, std::move(build))) {}
MeshTaskQueue::~MeshTaskQueue() { Shutdown(); }

bool MeshTaskQueue::Submit(Map const& map, std::size_t chunkIndex) {
    impl->CheckThread();
    if (impl->stopped || chunkIndex >= map.Chunks().size() || !map.Chunks()[chunkIndex]) return false;
    auto freeSlot = impl->jobs.size();
    for (std::size_t i = 0; i < impl->jobs.size(); ++i) {
        auto const& job = impl->jobs[i];
        if (!job) { if (freeSlot == impl->jobs.size()) freeSlot = i; }
        else if (!job->canceled.load(std::memory_order_relaxed)
            && job->result.mapId == map.Id() && job->result.chunkIndex == chunkIndex) return false;
    }
    if (freeSlot == impl->jobs.size()) return false;
    auto job = std::make_unique<Impl::Job>(static_cast<std::uint32_t>(freeSlot + 1), map, chunkIndex, impl->build);
    job->result.vertices.swap(impl->cachedVertices[freeSlot]);
    auto task = job.get();
    impl->jobs[freeSlot] = std::move(job);
    // TaskSets may execute inline when enki's pipe is full. Pinning only to
    // workers guarantees that Submit and shutdown never mesh on the caller.
    impl->scheduler.AddPinnedTask(task);
    return true;
}

MeshTaskQueue::PollStats MeshTaskQueue::Poll(Map const& map,
    std::function<void(MeshResult const&)> const& accept) {
    impl->CheckThread();
    PollStats stats;
    for (std::size_t i = 0; i < impl->jobs.size(); ++i) {
        auto& slot = impl->jobs[i];
        // enki's acquire check also ensures it no longer accesses this task.
        // A flag set inside Execute would allow deletion before TaskComplete.
        if (!slot || !slot->GetIsComplete()) continue;
        auto job = std::move(slot);
        auto const& result = job->result;
        ++stats.completed;
        stats.meshMilliseconds += result.meshMilliseconds;
        auto const chunk = result.chunkIndex < map.Chunks().size() ? map.Chunks()[result.chunkIndex].get() : nullptr;
        if (job->canceled.load(std::memory_order_relaxed) || result.mapId != map.Id()
            || !chunk || result.position != chunk->position || result.revision != chunk->MeshRevision()) {
            ++stats.discarded;
        } else {
            if (result.error) ++stats.failed;
            accept(result);
        }
        // Reuse ordinary terrain outputs per worker. Large pathological meshes
        // are released after consumption rather than retained for the scene.
        constexpr std::size_t cacheBytesPerWorker = 2 * 1024 * 1024;
        if (job->result.vertices.capacity() <= cacheBytesPerWorker / sizeof(VoxelVertex)) {
            job->result.vertices.clear();
            job->result.vertices.swap(impl->cachedVertices[i]);
        }
    }
    return stats;
}

std::size_t MeshTaskQueue::Pending() const {
    impl->CheckThread();
    return std::count_if(impl->jobs.begin(), impl->jobs.end(), [](auto const& job) { return bool(job); });
}

std::size_t MeshTaskQueue::Capacity() const { impl->CheckThread(); return impl->jobs.size(); }

void MeshTaskQueue::CancelAll() noexcept {
    impl->CheckThread();
    for (auto const& job : impl->jobs) if (job) job->canceled.store(true, std::memory_order_relaxed);
}

void MeshTaskQueue::Shutdown() noexcept {
    impl->CheckThread();
    if (impl->stopped) return;
    impl->stopped = true;
    CancelAll();
    // Running CPU work is finite; queued canceled jobs execute as no-ops.
    // Keep all enki task objects alive until its completion bookkeeping ends.
    impl->scheduler.WaitforAllAndShutdown();
    for (auto& job : impl->jobs) job.reset();
    for (auto& vertices : impl->cachedVertices) std::vector<VoxelVertex>{}.swap(vertices);
}

} // namespace meshing
