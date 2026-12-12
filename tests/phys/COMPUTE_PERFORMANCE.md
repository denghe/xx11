# Snake compute performance and validation

CPU retains an independent double lap distance for each snake and uploads local head poses for every motion substep. Compute assigns one thread to each snake, preserving the original sequential substeps and head-to-tail joint solver. Body poses stay in a part-major structured UAV. The vertex shader directly reads the poses for tail-to-head sprites and attachment markers.

The GPU renderer also draws all track outlines in one instanced draw. The shared path's 240 local edges, including the closing edge, are uploaded once to an immutable structured buffer. Each track instance reads its center from the existing snake descriptors; the vertex shader applies the camera and the repeating eight-color palette while preserving one screen-pixel line width. This replaces 240,000 CPU Quad submissions per frame at 1000 tracks. Outlines precede sprites and markers, and retain the stage scissor. The CPU backend keeps its independent Quad reference.

Frame updates, drawing and benchmark frames perform no body-state readback. Reset and body-count changes use bounded warm-up dispatches of at most 32 movement substeps. Scale/angle edits first repose the chain in place before advancing. Explicit Fit view operations, including track-count changes, read back bounds once. Interactive initialization failures log the cause and fall back to CPU; benchmarks and GPU validation fail explicitly. --snake-backend cpu preserves the reference solver and renderer.

## Current attachment marker optimization

Attachment circles and dots now read 17 × 4 precomputed float4 corners from an immutable buffer in the existing vertex shader. Indexed quads share their two diagonal corners, reducing vertex transformations from six to four per quad: 10.506 million to 7.004 million marker vertices per frame in the stress case. Circles retain 16 edges, dots and head angle arcs retain their geometry, line widths and painter order, and all markers still use one draw call.

Hardware is Intel Core i7-14700K / AMD Radeon RX 9070, MSVC Release. Both variants use the GPU backend, 1000 snakes with 100 bodies plus head/tail, speed 600 and snake scale .15. The 12 runs use three repetitions per variant and marker setting, alternating before/after order, 60 warm-up and 180 measured frames, fixed dt=1/60, the same camera, 1280x800, SDR and VSync off. All execute sequentially on invisible Win32 desktops and return complete query samples with zero skipped/disjoint queries. The following values are medians across repetitions of each run's p50, in milliseconds.

| Markers | GPU draw before | GPU draw after | GPU draw reduction | Frame before | Frame after | Frame reduction |
|:---:|---:|---:|---:|---:|---:|---:|
| off (control) | 0.268500 | 0.267680 | 0.31% | 0.537700 | 0.538300 | -0.11% |
| on | 1.434600 | 1.052240 | 26.65% | 1.751200 | 1.346200 | 23.13% |

With markers enabled, frame speedup is 1.30×; CPU scene submission remains approximately .022 ms and GPU compute approximately .223 ms. The preserved baseline build/phys/Release/examples_phys_before_markers.exe has SHA-256 086ba146005cacadf30149a5c6b97f38a80925efdb6c6d47cf1213f8d47b9009. The latest measured optimized examples_phys.exe has SHA-256 21db1a054abd4dcaf28224712719af6febf061db3c42b006ae3238ea87840ad3. Full mean/p50/p95, hashes, commands and application/isolation logs are in build/phys/marker-benchmark/results.json and results.md.

Reproduction from the repository root, using the preserved baseline beside the shared res directory:

```powershell
cmake --build build/phys --config Release --target examples_phys --parallel 4
python tests/phys/benchmark_outlines.py --before-exe build/phys/Release/examples_phys_before_markers.exe --output build/phys/marker-benchmark --title 'Snake attachment marker benchmark' --frames 180 --repetitions 3
python tests/phys/run_silent.py --log build/phys/marker-gpu-smoke.log --timeout 120 -- --snake-gpu-smoke --sdr
python tests/phys/run_silent.py --log build/phys/marker-ui-smoke.log --timeout 120 -- --snake-smoke --sdr
```

