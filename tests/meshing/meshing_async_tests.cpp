#include "voxel_mesh_tasks.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <iostream>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
using namespace meshing;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
int checks{};

void Check(bool condition, char const* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

bool SameMesh(std::vector<VoxelVertex> const& a, std::vector<VoxelVertex> const& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        auto const& x = a[i];
        auto const& y = b[i];
        if (x.position.x != y.position.x || x.position.y != y.position.y || x.position.z != y.position.z
            || x.normal.x != y.normal.x || x.normal.y != y.normal.y || x.normal.z != y.normal.z
            || x.bary.x != y.bary.x || x.bary.y != y.bary.y || x.material != y.material) return false;
    }
    return true;
}

std::size_t Index(Map const& map, Int3 p) {
    auto counts = map.ChunkCounts();
    return static_cast<std::size_t>(p.y + p.x * counts.y + p.z * counts.x * counts.y);
}

// A deterministic pause inside the actual worker lets edits and destruction
// happen before the worker reads its snapshot. A timeout also bounds failures.
struct BuildGate {
    std::mutex mutex;
    std::condition_variable condition;
    bool released{};
    std::vector<std::thread::id> threads;

    void Wait() {
        std::unique_lock lock(mutex);
        threads.push_back(std::this_thread::get_id());
        condition.notify_all();
        if (!condition.wait_for(lock, 10s, [&] { return released; }))
            throw std::runtime_error("Worker gate was not released");
    }

    void WaitEntered(std::size_t count = 1) {
        std::unique_lock lock(mutex);
        Check(condition.wait_for(lock, 5s, [&] { return threads.size() >= count; }),
            "Worker did not start in time");
    }

    void Release() {
        std::lock_guard lock(mutex);
        released = true;
        condition.notify_all();
    }

    void Generate(MeshSnapshot const& snapshot, std::vector<VoxelVertex>& out) {
        Wait();
        Mesher::Generate(snapshot, out);
    }
};

// Declared after the queue, so assertion failures release workers before the
// queue destructor joins them.
struct ReleaseGate {
    BuildGate& gate;
    ~ReleaseGate() { gate.Release(); }
};

MeshTaskQueue::PollStats Drain(MeshTaskQueue& queue, Map const& map,
    std::function<void(MeshResult const&)> const& accept) {
    MeshTaskQueue::PollStats total;
    auto deadline = Clock::now() + 10s;
    while (queue.Pending()) {
        auto stats = queue.Poll(map, accept);
        total.completed += stats.completed;
        total.discarded += stats.discarded;
        total.failed += stats.failed;
        total.meshMilliseconds += stats.meshMilliseconds;
        Check(Clock::now() < deadline, "Worker result did not complete in time");
        if (queue.Pending()) std::this_thread::sleep_for(1ms);
    }
    return total;
}

void BackgroundAndBackpressure() {
    Map map(96, 32, 32);
    for (int x : {1, 33, 65}) map.SetVoxel(x, 1, 1, 1);
    BuildGate gate;
    MeshTaskQueue queue(2, [&](auto const& snapshot, auto& out) { gate.Generate(snapshot, out); });
    ReleaseGate release{gate};
    Check(queue.Capacity() == 2, "Explicit worker count did not bound queue capacity");
    auto start = Clock::now();
    Check(queue.Submit(map, 0) && queue.Submit(map, 1), "Available worker slots rejected work");
    Check(Clock::now() - start < 500ms, "Submission waited for CPU meshing");
    gate.WaitEntered(2);
    Check(queue.Pending() == 2, "In-flight tasks were not retained");
    Check(!queue.Submit(map, 2), "Queue exceeded its bounded capacity");
    Check(!queue.Submit(map, 0), "Queue accepted duplicate work for one chunk");
    Check(!queue.Submit(map, 99), "Queue accepted an invalid chunk index");
    {
        std::lock_guard lock(gate.mutex);
        for (auto id : gate.threads)
            Check(id != std::this_thread::get_id(), "CPU mesh construction ran on the caller thread");
        Check(gate.threads[0] != gate.threads[1], "Pinned jobs did not use distinct workers");
    }
    std::size_t accepted{};
    start = Clock::now();
    auto polling = queue.Poll(map, [&](auto const&) { ++accepted; });
    Check(Clock::now() - start < 500ms, "Polling waited for CPU meshing");
    Check(accepted == 0 && polling.completed == 0, "An unfinished task was published");
    gate.Release();
    auto stats = Drain(queue, map, [&](MeshResult const& result) {
        ++accepted;
        Check(!result.error, "An ordinary mesh build failed");
        Check(result.mapId == map.Id(), "Result lost its world identity");
        auto const& chunk = *map.Chunks()[result.chunkIndex];
        Check(result.revision == chunk.MeshRevision(), "Result lost its mesh revision");
        Check(result.position == chunk.position, "Result lost its chunk position");
        Check(result.vertices.size() == 36, "An isolated voxel did not have six faces");
        Check(chunk.dirty, "Queue cleared dirty before successful GPU upload");
    });
    Check(accepted == 2 && stats.discarded == 0 && stats.failed == 0,
        "Completed jobs were lost or rejected");
    Check(queue.Submit(map, 2), "Completed jobs did not release capacity");
    Drain(queue, map, [&](auto const&) { ++accepted; });
    Check(accepted == 3, "Backpressured chunk could not be retried");
}

