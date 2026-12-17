#pragma once
#include "runtime.h"
#include <spine/spine.h>

namespace gpu38 {
struct Entry {
    uint track;
    spine::Animation *anim;
    float delay = 0, fade = .25f, alpha = 1, speed = 1;
    float threshold = 0;
    bool loop = true, add = false, hold = false, interrupt = false;
};
inline std::vector<std::string> splitFields(std::string_view s, char delim) {
    std::vector<std::string> result;
    for (;;) {
        auto n = s.find(delim);
        result.emplace_back(s.substr(0, n));
        if (n == s.npos)
            return result;
        s.remove_prefix(n + 1);
    }
}
inline std::vector<Entry> parseQueue(spine::SkeletonData &data, std::string_view spec) {
    std::vector<Entry> result;
    uint track = 0;
    for (auto &line : splitFields(spec, '/')) {
        if (!line.empty())
            for (auto &item : splitFields(line, ',')) {
                auto parts = splitFields(item, ':');
                require(!parts[0].empty() && parts.size() <= 7,
                        "Expected clip:delay:mix:alpha:flags:speed:eventThreshold");
                Entry e{track, data.findAnimation(parts[0].c_str())};
                require(e.anim, "Unknown queue animation");
                auto number = [&](size_t i, float &dest) {
                    if (i >= parts.size() || parts[i].empty())
                        return;
                    size_t n;
                    dest = std::stof(parts[i], &n);
                    require(n == parts[i].size() && std::isfinite(dest), "Invalid queue number");
                };
                number(1, e.delay);
                number(2, e.fade);
                number(3, e.alpha);
                number(5, e.speed);
                number(6, e.threshold);
                require(e.threshold >= 0 && e.threshold <= 1, "Invalid event threshold");
                require(e.fade >= 0 && e.alpha >= 0 && e.alpha <= 1 && e.speed >= 0,
                        "Invalid mix, weight or speed");
                if (parts.size() > 4)
                    for (auto &flag : splitFields(parts[4], '+')) {
                        if (flag == "once")
                            e.loop = false;
                        else if (flag == "add")
                            e.add = true;
                        else if (flag == "set")
                            e.interrupt = true;
                        else if (flag == "hold")
                            e.hold = true;
                        else
                            require(flag.empty(), "Unknown queue flag");
                    }
                require(!e.add || track, "Spine reserves track zero for First blending");
                require(!e.interrupt || (!result.empty() && result.back().track == track && e.delay >= 0),
                        "Set needs a preceding entry and nonnegative delay");
                result.push_back(e);
            }
        ++track;
    }
    require(!result.empty(), "Empty queue");
    return result;
}

struct Notification {
    uint instance, track, entry;
    spine::EventType type;
    spine::Animation *animation;
    spine::Event *event;
    bool operator==(const Notification &) const = default;
};

struct EventSink {
    using Listener = std::function<void(const Notification &)>;
    Listener state;
    std::vector<Listener> entries;
    uint64_t counts[6]{};
    double dispatchSeconds = 0;
    void invoke(Notification n) {
        ++counts[n.type];
        if (entries[n.entry])
            entries[n.entry](n);
        if (state)
            state(n);
    }
    void deliver(Notification n) {
        invoke(n);
        if (n.type == spine::EventType_End) {
            n.type = spine::EventType_Dispose;
            invoke(n);
        }
    }
};

struct PlaybackRuntime : Runtime {
    using Runtime::Runtime;
    bool profileMemory = false;
    float lastTime = -1;
    HANDLE paceTimer = nullptr;
    void initPlayback() {
        initDevice();
        D3D12_COMMAND_QUEUE_DESC q{};
        for (auto &s : ring)
            check(device->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&s.allocator)));
        check(device->CreateCommandList(0, q.Type, ring[0].allocator.Get(), nullptr, IID_PPV_ARGS(&cmd)));

        fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        require(fenceEvent != nullptr, "Direct fence event creation failed");
    }
    ComPtr<ID3D12CommandQueue> copyQueue;
    ComPtr<ID3D12Fence> copyFence;
    UINT64 copyTicket = 0;
    EventSink events;
    static constexpr uint depth = 4;
    struct Slot {
        ComPtr<ID3D12CommandAllocator> allocator;
        Resource output, read, timestamps, matrices;
        ComPtr<ID3D12CommandAllocator> copyAllocator;
        ComPtr<ID3D12GraphicsCommandList> copyList;
        uint records = 0, primary = 0;
        UINT64 spillOffset = 0;
        UINT64 readBytes = 0;
        uint quietUses = 0;
        UINT64 quietMax = 0;
        bool copied = false;
        UINT64 fenceValue = 0;
        bool hasEvents = false;
        std::function<void(Slot &)> completed;
        uint64_t sequence = 0;
        Clock::time_point submitted{};
        bool split = false;
        ComPtr<ID3D12CommandAllocator> dmaAllocator;
        ComPtr<ID3D12GraphicsCommandList> dmaList;
        bool dma = false;
        UINT64 prefix = 0;
        const uint *mapped = nullptr;
        uint emptyUses = 0;
        void unmap() {
            if (mapped) {
                D3D12_RANGE empty{};
                read->Unmap(0, &empty);
                mapped = nullptr;
            }
        }
        ~Slot() { unmap(); }
    };
    Slot ring[depth];
    uint current = 0, pending = 0;
    uint64_t submitSequence = 0;
    bool lowLatency = true, measureLatency = false, independent = true;
    std::vector<double> firstListener, lastListener;
    std::vector<uint> frameLag;
    bool asynchronous = false;
    uint capacity = 0, eventBits = 0, recordBytes = 0;
    uint64_t transferBytes = 0, extraBytes = 0, inlineBatches = 0;
    bool coalesce = true;
    UINT64 blocks = 0;
    double waitMs = 0;
    HANDLE fenceEvent = nullptr;
    HANDLE copyFenceEvent = nullptr;
    // A persistent readback mapping is only inspected after its producer fence.
    void mapRead(Slot &slot) {
        if (slot.mapped)
            return;
        void *base;
        check(slot.read->Map(0, nullptr, &base));
        slot.mapped = static_cast<const uint *>(base);
    }
    Resource zeroCounter;
    bool fixedCapacity = false;
    static constexpr UINT64 page = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    uint grows = 0, shrinks = 0, quietFrames = 0, scratchMax = 0;
    UINT64 liveRead = 0, peakRead = 0;
    UINT64 readSize(UINT64 bytes) const {
        return std::min<UINT64>(4 + UINT64(capacity) * recordBytes, (bytes + page - 1) / page * page);
    }
    void resizeRead(Slot &slot, UINT64 bytes) {
        slot.unmap();
        slot.read = buffer(bytes, D3D12_HEAP_TYPE_READBACK);
        liveRead = liveRead - slot.readBytes + bytes;
        peakRead = std::max(peakRead, liveRead);
        slot.readBytes = bytes;
        slot.quietUses = 0;
        slot.quietMax = 0;
    }
    // Return true when resizing invalidates the counter copy and its prefix.
    bool fitRead(Slot &slot, UINT64 bytes) {
        if (fixedCapacity)
            return false;
        UINT64 needed = readSize(bytes);
        if (needed > slot.readBytes) {
            resizeRead(slot, readSize(bytes + bytes / 4));
            ++grows;
            return true;
        } else if (needed < slot.readBytes && bytes <= slot.readBytes / 2) {
            slot.quietMax = std::max(slot.quietMax, needed);
            if (++slot.quietUses == 16) {
                resizeRead(slot, slot.quietMax);
                ++shrinks;
                return true;
            }
        } else {
            slot.quietUses = 0;
            slot.quietMax = 0;
        }
        return false;
    }
    // Output N is shared with N-2. Each slot keeps a reference to its
    // generation until its own payload fence retires, including during resize.
    struct Output {
        Resource buffer;
        UINT64 target = 0, quietMax = 0;
        uint quiet = 0;
    } outputs[2];
    bool dynamicOutput = false;
    UINT64 minOutput = 0;
    uint outGrows = 0, outShrinks = 0, spills = 0;
    UINT64 spillBytes = 0, peakOutput = 0;
    UINT64 outputUsage() {
        UINT64 total = 0;
        ID3D12Resource *seen[depth + 2]{};
        uint n = 0;
        auto add = [&](const Resource &r) {
            if (!r || std::find(seen, seen + n, r.Get()) != seen + n)
                return;
            seen[n++] = r.Get();
            total += (r->GetDesc().Width + page - 1) / page * page;
        };
        for (auto &o : outputs)
            add(o.buffer);
        for (auto &slot : ring)
            add(slot.output);
        return total;
    }
    void allocateOutput(Output &o) {
        o.buffer = buffer(o.target, D3D12_HEAP_TYPE_DEFAULT);
        transition(o.buffer.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                   D3D12_RESOURCE_STATE_COPY_SOURCE);
        peakOutput = std::max(peakOutput, outputUsage());
    }
    void fitOutput(Slot &slot, UINT64 bytes) {
        if (!dynamicOutput)
            return;
        auto &o = outputs[(&slot - ring) % 2];
        auto needed = std::max(minOutput, readSize(bytes));
        if (needed > o.target) {
            o.target = readSize(bytes + bytes / 4);
            ++outGrows;
        } else if (needed < o.target && bytes <= o.target / 2) {
            o.quietMax = std::max(o.quietMax, needed);
            if (++o.quiet < 16)
                return;
            o.target = o.quietMax;
            ++outShrinks;
        }
        o.quiet = 0;
        o.quietMax = 0;
    }
    std::vector<uint64_t> records, scratch;
    const std::vector<Notification> *eventTable = nullptr;
    ComPtr<ID3D12PipelineState> eventCS;
    bool listening = false, awaiting = false;

    // Never release resources referenced by queued commands on an exceptional exit.
    ~PlaybackRuntime() {
        if (paceTimer)
            CloseHandle(paceTimer);
        if (ticket && fence && fence->GetCompletedValue() < ticket)
            fence->SetEventOnCompletion(ticket, nullptr);
        if (copyTicket && copyFence && copyFence->GetCompletedValue() < copyTicket)
            copyFence->SetEventOnCompletion(copyTicket, nullptr);
        if (fenceEvent)
            CloseHandle(fenceEvent);
        if (copyFenceEvent)
            CloseHandle(copyFenceEvent);
    }
    template <class Model>
    void enableEvents(Model &m, bool force32 = false, bool fixed = false, bool adaptive = true) {
        require(frame.mode == Queued, "Events require AnimationState queue playback");
        if (!eventCS) {
            D3D12_COMMAND_QUEUE_DESC cq{D3D12_COMMAND_LIST_TYPE_COPY};
            check(device->CreateCommandQueue(&cq, IID_PPV_ARGS(&copyQueue)));
            check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&copyFence)));
            copyFenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            require(copyFenceEvent != nullptr, "Copy fence event creation failed");

            eventCS = computeState(507);
            const uint codes = uint(m.notifications.size());
            eventBits = force32 ? 32 : codes <= 16 ? 4 : codes <= 256 ? 8 : codes <= 65536 ? 16 : 32;
            if (eventBits < 32 && frame.count > (UINT_MAX >> eventBits) + 1)
                eventBits = 32;
            recordBytes = eventBits == 32 ? 8 : 4;
            fixedCapacity = fixed;
            uint limit = m.eventStride - 1;
            // A positive-duration single entry starts at zero and cannot
            // complete on that update. Each key can occur at most once.
            if (!fixed && m.queue.size() == 1 && m.queue.front().anim->getDuration() > 0)
                --limit;
            const uint64_t maxRecords = uint64_t(limit) * frame.count;
            require(limit < (1u << 26) && maxRecords <= (UINT_MAX - 1) / (recordBytes / 4),
                    "Event buffer too large");
            capacity = uint(maxRecords);
            uint width = eventBits == 4 ? 0 : eventBits == 8 ? 1 : eventBits == 16 ? 2 : 3;
            frame.eventStride = limit | (width << 26);
            dynamicOutput = adaptive && !fixed;
            if (dynamicOutput) {
                // Each parity has half the unused queued state snapshot.
                // Keep enough primary records to cover even the full queue bound.
                UINT64 reserve = UINT64(frame.count) * sizeof(World) / 2 / recordBytes;
                minOutput = readSize(4 + (maxRecords - std::min(maxRecords, reserve)) * recordBytes);
                for (auto &o : outputs) {
                    o.target = minOutput;
                    allocateOutput(o);
                }
            }
            const uint zero = 0;
            zeroCounter = upload(&zero, 1);
            for (uint i = 0; i < depth; ++i) {
                auto &slot = ring[i];
                const auto bytes = 4 + maxRecords * recordBytes;
                if (dynamicOutput)
                    slot.output = outputs[i % 2].buffer;
                else if (!fixed && i >= 2)
                    slot.output = ring[i % 2].output;
                else {
                    slot.output = buffer(bytes, D3D12_HEAP_TYPE_DEFAULT);
                    transition(slot.output.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
                }
                resizeRead(slot, fixed ? bytes : readSize(4));
                check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                     IID_PPV_ARGS(&slot.copyAllocator)));
                check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot.copyAllocator.Get(),
                                                nullptr, IID_PPV_ARGS(&slot.copyList)));
                check(slot.copyList->Close());
                check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COPY,
                                                     IID_PPV_ARGS(&slot.dmaAllocator)));
                check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COPY, slot.dmaAllocator.Get(),
                                                nullptr, IID_PPV_ARGS(&slot.dmaList)));
                check(slot.dmaList->Close());
            }
            eventTable = &m.notifications;
            events.entries.resize(m.queue.size());
            printf("Sparse events: 4-byte count + %u bytes/record, %u-bit codes, capacity %u\n", recordBytes,
                   eventBits, capacity);
        }
        asynchronous = listening = true;
    }
    // Avoid a kernel round trip for a short transfer, then block on the fence.
    void waitForTicket(ID3D12Fence *target, UINT64 value, bool shortWait) {
        if (target->GetCompletedValue() >= value)
            return;
        if (shortWait) {
            const auto until = Clock::now() + std::chrono::microseconds(40);
            do {
                for (int i = 0; i < 8; ++i)
                    YieldProcessor();
                if (target->GetCompletedValue() >= value)
                    return;
            } while (Clock::now() < until);
        }
        ++blocks;
        HANDLE event = target == fence.Get() ? fenceEvent : copyFenceEvent;
        require(event != nullptr, "Fence wait event is not initialized");
        check(target->SetEventOnCompletion(value, event));
        require(WaitForSingleObject(event, INFINITE) == WAIT_OBJECT_0, "Fence wait failed");
    }
    void waitForFrame(Slot &slot) {
        waitForTicket(fence.Get(), slot.fenceValue, slot.split && slot.dma && frame.count <= 10000);
        check(device->GetDeviceRemovedReason());
    }
    // The host must see the count before recording the exact-length payload.
    // The Direct fence covers both animation and the counter readback.
    bool preparePayload(Slot &slot, bool dma = false) {
        if (!slot.hasEvents || slot.copied)
            return false;
        auto begin = Clock::now();
        waitForFrame(slot);
        waitMs += std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
        if (slot.prefix) {
            slot.records = *slot.mapped;
            slot.emptyUses = slot.records ? 0 : std::min(4u, slot.emptyUses + 1);
        } else {
            D3D12_RANGE header{0, 4}, empty{};
            void *ptr;
            check(slot.read->Map(0, &header, &ptr));
            slot.records = *static_cast<const uint *>(ptr);
            slot.read->Unmap(0, &empty);
        }
        require(slot.records <= capacity, "GPU event stream overflow");
        slot.copied = true;
        const UINT64 bytes = UINT64(slot.records) * recordBytes;
        UINT64 first = UINT64(std::min(slot.primary, slot.records)) * recordBytes;
        fitOutput(slot, 4 + bytes);
        transferBytes += 4 + bytes;
        if (slot.prefix && bytes <= slot.prefix) {
            extraBytes += slot.prefix - bytes;
            inlineBatches += slot.records != 0;
            return false;
        }
        // A partial prefix survives only if the allocation survives. A
        // shrink on the sixteenth quiet use also discards that prefix.
        UINT64 skip = slot.prefix;
        if (fitRead(slot, 4 + bytes)) {
            extraBytes += skip;
            skip = 0;
        }
        if (!bytes)
            return false;
        auto list = dma ? slot.dmaList.Get() : slot.copyList.Get();
        auto allocator = dma ? slot.dmaAllocator.Get() : slot.copyAllocator.Get();
        check(allocator->Reset());
        check(list->Reset(allocator, nullptr));
        if (!dma)
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 3 * maxBatch);
        if (first > skip)
            list->CopyBufferRegion(slot.read.Get(), 4 + skip, slot.output.Get(), 4 + skip, first - skip);
        if (first < bytes) {
            require(dynamicOutput && bytes - first <= UINT64(frame.count) * sizeof(World) / 2,
                    "Event spill exceeds pose storage");
            ++spills;
            spillBytes += bytes - first;
            if (!dma)
                transition(poses.Get(), poseRead, D3D12_RESOURCE_STATE_COPY_SOURCE, list);
            list->CopyBufferRegion(slot.read.Get(), 4 + first, poses.Get(), slot.spillOffset, bytes - first);
            if (!dma)
                transition(poses.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, poseRead, list);
        }
        if (!dma) {
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 3 * maxBatch + 1);
            list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 3 * maxBatch, 2,
                                   slot.timestamps.Get(), 3 * maxBatch * 8);
        }
        check(list->Close());
        return true;
    }
    void finishPayload(Slot &slot) {
        if (!preparePayload(slot))
            return;
        ID3D12CommandList *lists[] = {slot.copyList.Get()};
        queue->ExecuteCommandLists(1, lists);
        check(queue->Signal(fence.Get(), ++ticket));
        slot.fenceValue = ticket;
    }
    // The animation fence covers the four-byte count and the UAV writes.
    // Buffers decay to COMMON between queue executions. Only read-only
    // accesses are allowed until the copy fence has completed.
    void transferEvents(Slot &slot) {
        if (!preparePayload(slot, true))
            return;
        ID3D12CommandList *lists[] = {slot.dmaList.Get()};
        copyQueue->ExecuteCommandLists(1, lists);
        check(copyQueue->Signal(copyFence.Get(), ++copyTicket));
        auto begin = Clock::now();
        waitForTicket(copyFence.Get(), copyTicket, true);
        waitMs += std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
        check(device->GetDeviceRemovedReason());
    }
    void deliverFrame(Slot &slot) {
        drainEvents(slot);
        // A shrink can release the mapped prefix, so defer it until after delivery.
        if (slot.prefix && UINT64(slot.records) * recordBytes <= slot.prefix)
            fitRead(slot, 4 + UINT64(slot.records) * recordBytes);
    }
    void drainEvents(Slot &slot) {
        // Release the sorting workspace after a sustained drop in occupancy.
        if (!fixedCapacity && records.capacity() > 1024 && slot.records <= records.capacity() / 4) {
            scratchMax = std::max(scratchMax, slot.records);
            if (++quietFrames == 64) {
                std::vector<uint64_t>(scratchMax).swap(records);
                if (frame.count > 1)
                    std::vector<uint64_t>(scratchMax).swap(scratch);
                quietFrames = scratchMax = 0;
            }
        } else
            quietFrames = scratchMax = 0;
        if (!slot.records)
            return;
        auto start = Clock::now();
        records.resize(slot.records);
        D3D12_RANGE range{4, 4 + SIZE_T(slot.records) * recordBytes}, empty{};
        void *memory = nullptr;
        if (slot.prefix)
            mapRead(slot);
        else
            check(slot.read->Map(0, &range, &memory));
        auto words = (slot.prefix ? slot.mapped : static_cast<const uint *>(memory)) + 1;
        if (eventBits == 32) {
            uint i = 0;
            for (; i < std::min(slot.primary, slot.records); ++i, words += 2)
                records[i] = (uint64_t(words[1]) << 32) | words[0];
            // Wide spill pairs use exact numeric floats in the pose buffer.
            for (; i < slot.records; ++i, words += 2) {
                float pair[2];
                memcpy(pair, words, sizeof(pair));
                records[i] = (uint64_t(pair[1]) << 32) | uint(pair[0]);
            }
        } else {
            uint mask = UINT_MAX >> (32 - eventBits);
            for (auto &r : records) {
                uint word = *words++;
                r = (uint64_t(word >> eventBits) << 32) | (word & mask);
            }
        }
        if (!slot.prefix)
            slot.read->Unmap(0, &empty);
        // Stable radix passes preserve each lane's append order, including
        // multiple events for one instance. No scan over inactive instances.
        if (frame.count > 1) {
            scratch.resize(records.size());
            for (uint shift = 0; shift < 32 && ((frame.count - 1) >> shift); shift += 9) {
                uint bins[512]{};
                auto bucket = [shift](uint64_t r) { return uint(r >> (32 + shift)) & 511; };
                for (auto r : records)
                    ++bins[bucket(r)];
                uint sum = 0;
                for (auto &n : bins) {
                    uint old = n;
                    n = sum;
                    sum += old;
                }
                for (auto r : records)
                    scratch[bins[bucket(r)]++] = r;
                records.swap(scratch);
            }
        }
        const bool timed = measureLatency && profileMemory;
        auto lag = uint(submitSequence - slot.sequence);
        if (lowLatency)
            require(lag == 0, "Event delivery escaped its source frame");
        Clock::time_point first;
        for (auto &r : records) {
            auto message = eventTable->at(uint(r));
            message.instance = uint(r >> 32);
            require(message.instance < frame.count, "Invalid event instance");
            if (timed && &r == records.data())
                first = Clock::now();
            events.deliver(message);
        }
        if (timed) {
            auto end = Clock::now();
            firstListener.push_back(std::chrono::duration<double, std::milli>(first - slot.submitted).count());
            lastListener.push_back(std::chrono::duration<double, std::milli>(end - slot.submitted).count());
            frameLag.push_back(lag);
        }
        events.dispatchSeconds += std::chrono::duration<double>(Clock::now() - start).count();
    }
    void retire() {
        auto &slot = ring[(current + depth - pending) % depth];
        finishPayload(slot);
        waitForFrame(slot);
        --pending;
        auto done = std::move(slot.completed);
        if (slot.hasEvents)
            deliverFrame(slot);
        if (dynamicOutput)
            slot.output.Reset();
        if (done)
            done(slot);
    }
    // Start animation before recording the draw. The allocator stays live
    // until the final draw fence, even when callbacks have already run.
    void submitAnimation() {
        auto &slot = ring[current];
        check(cmd->Close());
        ID3D12CommandList *lists[] = {cmd.Get()};
        slot.sequence = ++submitSequence;
        if (measureLatency)
            slot.submitted = Clock::now();
        queue->ExecuteCommandLists(1, lists);
        check(queue->Signal(fence.Get(), ++ticket));
        slot.fenceValue = ticket;
        slot.hasEvents = true;
        slot.copied = false;
        slot.records = 0;
        slot.split = true;
        check(cmd->Reset(slot.allocator.Get(), nullptr));
    }
    void flush() {
        while (pending)
            retire();
    }
    void clearEvents() {
        flush();
        if (!listening || lastTime < 0)
            return;
        frame.delta = -2;
        animate();
        submit();
        lastTime = -1;
    }
    void submit(bool defer = false, std::function<void(Slot &)> done = {}) {
        check(cmd->Close());
        auto &slot = ring[current];
        const bool split = slot.split;
        slot.dma = split && independent;
        if (split) {
            // In independent mode submit the draw before reading the counter
            // so rasterization can overlap the copy engine and CPU dispatch.
            if (!slot.dma)
                finishPayload(slot);
            ID3D12CommandList *lists[] = {cmd.Get()};
            queue->ExecuteCommandLists(1, lists);
            check(queue->Signal(fence.Get(), ++ticket));
            if (slot.dma)
                transferEvents(slot);
            else
                waitForFrame(slot);
            slot.split = false;
            slot.hasEvents = false;
        } else {
            auto &older = ring[(current + depth - 2) % depth];
            bool copy = pending >= 2 && preparePayload(older);
            ID3D12CommandList *lists[] = {cmd.Get(), older.copyList.Get()};
            if (copy && !fixedCapacity)
                std::swap(lists[0], lists[1]);
            slot.sequence = ++submitSequence;
            if (measureLatency)
                slot.submitted = Clock::now();
            queue->ExecuteCommandLists(copy ? 2 : 1, lists);
            check(queue->Signal(fence.Get(), ++ticket));
            if (copy)
                older.fenceValue = ticket;
            slot.hasEvents = awaiting;
            slot.copied = false;
            slot.records = 0;
        }
        slot.fenceValue = ticket;
        awaiting = false;
        slot.completed = std::move(done);
        ++pending;
        current = (current + 1) % depth;
        if (split)
            deliverFrame(slot);
        if (!defer || (lowLatency && slot.hasEvents))
            flush();
        else if (pending == depth)
            retire();
        auto &next = ring[current];
        check(next.allocator->Reset());
        check(cmd->Reset(next.allocator.Get(), nullptr));
    }
    void animate() {
        transition(poses.Get(), poseRead, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        cmd->SetComputeRootSignature(root.Get());
        if (listening) {
            require(!awaiting, "Submit each event frame before recording another");
            auto &slot = ring[current];
            if (dynamicOutput) {
                auto &o = outputs[current % 2];
                if (o.target != o.buffer->GetDesc().Width)
                    allocateOutput(o);
                slot.output = o.buffer;
                slot.spillOffset =
                    UINT64(frame.count) * sizeof(World) * (frame.bones + frame.morphs + 2 * frame.scratch) +
                    (current % 2) * (UINT64(frame.count) * sizeof(World) / 2 / recordBytes) * recordBytes;
            }
            slot.primary = uint((slot.output->GetDesc().Width - 4) / recordBytes);
            auto out = ring[current].output.Get();
            transition(out, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
            cmd->CopyBufferRegion(out, 0, zeroCounter.Get(), 0, 4);
            transition(out, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            cmd->SetComputeRootUnorderedAccessView(9, out->GetGPUVirtualAddress());
        }
        cmd->SetPipelineState(listening ? eventCS.Get() : cs.Get());
        Frame dispatch = frame;
        if (listening) {
            // EVENT_PASS reuses the sampling offset constant for the primary record count.
            dispatch.sampleBase = ring[current].primary;
            dispatch.eventStride |= (current % 2) << 28;
        }
        dispatchPose(dispatch);
        if (listening) {
            auto out = ring[current].output.Get();
            transition(out, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
            auto &slot = ring[current];
            slot.prefix = 0;
            if (coalesce && lowLatency && independent) {
                // Size both sides before recording the copy. Never decode padding.
                // Start with one record per eight instances. Repeated empty
                // frames reduce this slot to a single cache line.
                UINT64 budget =
                    std::min<UINT64>(page, ((4 + UINT64(frame.count) * recordBytes / 8 + 255) / 256) * 256);
                if (slot.emptyUses >= 4)
                    budget = 64;
                slot.prefix = std::min({budget - 4, slot.readBytes - 4, UINT64(slot.primary) * recordBytes});
                slot.prefix -= slot.prefix % recordBytes;
                mapRead(slot);
            } else
                slot.unmap();
            cmd->CopyBufferRegion(slot.read.Get(), 0, out, 0, 4 + slot.prefix);
            awaiting = true;
        }
    }
};
} // namespace gpu38
