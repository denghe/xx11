# GPU AnimationState events

Select `Events: run` on Spineboy ESS or `Events: walk > run > jump` on Spineboy Pro. The title counts keyed events across instances. Select the benchmark button to time the same event path. Other presets keep their original performance profile.

Use the Release executable from [the build instructions](README.md). These commands run on a private desktop.

```powershell
python tests/phys/run_silent.py --exe $exe --timeout 300 --log build/sp38/event-cpu.log -- --event-cpu
python tests/phys/run_silent.py --exe $exe --timeout 300 --log build/sp38/event-cpu-60.log -- --event-cpu-60
python tests/phys/run_silent.py --exe $exe --timeout 180 --log build/sp38/event-check.log -- --event-check
python tests/phys/run_silent.py --exe $exe --timeout 240 --log build/sp38/event-deferred.log -- --event-bench-deferred
python tests/phys/run_silent.py --exe $exe --timeout 240 --log build/sp38/event-comparison.log -- --event-latency
python tests/phys/run_silent.py --exe $exe --timeout 240 --log build/sp38/event-60.log -- --event-latency-60
python tests/phys/run_silent.py --exe $exe --timeout 240 --log build/sp38/event-sync.log -- --event-bench-sync
python tests/phys/run_silent.py --exe $exe --timeout 240 --log build/sp38/event-burst.log -- --event-burst-check
python tests/phys/run_silent.py --exe $exe --timeout 240 --log build/sp38/event-output.log -- --event-bench-fixed-output
python tests/phys/run_silent.py --exe $exe --timeout 240 --log build/sp38/event-fixed.log -- --event-bench-fixed
python tests/phys/run_silent.py --exe $exe --timeout 240 --log build/sp38/event-bench.log -- --event-bench
python tests/phys/run_silent.py --exe $exe --timeout 120 --log build/sp38/events.log -- --model spineboy-ess --queue "run::::::1,idle:.25:.6" --events --count 1 --batches 60
```

## Callbacks

Use `--events` with an original clip or a queue. The CLI logs instance zero and dispatches every instance. The original fixed playlists use a separate snapshot evaluator. Express those combinations as queues for callbacks. The optional seventh entry field is the outgoing event threshold in [0, 1], default 0. A positive-duration fade emits outgoing keys while its mix fraction is strictly below this value. Completion follows the vendored 3.8 loop-seam comparison, including its behavior for zero duration and large steps.

Call `gpu.enableEvents(model)` after validation and before playback. Set `gpu.events.entries[index]` and/or `gpu.events.state` to functions accepting `const Notification &`. The index is the zero-based entry in the flattened queue. Each message carries the instance, track, entry, animation, event type and optional original Spine event. The event exposes time, name, integer, float, string and audio metadata. These pointers belong to the model. Copy any values needed beyond its lifetime.

The event shader uses one atomic append per emitted notification. A record contains the instance ID and an index into the immutable notification table. The shader packs both into one 32-bit word when the ID fits alongside a 4, 8 or 16-bit index. Larger tables or crowds use two words. End also delivers Dispose on the host. A queued entry removed before starting emits its own Dispose record. The entry listener runs before the state listener. The shader variant for disabled events skips all writes and readback.

## Sparse readback

Four slots share two GPU output buffers. Each slot owns its readback buffer, timestamp storage and command allocators. Animation resets a GPU counter and appends records. By default the Direct queue copies the four-byte count and a bounded prefix of primary records together. The draw is submitted before the CPU reads the count. After observing the animation fence, the CPU validates the count and dispatches complete batches directly from the persistent mapping. Larger batches use the independent Copy queue to fetch any missing primary records and spill data. Buffer decay to COMMON at the execution boundary permits read-only access from both queues. The CPU observes a separate Copy fence before reading the payload or allowing the next animation write. The Direct draw fence still protects allocator reuse. This lets drawing overlap the payload and CPU callbacks. Empty frames skip the Copy queue. A bounded spin of up to 40 microseconds precedes a blocking payload wait. At up to 10,000 instances the header also uses this strategy. This trades CPU time for reduced wake-up latency. A stable radix sort by instance ID restores instance order while preserving each shader lane's append order. CPU work scales with emitted records and the radix bins.

