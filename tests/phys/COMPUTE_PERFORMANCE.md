# Snake compute performance and validation

CPU retains an independent double lap distance for each snake and uploads local head poses for every motion substep. Compute assigns one thread to each snake, preserving the original sequential substeps and head-to-tail joint solver. Body poses stay in a part-major structured UAV. The vertex shader directly reads the poses for tail-to-head sprites and attachment markers.

Frame updates, drawing and benchmark frames perform no body-state readback. Reset and body-count changes use bounded warm-up dispatches of at most 32 movement substeps. Scale/angle edits first repose the chain in place before advancing. Explicit Fit view operations, including track-count changes, read back bounds once. Interactive initialization failures log the cause and fall back to CPU; benchmarks and GPU validation fail explicitly. --snake-backend cpu preserves the reference solver and renderer.

Hardware: Intel Core i7-14700K / AMD Radeon RX 9070; MSVC Release. There are 60 sequential isolated processes: three CPU and three GPU runs for each of ten configurations. Each run uses 60 warm-up and 180 measured frames, fixed simulation dt=1/60, the same camera, 1280x800, SDR and VSync off. Run order alternates. All 60 runs returned 180 complete GPU query samples, with zero skipped/disjoint samples.

Reproduction from the repository root (invisible desktops only):

```powershell
cmake --build build/phys --config Release --target examples_phys --parallel 4
python tests/phys/benchmark_compute.py --frames 180 --repetitions 3
python tests/phys/run_silent.py --log build/phys/compute-smoke.log --timeout 120 -- --snake-gpu-smoke --sdr
python tests/phys/run_silent.py --log build/phys/compute-ui.log --timeout 120 -- --snake-smoke --sdr
```

For 1000 snakes with 100 bodies (plus head/tail), speed 600 and snake scale .15, median frame time falls from 29.029 to 2.959 ms without markers (9.81x), and from 96.199 to 4.149 ms with markers (23.19x). Reference CPU solve is about 25.1 ms; GPU-path CPU preparation/submission is about .126 ms and actual GPU compute is .224 ms. Submission time and GPU execution are measured separately. The fixed track outlines still cost about 2.6 ms to submit on the CPU and dominate the optimized scene without markers.

Float GPU poses are not bitwise identical to the CPU double solver. Correctness assertions require head error <= .001 world pixel, attachment gap <= .005 world pixel, and angle tolerance .0002 rad. Normal-angle body drift must stay below one source sprite pixel multiplied by snake scale. Extreme antipodal limits check finiteness, attachment and angular constraints, because circular endpoint selection is sensitive to rounding. The stress case's maximum observed body error is .055952 world pixel; the full scenario set's maximum is .709565 at scale 1.5. Maximum observed attachment gap is .000283. Offscreen CPU/GPU drawing from identical poses produces zero different pixels with markers off and on. Independent CPU motion validation passes 2,594,647 checks. The GPU solver suite passes 500,757 checks, and real GPU scene controls pass 1,246,322 checks, including moving edits, pause, 0/100 bodies, reset, 1/3/1000/2/1000 track reflow, actual-body Fit view and offscreen rendering at camera zoom .05. The existing CPU/UI regression suite passes 13,820 checks. All tests run on invisible private desktops with timeouts and cleanup.

Raw per-run means/p50/p95, GPU drawing intervals, adapter details and exact commands are in build/phys/compute-benchmark/results.json. Application and desktop-isolation logs are beside it. GPU timestamps are retired asynchronously; only the final drain waits. The GPU drawing interval includes command-submission gaps. Frame time includes Present and the remaining loop work. Initialization and shader compilation are excluded. Results describe this hardware and configuration.

# Snake compute benchmark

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