void BatchedWorkersAndLimitedPolling() {
    Map map(224, 32, 32);
    for (int x = 1; x < 224; x += 32) map.SetVoxel(x, 1, 1, 1);
    BuildGate gate;
    std::size_t finished{};
    MeshTaskQueue queue(2, [&](auto const& snapshot, auto& out) {
        gate.Generate(snapshot, out);
        std::lock_guard lock(gate.mutex);
        ++finished;
        gate.condition.notify_all();
    }, 3);
    ReleaseGate release{gate};
    Check(queue.Capacity() == 6, "Batched queue did not separate slots from worker count");
    for (std::size_t i = 0; i < 6; ++i)
        Check(queue.Submit(map, i), "A batch could not queue multiple jobs per worker");
    gate.WaitEntered(2);
    Check(queue.Pending() == 6 && !queue.Submit(map, 6), "Batched queue exceeded its capacity");
    gate.Release();
    {
        std::unique_lock lock(gate.mutex);
        Check(gate.condition.wait_for(lock, 5s, [&] { return finished == 6; }),
            "Workers did not process their queued batch without owner polling");
        Check(gate.threads[0] != gate.threads[1], "Batched jobs did not start on distinct workers");
        for (auto id : gate.threads)
            Check(id != std::this_thread::get_id()
                && (id == gate.threads[0] || id == gate.threads[1]),
                "A batch used the caller or spawned an extra worker");
    }
    Check(queue.Pending() == 6 && !queue.Submit(map, 6),
        "Completed unclaimed results did not retain bounded slots");
    std::size_t accepted{};
    std::size_t firstClaimed = 6;
    auto const accept = [&](MeshResult const& result) {
        Check(!result.error && result.vertices.size() == 36, "A batched mesh was incomplete");
        if (!accepted) firstClaimed = result.chunkIndex;
        ++accepted;
    };
    auto stats = queue.Poll(map, accept, 0);
    Check(stats.completed == 0 && queue.Pending() == 6 && accepted == 0,
        "Zero polling budget claimed work");
    auto const deadline = Clock::now() + 5s;
    do {
        stats = queue.Poll(map, accept, 1);
        Check(Clock::now() < deadline, "Completed batch did not become claimable");
        if (!stats.completed) std::this_thread::yield();
    } while (!stats.completed);
    Check(stats.completed == 1 && accepted == 1 && queue.Pending() == 5,
        "Limited polling consumed more than one result");
    auto const staleIndex = firstClaimed == 5 ? 4 : 5;
    map.SetVoxel(static_cast<int>(staleIndex * 32 + 1), 1, 1, 2);
    auto remaining = Drain(queue, map, accept);
    Check(remaining.completed == 5 && remaining.discarded == 1 && accepted == 5,
        "Limited polling lost results or accepted a stale batched snapshot");
    Check(queue.Submit(map, 6), "Claiming a batch did not release its slots");
    Drain(queue, map, accept);
    Check(accepted == 6, "A new job could not use released batch capacity");
}