Callbacks run in order on the submitting thread during the source frame, before the next animation submission and before Present. This adds CPU waits. Zero intervening frames does not imply zero elapsed time or a real-time deadline. Draw completion and timing data can still be deferred. Use `gpu.flush()` before switching policies. `clearEvents()` drains the ring and clears tracks synchronously. Defer mutations to a later update and avoid recursive submission from a listener. The lab does not play audio or implement a general callback-driven queue editor.

## Dynamic capacity

In the deferred benchmark frame N copies the payload from N-2 before resetting their shared output buffer. The transition from COPY_SOURCE to COPY_DEST orders those operations on the direct queue. GPU writes retain a guaranteed upper bound for the configured queue. For a single entry with positive duration the initial update cannot both start and complete the entry, so it needs at most one lifecycle record plus the timeline keys. Multi-entry queues keep their conservative bound.

In queued mode each instance already has an unused 24-byte state snapshot in the pose buffer. Queue clocks live separately. The queued shader returns the same zero legacy state directly and leaves that snapshot available to event playback. Even and odd frames each have half of the region. A record past the primary GPU buffer limit goes to the corresponding half using the original append index. Two range copies assemble the ordered payload. This preserves the frame that triggered expansion without replaying the animation or copying unused capacity. The shader stores wide spill records as pairs of numeric floats. Event indices below 2^24 and instance IDs below 100,000 are exactly representable.

For a queue bound of C records, N instances and B bytes per record, each output must hold at least max(0, C - floor(12 N / B)) primary records plus its four-byte counter. Allocation rounds up to 64 KiB and caps at the full stream size. When observed demand exceeds the target, the next available generation grows with 25% headroom. After 16 low-demand uses of that parity, the target drops to the largest requirement in the window. Each in-flight slot retains its own resource reference through its payload fence. A large queue may still need considerable dedicated capacity. The shared pose region remains part of the original pose allocation.

Each readback slot starts at one 64 KiB page or the stream limit if smaller. Once its counter fence completes, the CPU can safely replace that slot's buffer before recording the payload copy. A burst grows the buffer to the measured size plus 25% headroom, rounded to pages and capped at the stream limit. After 16 consecutive uses at half capacity or below that need fewer pages, it shrinks to the largest page count in that window. The CPU sort vectors release excess capacity after 64 frames at or below one quarter occupancy. No event replay is needed.

## Official runtime comparison

Each row compares the full ordered notification stream against the repository's Spine 3.8 C++ listener every frame, including event object identity, track, entry, animation and final clear. It also checks queue clocks and world matrices. The first five rows exercise every event-bearing clip in the embedded JSON files. Alien uses compute-only playback. Short runs deliberately clear queued and interrupted entries before completion. Repeated time zero and exact footstep key times are included.