## Earlier instanced outline comparison

The following comparison predates the marker optimization above.

Hardware: Intel Core i7-14700K / AMD Radeon RX 9070; MSVC Release. The outline comparison uses both executables' GPU backend: 1000 snakes, 100 bodies plus head/tail, speed 600 and snake scale .15, with attachment markers off/on. There are 12 sequential isolated processes, three repetitions per variant and marker setting, with alternating before/after order. Each run uses 60 warm-up and 180 measured frames, fixed dt=1/60, the same camera, 1280x800, SDR and VSync off. All runs returned 180 complete GPU query samples and 179 frame intervals, with zero skipped/disjoint queries.

Values below are the median across repetitions of each run's p50, in milliseconds. CPU draw covers complete scene submission; frame time includes Present and the remaining loop work.

| Markers | CPU draw before | CPU draw after | Submission reduction | Frame before | Frame after | Frame speedup |
|:---:|---:|---:|---:|---:|---:|---:|
| off | 2.615500 | 0.020350 | 99.22% | 2.952000 | 0.531900 | 5.55× |
| on | 3.907450 | 0.023450 | 99.40% | 4.295900 | 1.707500 | 2.52× |

Actual GPU compute was approximately .222 ms. GPU drawing intervals fell from .360795 to .261400 ms without markers, and from 1.570875 to 1.424580 ms with markers; these elapsed intervals include command-submission gaps. The preserved baseline is build/phys/Release/examples_phys_before_outlines.exe, SHA-256 4c12c28f31e514aae0c90483ac3c00ade2ab984ffccc3331b7cf1aca0a9ee33c. The optimized EXE measured in this earlier comparison had SHA-256 086ba146005cacadf30149a5c6b97f38a80925efdb6c6d47cf1213f8d47b9009, now preserved as the marker baseline above.

Reproduction from the repository root (invisible desktops only):

```powershell
cmake --build build/phys --config Release --target examples_phys --parallel 4
python tests/phys/benchmark_outlines.py --before-exe build/phys/Release/examples_phys_before_outlines.exe --frames 180 --repetitions 3
python tests/phys/run_silent.py --log build/phys/outline-gpu-smoke.log --timeout 120 -- --snake-gpu-smoke --sdr
python tests/phys/run_silent.py --log build/phys/outline-ui-smoke.log --timeout 120 -- --snake-smoke --sdr
```

The baseline EXE must be preserved from the preceding implementation before rebuilding; both EXEs share the adjacent res directory. Raw means/p50/p95, executable hashes, exact commands and isolation logs are in build/phys/outline-benchmark/results.json and results.md. benchmark_outlines.py compares GPU before/after; benchmark_compute.py instead compares CPU and GPU backends.

## Correctness and measurement

Float GPU poses are not bitwise identical to the CPU double solver. Correctness assertions require head error <= .001 world pixel, attachment gap <= .005 world pixel, and angle tolerance .0002 rad. Normal-angle body drift must stay below one source sprite pixel multiplied by snake scale. Extreme antipodal limits check finiteness, attachment and angular constraints, because circular endpoint selection is sensitive to rounding. The stress case's maximum observed body error is .055952 world pixel; the full scenario set's maximum is .709565 at scale 1.5. Maximum observed attachment gap is .000283. Offscreen CPU/GPU drawing from identical poses produces zero different pixels with markers off and on. Independent CPU motion validation passes 2,594,647 checks. The GPU solver suite passes 500,757 checks, and real GPU scene controls pass 1,246,322 checks, including moving edits, pause, 0/100 bodies, reset, 1/3/1000/2/1000 track reflow, actual-body Fit view and offscreen rendering at camera zoom .05. The existing CPU/UI regression suite passes 13,820 checks. All tests run on invisible private desktops with timeouts and cleanup.

