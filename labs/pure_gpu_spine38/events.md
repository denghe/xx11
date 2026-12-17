# GPU AnimationState events

Select `Events: run` on Spineboy ESS or `Events: walk > run > jump` on Spineboy Pro. The title counts keyed events across instances. Select the benchmark button to time the same event path. Other presets keep their original performance profile.

Use the Release executable from [the build instructions](README.md). These commands run on a private desktop.

```powershell
python tests/phys/run_silent.py --exe $exe --timeout 180 --log build/sp38/event-check.log -- --event-check
python tests/phys/run_silent.py --exe $exe --timeout 240 --log build/sp38/event-bench.log -- --event-bench
python tests/phys/run_silent.py --exe $exe --timeout 120 --log build/sp38/events.log -- --model spineboy-ess --queue "run::::::1,idle:.25:.6" --events --count 1 --batches 60
```

## Callbacks

Use `--events` with an original clip or a queue. The CLI logs instance zero and dispatches every instance. The original fixed playlists use a separate snapshot evaluator. Express those combinations as queues for callbacks. The optional seventh entry field is the outgoing event threshold in [0, 1], default 0. A positive-duration fade emits outgoing keys while its mix fraction is strictly below this value. Completion follows the vendored 3.8 loop-seam comparison, including its behavior for zero duration and large steps.

Call `gpu.enableEvents(model)` after validation and before playback. Set `gpu.events.entries[index]` and/or `gpu.events.state` to functions accepting `const Notification &`. The index is the zero-based entry in the flattened queue. Each message carries the instance, track, entry, animation, event type and optional original Spine event. The event exposes time, name, integer, float, string and audio metadata. These pointers belong to the model. Copy any values needed beyond its lifetime.

The compute shader writes ordered codes into a bounded slice per instance. A separate shader variant avoids event writes and readback when disabled. The host checks slice bounds, resolves codes against the model and runs the entry listener before the state listener. End also delivers Dispose. A pending entry removed without starting receives only Dispose. Each submission drains synchronously in instance order after its fence. Use one frame per submission. The callbacks are post-frame notifications. Defer mutations to a later update and avoid recursive submission from a listener. Preview and benchmark runs explicitly clear tracks at exit. The lab does not play audio or implement a general callback-driven queue editor.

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

## Event overhead on Radeon RX 9070

Release, D3D12, 1920 x 1080, Spineboy ESS run, one queue entry and 41 playback speeds. Each iteration renders all instances offscreen. Both variants use one submission and fence wait per frame. After a preliminary run of each variant the six runs alternate off/on, on/off, off/on. Each includes 96 warmup and 512 measured frames at a simulated 60 Hz. The listener adds instance ID, type and event integer to a checksum. The numbers exclude application work such as playing a sound, presentation, startup and final clear.

Typical time is the median of three per-run frame medians, in milliseconds. GPU time includes animation, event writes, copy and draw. Wall time covers recording through synchronization, CPU delivery and timestamp readback. Dispatch is the median of three run means for mapping, scanning, listener calls and unmapping. It is already included in wall time.

| Instances | GPU off | GPU on | Wall off | Wall on | Added wall | Dispatch | Keyed / 512 frames | Complete / 512 frames |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 10,000 | 0.1311 | 0.1391 | 0.1903 | 0.2154 | 0.0251 | 0.0141 | 213,154 | 107,310 |
| 50,000 | 0.4607 | 0.5250 | 0.5223 | 0.6665 | 0.1442 | 0.0679 | 1,065,810 | 536,569 |
| 100,000 | 0.8506 | 0.9889 | 0.9227 | 1.2103 | 0.2876 | 0.1319 | 2,131,703 | 1,073,169 |

Run means are more sensitive to scheduling spikes. The next table gives the median of three run means. A separate CPU count using the original two footstep times and all 41 speed groups matched every timed run with events enabled. Each instance reads back five 32-bit words per frame in this workload. Longer queues use larger slices.

| Instances | GPU off | GPU on | Wall off | Wall on |
|---|---:|---:|---:|---:|
| 10,000 | 0.1310 | 0.1579 | 0.2051 | 0.2585 |
| 50,000 | 0.4607 | 0.5317 | 0.5376 | 0.7113 |
| 100,000 | 0.8681 | 1.0135 | 1.0008 | 1.3049 |

The native foreground check detected 10,000, 49,755 and 89,741 cells respectively. At the densest grid a cell spans about 5 by 4 pixels. All cells passed the separate magnified check. Event detection runs for every instance independently of pixel coverage.