| Rig and queue | Frames | Start | Interrupt | End | Complete | Dispose | Event |
|---|---:|---:|---:|---:|---:|---:|---:|
| spineboy-ess/run | 301 | 1 | 0 | 1 | 6 | 1 | 13 |
| spineboy-pro/walk | 301 | 1 | 0 | 1 | 5 | 1 | 12 |
| spineboy-pro/run | 301 | 1 | 0 | 1 | 6 | 1 | 13 |
| spineboy-pro/jump:0:0:1:once | 301 | 1 | 0 | 1 | 1 | 1 | 1 |
| alien-pro/death | 301 | 1 | 0 | 1 | 2 | 1 | 2 |
| spineboy-ess/run,idle:.25:.6 | 301 | 2 | 1 | 2 | 3 | 2 | 1 |
| spineboy-ess/run::::::1,idle:.25:.6 | 301 | 2 | 1 | 2 | 3 | 2 | 3 |
| spineboy-pro/walk,run:.45:.35,jump:.12:.5:1:set,walk:.13:.4:1:set | 301 | 4 | 3 | 4 | 4 | 4 | 13 |
| spineboy-ess/walk//run:.2:0:.35:add | 301 | 2 | 0 | 2 | 11 | 2 | 12 |
| spineboy-pro/walk/aim | 301 | 2 | 0 | 2 | 306 | 2 | 12 |
| spineboy-ess/run,jump:.5:0,idle:8:.2 | 301 | 2 | 1 | 2 | 3 | 3 | 2 |
| spineboy-ess/run,walk:1:.2,hit:2:.4 | 12 | 1 | 0 | 1 | 0 | 3 | 1 |
| spineboy-ess/walk,run:.25:.3/run,idle:.25:.35:1:set | 301 | 4 | 2 | 4 | 7 | 4 | 13 |
| spineboy-pro/walk,run:.1:.6,jump:.05:.5:1:set,idle:2:.3 | 14 | 3 | 2 | 3 | 0 | 4 | 2 |
| spineboy-ess/run:0:0:1:once:0 | 301 | 1 | 0 | 1 | 0 | 1 | 1 |
| spineboy-pro/run:0:0:1::2/idle,walk:.2:.4 | 301 | 3 | 1 | 3 | 17 | 3 | 38 |
| spineboy-ess/run::::::.5,walk:.25:.4 | 301 | 2 | 1 | 2 | 5 | 2 | 2 |
| spineboy-ess/run (forced 32-bit fallback) | 301 | 1 | 0 | 1 | 6 | 1 | 13 |
| spineboy-ess/run on 12 tracks (8-bit) | 301 | 12 | 0 | 12 | 72 | 12 | 156 |
| spineboy-ess/alternating run and idle on 46 tracks (16-bit) | 301 | 46 | 0 | 46 | 184 | 46 | 299 |

All 20 single-instance comparisons passed with same-frame callbacks. The single-entry run uses 4-bit fields by default. Forcing 32-bit fields exercises the fallback without constructing a queue of tens of thousands of entries.

A further test uses 1,025 instances of Spineboy ESS with two run tracks. It replays all 41 speed groups on the official CPU runtime and compares every GPU message in order across 121 frames plus clear. The test passed and verified exactly 78,488 bytes including the counters. This covers multiple workgroups, both radix passes, empty frames, simultaneous events and final drain.

The same listener comparison also covers 5,003 two-track instances with a second burst after shrink and 10,000 single-track instances with a maximum readback size between one and two pages. The latter verifies that all four slots return to one page after the burst.

The 50,000 and 100,000 instance cases run 2,144 frames plus clear, matching the full warmup and measured duration of the uncapped CPU benchmark. Each frame expands the 41 official CPU listener streams in instance order and checks every notification before advancing. Both passed, with 27,187,940 and 54,369,448 useful bytes respectively, including counters.

Two additional burst tests use 20,003 instances, 115 frames per record width, repeated starts, clears, quiet frames and another burst after shrink. They compare every callback with the official Spineboy ESS run listener and verify transfer lengths, order and resizing. Four-byte records used the spill region in five frames. Eight-byte records used it in four frames. Both passed. Run these two alone with `--event-burst-check`.

## Event overhead on Radeon RX 9070

Release, D3D12, 1920 x 1080, Spineboy ESS run, one queue entry and 41 playback speeds. All instances render offscreen. The standalone event benchmarks run a preliminary pair followed by off/on, on/off, off/on. Each run includes 96 warmup and 512 measured frames at a simulated 60 Hz, one animation update per frame. The listener adds instance ID, type and event integer to a checksum. The timed interval excludes startup, presentation, final clear and application work such as playing audio.