The latest validation compares four marker image pairs at camera scales .05, .15, .9 and 4, fourteen outline image pairs covering one instance, 1000 tracks, translated views, palette wrap and count grow/shrink/regrow, and the two original sprite/marker pairs. All twenty offscreen CPU-reference/GPU pairs have zero differing pixels and zero mean channel error; scissor checks also report zero outside pixels. Draw-count assertions retain one outline draw and one optional marker draw, including the single-instance indexed path. The GPU solver (500,757 checks), GPU controls (1,246,322 checks) and CPU/UI suite (13,820 checks) were rerun successfully after the marker change. Logs are build/phys/marker-gpu-smoke.log and marker-ui-smoke.log.

GPU timestamps retire asynchronously; only the final drain waits. Initialization and shader compilation are excluded. Results describe this hardware and configuration.

# Historical CPU versus GPU compute benchmark

The following report predates instanced outlines. It compares CPU and GPU backends across ten configurations, with three runs per backend (60 isolated processes); all returned complete timestamp samples with zero skipped/disjoint queries. For the stress case, GPU frame p50 was 2.959 ms without markers and 4.149 ms with markers. Both backends still submitted track outlines on the CPU then. Raw results remain in build/phys/compute-benchmark/results.json; reproduce the backend comparison with python tests/phys/benchmark_compute.py --frames 180 --repetitions 3, which now measures the current implementation.

UTC: 2026-12-12T22:30:19.256015+00:00. GPU: AMD Radeon RX 9070.

180 measured frames after 60 warmup frames, 3 repetitions per backend, fixed simulation dt = 1/60 s. 1280 × 800, SDR, vsync off, one process at a time on an invisible Win32 desktop.

Values below are medians across runs of each run's frame median, in milliseconds. CPU solve includes head preparation, uploads and dispatch submission; CPU draw includes scene draw submission. GPU solve is timestamped immediately around compute. GPU draw includes GPU elapsed time and any command-submission gaps between solve and scene completion. Frame time includes Present and the rest of the loop, with the final frame excluded because its following Present is outside measurement. Timestamp queries are retired asynchronously; only the final drain waits. No body-state readback occurs in measured frames.

| Bodies | Speed | Scale | Markers | CPU solve | GPU CPU solve | GPU compute | CPU draw submit | GPU draw submit | CPU frame | GPU frame | Frame speedup |
|---:|---:|---:|:---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 5 | 160 | 0.55 | off | 0.344 | 0.050 | 0.006 | 2.357 | 2.358 | 2.893 | 2.585 | 1.12× |
| 5 | 600 | 0.55 | off | 0.667 | 0.074 | 0.009 | 2.420 | 2.379 | 3.303 | 2.659 | 1.24× |
| 5 | 600 | 0.15 | off | 1.571 | 0.127 | 0.016 | 2.381 | 2.347 | 4.178 | 2.682 | 1.56× |
| 25 | 160 | 0.55 | off | 1.309 | 0.052 | 0.014 | 2.588 | 2.400 | 4.111 | 2.655 | 1.55× |
| 25 | 600 | 0.55 | off | 2.602 | 0.069 | 0.026 | 2.648 | 2.357 | 5.461 | 2.607 | 2.09× |
| 25 | 600 | 0.15 | off | 6.409 | 0.126 | 0.060 | 2.624 | 2.391 | 9.248 | 2.724 | 3.40× |
| 100 | 160 | 0.55 | off | 4.954 | 0.053 | 0.051 | 3.468 | 2.600 | 8.664 | 2.831 | 3.06× |
| 100 | 600 | 0.55 | off | 9.976 | 0.072 | 0.094 | 3.527 | 2.669 | 13.761 | 2.945 | 4.67× |
| 100 | 600 | 0.15 | off | 25.126 | 0.126 | 0.224 | 3.670 | 2.633 | 29.029 | 2.959 | 9.81× |
| 100 | 600 | 0.15 | on | 24.802 | 0.126 | 0.224 | 70.952 | 3.812 | 96.199 | 4.149 | 23.19× |

Full means, p50 and p95 values, query counts, exact commands, executable paths and isolation logs are recorded in the adjacent JSON file and log directory.