void BatchedCancellationAndCacheLimit() {
    Map map(128, 32, 32);
    for (int x = 1; x < 128; x += 32) map.SetVoxel(x, 1, 1, 1);
    BuildGate gate;
    std::atomic<int> built{};
    MeshTaskQueue queue(1, [&](auto const& snapshot, auto& out) {
        gate.Generate(snapshot, out);
        ++built;
    }, 4);
    ReleaseGate release{gate};
    for (std::size_t i = 0; i < 4; ++i)
        Check(queue.Submit(map, i), "Could not submit cancellation batch");
    gate.WaitEntered();
    queue.CancelAll();
    gate.Release();
    auto stats = Drain(queue, map, [](auto const&) {
        Check(false, "A canceled batched result reached the consumer");
    });
    Check(stats.completed == 4 && stats.discarded == 4 && built == 1,
        "Canceling a batch did not skip its queued work");

    std::atomic<int> attempts{};
    std::atomic<bool> oversizedReused{};
    MeshTaskQueue cached(1, [&](auto const& snapshot, auto& out) {
        if (attempts.fetch_add(1) > 0) oversizedReused = out.capacity() != 0;
        // 720 KiB exceeds this 16-slot queue's 512 KiB per-slot cache budget,
        // while remaining below the old 2 MiB per-worker cache allowance.
        out.reserve(20000);
        Mesher::Generate(snapshot, out);
    }, 16);
    for (int i = 0; i < 2; ++i) {
        Check(cached.Submit(map, 0), "Could not submit output-cache check");
        Drain(cached, map, [](auto const& result) {
            Check(!result.error && result.vertices.size() == 36, "Cache check mesh failed");
        });
    }
    Check(!oversizedReused.load(), "Batch slots retained outputs beyond the total cache budget");
}

template<class Edit>
void ExpectStale(Map& map, std::size_t index, Edit edit) {
    BuildGate gate;
    MeshTaskQueue queue(1, [&](auto const& snapshot, auto& out) { gate.Generate(snapshot, out); });
    ReleaseGate release{gate};
    auto revision = map.Chunks()[index]->MeshRevision();
    Check(queue.Submit(map, index), "Could not submit stale-result case");
    gate.WaitEntered();
    edit();
    Check(map.Chunks()[index]->MeshRevision() != revision,
        "An edit did not invalidate the mesh dependency revision");
    gate.Release();
    std::size_t accepted{};
    auto stats = Drain(queue, map, [&](auto const&) { ++accepted; });
    Check(accepted == 0 && stats.discarded == 1, "An obsolete edit result was accepted");
    Check(map.Chunks()[index]->dirty, "Discarding obsolete work cleared dirty");
    Check(queue.Submit(map, index), "Discarded work prevented a fresh build");
    std::vector<VoxelVertex> expected;
    Mesher::Generate(map, *map.Chunks()[index], expected);
    Drain(queue, map, [&](MeshResult const& result) {
        ++accepted;
        Check(!result.error && SameMesh(result.vertices, expected), "Fresh work used an obsolete snapshot");
    });
    Check(accepted == 1, "Fresh mesh did not replace the discarded build");
}

void EditInvalidation() {
    Map self(32, 32, 32);
    self.SetVoxel(4, 4, 4, 1);
    ExpectStale(self, 0, [&] { self.SetVoxel(4, 4, 4, 2); });

    // Every adjacent slab can affect the center, including edits while that
    // chunk was already dirty when its previous revision was submitted.
    for (int axis = 0; axis < 3; ++axis) for (int sign : {-1, 1}) {
        Map map(96, 96, 96);
        int center[]{42, 42, 42};
        center[axis] = sign < 0 ? 32 : 63;
        int neighbor[]{center[0], center[1], center[2]};
        neighbor[axis] += sign;
        map.SetVoxel(center[0], center[1], center[2], 1);
        map.SetVoxel(neighbor[0], neighbor[1], neighbor[2], 1);
        ExpectStale(map, Index(map, {1, 1, 1}), [&] {
            map.SetVoxel(neighbor[0], neighbor[1], neighbor[2], 0);
        });
    }
    Map policy(32, 32, 32);
    policy.SetVoxel(0, 0, 0, 1);
    ExpectStale(policy, 0, [&] { policy.SetMeshExterior(false); });
    ExpectStale(policy, 0, [&] { policy.SetMeshBetweenChunks(true); });
    ExpectStale(policy, 0, [&] { policy.SetVoxel(0, 0, 0, 0); });
}