Use `--event-bench-fixed-output` for two fixed GPU buffers with dynamic readback and `--event-bench` for dynamic GPU output and readback. The older four fixed pairs remain available via `--event-bench-fixed`. Both modes use the same executable and asynchronous sparse copies. The synchronous sparse path remains available via `--event-bench-sync`. Both asynchronous benchmarks pipeline event-off and event-on submissions. Normal playback without events retains its synchronous behavior.

Each time is the median of three run means in milliseconds per frame. GPU time spans animation through draw. The Direct-only same-frame interval includes the gap while the CPU handles the counter. In Copy mode the Direct GPU span excludes concurrent Copy engine time. Wall time includes both queues. The deferred interval adds the separately timed payload copy. Wall time includes recording, synchronization, counter inspection, resizing during timed frames, CPU delivery, timestamp readback and final drain. It measures throughput. Dispatch covers payload mapping, sorting and listener calls and can overlap GPU work. Added wall time is the on/off difference within each mode.

| Instances | Packed bytes/frame | Sparse mean bytes/frame | Keyed / 512 frames | Complete / 512 frames | Callback checksum |
|---:|---:|---:|---:|---:|---:|
| 10,000 | 40,000 | 2,507.625 | 213,154 | 107,310 | 6,998,037,836 |
| 50,000 | 200,000 | 12,522.586 | 1,065,810 | 536,569 | 174,786,359,617 |
| 100,000 | 400,000 | 25,042.063 | 2,131,703 | 1,073,169 | 699,109,326,538 |

The standalone checksum includes preliminary runs, warmup and clear. Paired comparisons reset the checksum for each run and verify all enabled modes match. The benchmark checks timed key and completion counts. It also verifies event copy lengths against the number of encoded notifications. These sizes include counters and exclude timestamps. They describe requested D3D12 copy bytes, independent of bus transaction granularity.

The native foreground check detected 10,000, 49,755 and 89,741 cells. The densest grid has about 5 by 4 pixels per cell. Every cell passed the separate magnified check. Event detection runs for every instance independently of pixel coverage.

## Callback latency

The timer starts immediately before ExecuteCommandLists for the source animation. First and last bracket CPU delivery from immediately before the first notification to immediately after the final listener returns. Each nonempty frame contributes one sample. Blank frames, warmup and the explicit exit clear are excluded. Frame lag counts subsequent animation submissions before delivery. Both policies use the same sparse readback, dynamic capacity and checksum listener. Every compared pair matched in callback checksum. Times are in milliseconds.

### Fence and counter readback optimization

Fence waits use reusable auto-reset Win32 events after a short bounded polling window. Direct and Copy queue fences have separate wait handles, so a blocking wait no longer uses a null event handle. The four-byte counter is read from the persistent mapping before any payload copy is scheduled. A small prefix is delivered inline when it contains the complete stream. This preserves same-frame callbacks while avoiding a second Copy queue submission for quiet or small event batches.

Mode 4 enables prefix delivery at every population. Its budget starts near one record per eight instances, rounded to a 256-byte boundary including the header, capped by one page and both buffers. After four empty uses of a slot the budget falls to 64 bytes. Mode 3 retains the four-byte header and exact payload transfer for comparison.

A partial batch may coincide with the sixteenth low-demand use of a slot. In a 50,000-instance reproduction, shrinking replaced the allocation containing the first 25,084 bytes of a 29,268-byte batch. Skipping those 6,271 records in the replacement left the start of the stream uninitialized. Both growth and shrink now invalidate the skip length. The Copy queue then fetches the full valid payload, charging the discarded prefix to extra bytes. Complete inline batches still shrink after delivery.

### Paired prefix measurements on RX 9070

Release at 1920 x 1080, offscreen Spineboy ESS run with 41 playback speeds. Each column uses the median of the per-run statistics. The uncapped test (`--event-cpu`) rotates modes 0, 3 and 4 over three rounds of 2,048 measured frames each after 96 warmup frames. Wall time includes the final drain. GPU span comes from Direct timestamps. Wait measures elapsed fence time, including blocked time. CPU is process kernel plus user time per frame from GetProcessTimes. Machine usage divides process CPU time by elapsed time and 28 logical processors. CPU accounting is coarse and individual runs vary. Use the paired rows for comparison as system load and clock speeds vary between sessions.

| Instances | Policy | Wall ms | GPU ms | Wait ms | CPU ms | Machine % | Last P50/P95/P99 ms | Copy bytes/frame |
|---:|---|---:|---:|---:|---:|---:|---|---:|
| 10,000 | Copy | 1.126 | 0.250 | 1.011 | 0.214 | 0.677 | 0.822/2.612/3.971 | 2,503 |
| 10,000 | Prefix | 0.899 | 0.255 | 0.803 | 0.107 | 0.455 | 0.762/1.906/2.549 | 5,222 |
| 50,000 | Copy | 1.499 | 0.733 | 1.306 | 0.198 | 0.563 | 1.330/2.867/4.209 | 12,501 |
| 50,000 | Prefix | 1.207 | 0.720 | 1.050 | 0.145 | 0.429 | 0.972/2.469/3.046 | 25,664 |
| 100,000 | Copy | 1.898 | 1.196 | 1.484 | 0.298 | 0.560 | 1.674/3.649/5.997 | 24,999 |
| 100,000 | Prefix | 1.597 | 1.071 | 1.220 | 0.221 | 0.460 | 1.257/2.709/4.944 | 52,136 |

Mode 0 wall times were 0.327, 0.490 and 0.859 ms respectively. All three populations dispatched 1,609 of 1,733 nonempty batches inline per run. Prefix padding and replacement copies roughly doubled requested bytes but reduced Copy queue submissions to 124. All three paired rounds matched checksums of 6,853,001,855, 171,158,368,701 and 684,598,342,370 respectively.

At 60 Hz (`--event-cpu-60`), two rounds reverse the policy order. Each run has 360 timed frames and 325 nonempty batches. Prefix delivery handled 312 inline. Both policies delivered all measured batches in the source frame within 16.67 ms.

| Instances | Policy | CPU ms/frame | Machine % | Last P50/P95/P99 ms |
|---:|---|---:|---:|---|
| 10,000 | Copy | 0.282 | 0.061 | 1.938/4.285/4.938 |
| 10,000 | Prefix | 0.195 | 0.042 | 0.997/2.467/2.763 |
| 50,000 | Copy | 0.217 | 0.047 | 2.448/3.694/4.998 |
| 50,000 | Prefix | 0.130 | 0.028 | 1.164/2.484/2.898 |
| 100,000 | Copy | 0.456 | 0.098 | 2.430/4.793/5.510 |
| 100,000 | Prefix | 0.282 | 0.061 | 1.856/2.852/4.740 |

### Earlier uncapped throughput

Run `--event-latency` for a same-process comparison. Three rounds rotate event-off (0), deferred Direct (1), same-frame Direct (2), same-frame Copy (3) and prefix (4). The historical tables below predate mode 4. Each measured run uses 512 frames after 96 warmup frames. The 451 nonempty frames per enabled run include the tail drain. Copy mode checks one Copy submission per nonempty frame. Each entry is the median of three per-run statistics. Wall, GPU span and dispatch are means per frame. Compare wall times for throughput.