void NoOpAndUnrelatedEdits() {
    Map map(64, 32, 32);
    map.SetVoxel(31, 5, 5, 1);
    map.SetVoxel(40, 5, 5, 1);
    auto revision = map.Chunks()[0]->MeshRevision();
    std::vector<VoxelVertex> expected;
    Mesher::Generate(map, *map.Chunks()[0], expected);
    BuildGate gate;
    MeshTaskQueue queue(1, [&](auto const& snapshot, auto& out) { gate.Generate(snapshot, out); });
    ReleaseGate release{gate};
    Check(queue.Submit(map, 0), "Could not submit no-op case");
    gate.WaitEntered();
    map.SetVoxel(31, 5, 5, 1);
    map.SetVoxel(-1, 0, 0, 1);
    map.SetMeshExterior(map.MeshExterior());
    map.SetMeshBetweenChunks(map.MeshBetweenChunks());
    map.SetVoxel(40, 5, 5, 2); // Interior of a resident neighbor, away from the slab.
    Check(map.Chunks()[0]->MeshRevision() == revision,
        "A no-op or unrelated edit invalidated a valid result");
    gate.Release();
    std::size_t accepted{};
    Drain(queue, map, [&](MeshResult const& result) {
        ++accepted;
        Check(SameMesh(result.vertices, expected), "Snapshot changed under unrelated live edits");
    });
    Check(accepted == 1, "A valid result was rejected after no-op edits");
}

void WorldLifetimeAndSnapshotOwnership() {
    std::optional<Map> world;
    world.emplace(32, 32, 32);
    world->SetVoxel(1, 2, 3, 7);
    auto originalAddress = &*world;
    auto originalId = world->Id();
    std::vector<VoxelVertex> expected;
    Mesher::Generate(*world, *world->Chunks()[0], expected);
    std::atomic<bool> snapshotIntact{};
    BuildGate gate;
    MeshTaskQueue queue(1, [&](MeshSnapshot const& snapshot, auto& out) {
        gate.Wait();
        Mesher::Generate(snapshot, out);
        snapshotIntact = SameMesh(out, expected);
    });
    ReleaseGate release{gate};
    Check(queue.Submit(*world, 0), "Could not submit world lifetime case");
    gate.WaitEntered();
    world.reset();
    world.emplace(32, 32, 32);
    world->SetVoxel(1, 2, 3, 7); // Same address, chunk index, revision and geometry.
    Check(&*world == originalAddress, "World address reuse test did not reuse storage");
    Check(world->Id() != originalId, "New world reused a destroyed world's identity");
    gate.Release();
    std::size_t accepted{};
    auto stats = Drain(queue, *world, [&](auto const&) { ++accepted; });
    Check(snapshotIntact.load(), "A worker read freed live-world data instead of its owned snapshot");
    Check(accepted == 0 && stats.discarded == 1, "Old world result was accepted by an address-reused world");
    Check(queue.Submit(*world, 0), "A new world could not submit its own result");
    Drain(queue, *world, [&](auto const&) { ++accepted; });
    Check(accepted == 1, "New world result was not accepted");

    auto snapshot = MeshSnapshot::Capture(*world, *world->Chunks()[0]);
    world.reset();
    std::vector<VoxelVertex> afterDestruction;
    Mesher::Generate(snapshot, afterDestruction);
    Check(SameMesh(afterDestruction, expected), "An owned snapshot depended on a live Map");
}

void MovedWorldIdentity() {
    Map source(32, 32, 32);
    source.SetVoxel(1, 1, 1, 1);
    auto id = source.Id();
    BuildGate gate;
    MeshTaskQueue queue(1, [&](auto const& snapshot, auto& out) { gate.Generate(snapshot, out); });
    ReleaseGate release{gate};
    Check(queue.Submit(source, 0), "Could not submit moved-world case");
    gate.WaitEntered();
    Map moved(std::move(source));
    Check(moved.Id() == id && source.Id() != id, "Moving a world did not transfer its identity");
    gate.Release();
    std::size_t accepted{};
    Drain(queue, moved, [&](MeshResult const& result) {
        ++accepted;
        Check(result.mapId == moved.Id(), "Move changed an in-flight world's identity");
    });
    Check(accepted == 1, "Moving a world discarded a valid result");
}