| Instances | Policy | Wall | GPU span | Dispatch | Frame lag | First P50 | Last P50 | Last P95 | Last P99 |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 10,000 | Off | 0.14144 | 0.12940 | 0.00000 | - | - | - | - | - |
| 10,000 | Deferred | 0.15172 | 0.13638 | 0.00777 | 3.00000 | 0.57800 | 0.58360 | 0.67520 | 0.77260 |
| 10,000 | Direct | 0.22134 | 0.20817 | 0.00777 | 0.00000 | 0.19780 | 0.20360 | 0.30540 | 0.42690 |
| 10,000 | Copy | 0.19335 | 0.14481 | 0.00756 | 0.00000 | 0.17310 | 0.17920 | 0.25550 | 0.30950 |
| 50,000 | Off | 0.46670 | 0.45287 | 0.00000 | - | - | - | - | - |
| 50,000 | Deferred | 0.47090 | 0.45603 | 0.03567 | 3.00000 | 1.83560 | 1.86470 | 1.97680 | 2.03950 |
| 50,000 | Direct | 0.54109 | 0.53038 | 0.03527 | 0.00000 | 0.50060 | 0.52920 | 0.69120 | 0.83920 |
| 50,000 | Copy | 0.47994 | 0.46211 | 0.03465 | 0.00000 | 0.44160 | 0.46820 | 0.63070 | 0.78520 |
| 100,000 | Off | 0.86821 | 0.85224 | 0.00000 | - | - | - | - | - |
| 100,000 | Deferred | 0.87039 | 0.85054 | 0.07147 | 3.00000 | 3.39890 | 3.45050 | 3.65610 | 3.80030 |
| 100,000 | Direct | 0.95052 | 0.93946 | 0.07143 | 0.00000 | 0.87560 | 0.93400 | 1.15410 | 1.67910 |
| 100,000 | Copy | 0.88287 | 0.86112 | 0.06982 | 0.00000 | 0.81280 | 0.86790 | 1.07110 | 1.45150 |

### Earlier playback paced at 60 Hz

Run `--event-latency-60` for 180 frames per policy after 96 warmup frames. A high-resolution waitable timer schedules submission deadlines. Each policy has 168 event batches, including final drain. This is offscreen time without presentation. The last column counts batches whose last listener returned more than one nominal period after submission.

| Instances | Policy | Frame lag P50 | First P50 | Last P50 | Last P95 | Last P99 | Last max | Over 16.67 ms |
|---:|---|---:|---:|---:|---:|---:|---:|---:|
| 10,000 | Deferred | 3 | 50.0390 | 50.0467 | 50.4549 | 50.9368 | 56.4393 | 167/168 |
| 10,000 | Direct | 0 | 0.4122 | 0.4183 | 0.8613 | 1.7761 | 5.8936 | 0/168 |
| 10,000 | Copy | 0 | 0.4135 | 0.4196 | 0.6186 | 0.7619 | 0.9412 | 0/168 |
| 50,000 | Deferred | 3 | 50.0281 | 50.0632 | 50.6123 | 56.1911 | 59.4214 | 167/168 |
| 50,000 | Direct | 0 | 0.5892 | 0.6158 | 0.6920 | 0.7910 | 1.0409 | 0/168 |
| 50,000 | Copy | 0 | 0.6056 | 0.6331 | 0.7040 | 0.7323 | 0.7797 | 0/168 |
| 100,000 | Deferred | 3 | 50.0435 | 50.0999 | 50.9273 | 51.2585 | 51.4753 | 167/168 |
| 100,000 | Direct | 0 | 0.7280 | 0.7787 | 0.8586 | 0.9002 | 0.9165 | 0/168 |
| 100,000 | Copy | 0 | 0.7277 | 0.7726 | 0.9085 | 1.7338 | 3.1622 | 0/168 |

At 100,000 instances, Copy took 0.88287 ms per frame uncapped, versus 0.95052 ms for same-frame Direct and 0.87039 ms for deferred delivery. This retains 98.6% of deferred throughput. At 50,000 and 10,000 the corresponding figures are 98.1% and 78.5%. These ratios use deferred time divided by Copy time. Short draws leave less time to hide transfer and synchronization costs.

In the paced run the two same-frame modes had similar median latency. Copy had a higher P99 at 100,000 instances. All 504 Copy batches completed before the next animation submission and within 16.67 ms in this test. Scheduling stalls can still exceed that wall-clock budget. Listener work remains on the submitting thread, so expensive application callbacks add directly to CPU time.