void FailureAndRetry() {
    Map map(32, 32, 32);
    map.SetVoxel(1, 1, 1, 1);
    std::atomic<int> attempts{};
    MeshTaskQueue queue(1, [&](auto const& snapshot, auto& out) {
        if (attempts.fetch_add(1) == 0) throw std::runtime_error("expected mesh failure");
        Mesher::Generate(snapshot, out);
    });
    Check(queue.Submit(map, 0), "Could not submit failing mesh case");
    std::size_t failed{};
    auto stats = Drain(queue, map, [&](MeshResult const& result) {
        Check(bool(result.error), "A worker exception escaped its result");
        try { std::rethrow_exception(result.error); }
        catch (std::runtime_error const& error) {
            Check(std::string(error.what()) == "expected mesh failure", "Worker exception changed in transit");
            ++failed;
        }
    });
    Check(failed == 1 && stats.failed == 1 && map.Chunks()[0]->dirty,
        "A failed mesh lost retry state");
    Check(queue.Submit(map, 0), "A worker failure leaked its queue slot");
    std::size_t accepted{};
    Drain(queue, map, [&](MeshResult const& result) {
        Check(!result.error && result.vertices.size() == 36, "A retry retained failed result data");
        ++accepted;
    });
    Check(accepted == 1, "A failed chunk could not be rebuilt");

    Check(queue.Submit(map, 0), "Could not submit throwing result handler case");
    bool handlerThrew{};
    try {
        Drain(queue, map, [](auto const&) { throw std::runtime_error("expected upload failure"); });
    } catch (std::runtime_error const& error) {
        handlerThrew = std::string(error.what()) == "expected upload failure";
    }
    Check(handlerThrew, "Result handler exception was swallowed");
    Check(queue.Pending() == 0 && map.Chunks()[0]->dirty, "Throwing upload handler leaked work or cleared dirty");
    Check(queue.Submit(map, 0), "Throwing upload handler prevented retry");
    Drain(queue, map, [&](auto const&) { ++accepted; });
    Check(accepted == 2, "Could not retry after an upload handler exception");
}

void CancelAndShutdown() {
    Map map(32, 32, 32);
    map.SetVoxel(1, 1, 1, 1);
    BuildGate gate;
    MeshTaskQueue queue(1, [&](auto const& snapshot, auto& out) { gate.Generate(snapshot, out); });
    ReleaseGate release{gate};
    Check(queue.Submit(map, 0), "Could not submit cancellation case");
    gate.WaitEntered();
    queue.CancelAll();
    gate.Release();
    std::size_t accepted{};
    auto stats = Drain(queue, map, [&](auto const&) { ++accepted; });
    Check(accepted == 0 && stats.discarded == 1, "Canceled result was accepted");
    Check(queue.Submit(map, 0), "Cancellation prevented future work");
    Drain(queue, map, [&](auto const&) { ++accepted; });
    Check(accepted == 1, "Queue could not recover from cancellation");
    queue.Shutdown();
    queue.Shutdown();
    Check(queue.Pending() == 0 && !queue.Submit(map, 0), "A stopped queue retained or accepted work");
    queue.Poll(map, [&](auto const&) { ++accepted; });
    Check(accepted == 1, "Shutdown published a late result");

    BuildGate shutdownGate;
    std::atomic<int> finished{};
    MeshTaskQueue stopping(2, [&](auto const& snapshot, auto& out) {
        shutdownGate.Generate(snapshot, out);
        ++finished;
    });
    ReleaseGate shutdownRelease{shutdownGate};
    Map twoChunks(64, 32, 32);
    twoChunks.SetVoxel(1, 1, 1, 1);
    twoChunks.SetVoxel(33, 1, 1, 1);
    Check(stopping.Submit(twoChunks, 0) && stopping.Submit(twoChunks, 1), "Could not submit shutdown jobs");
    shutdownGate.WaitEntered(2);
    std::jthread releaser([&] {
        std::this_thread::sleep_for(25ms);
        shutdownGate.Release();
    });
    stopping.Shutdown();
    Check(finished == 2 && stopping.Pending() == 0, "Shutdown returned while workers still owned task storage");
    stopping.Poll(twoChunks, [&](auto const&) { ++accepted; });
    Check(accepted == 1 && !stopping.Submit(twoChunks, 0), "Shutdown allowed late uploads or new tasks");

    // Repeated scene exit while a job is pending exercises destructor joins.
    std::atomic<int> active{};
    for (int i = 0; i < 16; ++i) {
        MeshTaskQueue lifetime(1, [&](auto const& snapshot, auto& out) {
            ++active;
            Mesher::Generate(snapshot, out);
            --active;
        });
        Check(lifetime.Submit(map, 0), "Repeated lifetime failed to schedule a job");
    }
    Check(active == 0, "A destroyed queue left a worker accessing its state");
}

} // namespace

int main() {
    try {
        BackgroundAndBackpressure();
        BatchedWorkersAndLimitedPolling();
        BatchedCancellationAndCacheLimit();
        EditInvalidation();
        NoOpAndUnrelatedEdits();
        WorldLifetimeAndSnapshotOwnership();
        MovedWorldIdentity();
        FailureAndRetry();
        CancelAndShutdown();
        std::cout << "meshing async tests passed: " << checks << " checks\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << "meshing async tests failed after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
