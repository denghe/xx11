# GPU Spine 3.8 walk benchmark

This standalone D3D12 lab uses the repository's spine-runtimes-cpp-38 and the [official Spineboy and Raptor exports](https://github.com/EsotericSoftware/spine-runtimes/tree/8b4844bd4b193ba9e54487ed397a777993cbad56/examples). The build embeds the JSON, atlas and PNG from `resources/` and the shader from `spine.hlsl` as Windows RCDATA. Rebuild after editing these files. See the upstream [Spine Runtimes license](https://github.com/EsotericSoftware/spine-runtimes/blob/3.8/LICENSE) and applicable example asset terms before redistribution.

## Build and run from the repository root

Use Windows, CMake 4+, MSVC and a D3D12 hardware adapter. The executable can run without external Spine assets or shader files. The root build also discovers this target with XX_BUILD_LABS enabled.

```powershell
cmake -S labs/pure_gpu_spine38 -B build/sp38 -A x64
cmake --build build/sp38 --config Release --target labs_pure_gpu_spine38
$exe = 'build/sp38/Release/labs_pure_gpu_spine38.exe'
python tests/phys/run_silent.py --exe $exe --timeout 60 --log build/sp38/bench.log -- --count 10000 --batches 512 --png "$PWD\build\sp38\crowd.png"
python tests/phys/run_silent.py --exe $exe --timeout 60 --log build/sp38/single.log -- --count 10000 --batch-size 1 --batches 4096
python tests/phys/run_silent.py --exe $exe --timeout 60 --log build/sp38/uhd.log -- --count 10000 --width 3840 --height 2160 --batches 512
python tests/phys/run_silent.py --exe $exe --timeout 30 --log build/sp38/detail.log -- --count 6 --width 960 --height 540 --png "$PWD\build\sp38\detail.png" --preview-seconds 3
```

Run without arguments in CLion to open the main menu. The initial selection is Spineboy ESS with 100,000 characters at 1920 x 1080. Select a model, a population and a render resolution. Preview starts immediately and scales the window to fit the desktop. Scroll to zoom around the pointer (0.25x to 256x) and drag with the right mouse button to pan. Escape or closing the preview restores the menu with the previous selection.

The benchmark button runs validation, 96 warmup frames and 512 individual submissions on a worker thread. The menu shows GPU animation, draw and total time plus offscreen throughput. Existing command-line workloads bypass the menu. Use a positive `--preview-seconds` value for a timed preview.

The isolated menu check exercises all four choices, repeated preview creation and a benchmark. It writes `menu-smoke.png` and `menu-result.png` beside the executable when using this launcher.

```powershell
python tests/phys/run_silent.py --exe $exe --timeout 60 --log build/sp38/menu.log -- --menu-smoke
```

Both preview modes use a zero sync interval and allow windowed tearing when supported by DXGI. The title reports successful Present calls per second over each half-second interval. The display may show fewer frames.

The preview uses wall time and a flip swap chain after the offscreen benchmark. A private desktop may report DXGI_STATUS_OCCLUDED for every Present. The log counts those calls separately. They cannot establish visible display FPS.

## Pro workloads

Select a model with `--model`. The default remains `spineboy-ess`. Each run draws a single model, atlas and skin. All instances execute the walk clip with per-instance phase and speed. The render path uses one compute dispatch and one indexed instanced draw, without pose baking, culling or LOD.

| Model | Bones | Meshes | Weighted meshes | Vertices | Triangles | Single / paired IK | Active transform constraints |
|---|---:|---:|---:|---:|---:|---:|---:|
| spineboy-ess | 18 | 0 | 0 | 72 | 36 | 0 / 0 | 0 |
| spineboy-pro | 64 | 8 | 4 | 274 | 339 | 4 / 2 | 0 |
| spineboy-aim | 64 | 8 | 4 | 274 | 339 | 5 / 2 | 3 |
| raptor-pro | 74 | 13 | 12 | 617 | 720 | 0 / 9 | 0 |

The walk clip leaves Spineboy's transform mixes at zero. The additional `spineboy-aim` case overlays only the IK and transform timelines from the official aim clip at time zero. This exercises nonzero rotation mixes against animated bones.

The converter extracts original timeline keys and the CPU runtime's sorted update cache. The compute shader evaluates rotation, scale, translation, Bezier curves, bone inheritance, IK and absolute world rotation constraints. Each deform timeline computes its frame pair and blend once per instance. The vertex shader interpolates per-influence deformation offsets, sums all weights and handles the two grayscale/alpha tracks in Raptor. The initial attachment set includes the tail shadow.

Support is scoped to the embedded walks. Paired IK assumes rigid unit-scale parents and full mix. Stretch, compression, softness, other transform mixes, path constraints, arbitrary attachment changes, clipping, events and general multi-track playback remain outside this lab.

### Reproduce the Pro runs

Use the Release executable defined above. The loop runs on isolated desktops and stores output under the build directory.

```powershell
foreach ($mode in 'hd','4k') {
    $w, $h = 1920, 1080
    if ($mode -eq '4k') { $w, $h = 3840, 2160 }
    foreach ($count in 10000,50000,100000) {
        foreach ($model in 'spineboy-pro','raptor-pro','spineboy-aim') {
            $stem = "$PWD\build\sp38\$model-$count-$mode"
            python tests/phys/run_silent.py --exe $exe --timeout 60 --log "$stem.log" -- --model $model --count $count --width $w --height $h --batch-size 1 --batches 512 --png "$stem.png"
            if ($LASTEXITCODE) { throw "Failed $stem" }
        }
    }
}
```

### Validation and timing

Before timing, the CPU reference checks up to 10,000 skeletons and all vertices of up to 64 sampled instances at 0, 0.371 and 2.25 seconds. A validation kernel shares the vertex shader's skinning function. The test rejects nonfinite values, basis errors at or above 0.0005 and translation or vertex errors at or above 0.05 Spine units.

The native screenshot at 2.25 seconds counts cells with at least one pixel whose summed absolute RGB difference from the background exceeds 10. At 100,000 instances a 1080p cell spans about 5 by 4 pixels. Some poses miss the sample centers. A separate enlarged tile check requires foreground in every cell. The timed pass always restores the full grid.

Each run warms up 96 frames and advances simulated time by 1/60 second per render. The table uses 512 measured frames and one submission and fence wait per frame. GPU timestamps bracket animation including transitions, then clear and draw. Wall throughput includes recording, synchronization and timestamp readback. It excludes validation, PNG writing, game logic and presentation.

### Radeon RX 9070, Release

All times are milliseconds. Native hits count foreground cells in the unscaled image. All enlarged checks passed.

| Resolution | Model | Instances | Compute | Draw | GPU mean | GPU p95 | Wall frames/s | Native hits |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| 1080p | spineboy-pro | 10,000 | 0.1418 | 0.3223 | 0.4641 | 0.5153 | 1809.9 | 10,000 |
| 1080p | spineboy-pro | 50,000 | 1.0099 | 1.0447 | 2.0546 | 2.3107 | 438.5 | 50,000 |
| 1080p | spineboy-pro | 100,000 | 2.1666 | 1.9360 | 4.1025 | 4.1578 | 233.7 | 99,712 |
| 1080p | raptor-pro | 10,000 | 0.1902 | 0.6144 | 0.8046 | 0.9337 | 1016.9 | 10,000 |
| 1080p | raptor-pro | 50,000 | 1.2452 | 2.1082 | 3.3534 | 3.4884 | 267.1 | 50,000 |
| 1080p | raptor-pro | 100,000 | 2.7126 | 4.1161 | 6.8287 | 6.9707 | 141.7 | 99,682 |
| 1080p | spineboy-aim | 10,000 | 0.1514 | 0.3253 | 0.4767 | 0.5241 | 1593.3 | 10,000 |
| 1080p | spineboy-aim | 50,000 | 1.0626 | 1.0326 | 2.0952 | 2.3213 | 426.4 | 50,000 |
| 1080p | spineboy-aim | 100,000 | 2.2883 | 1.9322 | 4.2205 | 4.2765 | 227.8 | 99,909 |
| 4K | spineboy-pro | 10,000 | 0.1404 | 0.4034 | 0.5438 | 0.6251 | 1565.1 | 10,000 |
| 4K | spineboy-pro | 50,000 | 1.0254 | 1.0691 | 2.0945 | 2.3237 | 436.8 | 50,000 |
| 4K | spineboy-pro | 100,000 | 2.1820 | 1.9921 | 4.1740 | 4.3382 | 224.1 | 100,000 |
| 4K | raptor-pro | 10,000 | 0.1903 | 0.6695 | 0.8598 | 1.0112 | 995.9 | 10,000 |
| 4K | raptor-pro | 50,000 | 1.2539 | 2.1771 | 3.4310 | 3.5799 | 272.7 | 50,000 |
| 4K | raptor-pro | 100,000 | 2.7569 | 4.2246 | 6.9814 | 7.2000 | 135.6 | 100,000 |
| 4K | spineboy-aim | 10,000 | 0.1594 | 0.4424 | 0.6018 | 0.6388 | 1318.6 | 10,000 |
| 4K | spineboy-aim | 50,000 | 1.0724 | 1.0701 | 2.1425 | 2.3593 | 431.5 | 50,000 |
| 4K | spineboy-aim | 100,000 | 2.3365 | 1.9772 | 4.3137 | 5.0208 | 218.3 | 100,000 |

## Historical Essentials measurements before the Pro changes


Release on Radeon RX 9070 with 100,000 characters at 1920 x 1080 (389 by 258 grid, 3.6 million triangles). Each run measured 4,096 offscreen frames.

| Frames per submission | GPU mean (ms) | GPU p95 (ms) | Wall frames/s |
|---|---:|---:|---:|
| 1 | 0.6071 | 0.7598 | 1402 |
| 32 | 0.5893 | 0.8503 | 1678 |

### Earlier 10,000-character measurements

Release on Radeon RX 9070. Each batched run measured 16,384 frames. The single-frame submission run measured 4,096 frames. Times are in milliseconds.

| Resolution | Frames per submission | CS mean | Draw mean | GPU mean | GPU p95 | Wall frames/s |
|---|---:|---:|---:|---:|---:|---:|
| 1920 x 1080 | 1 | 0.0484 | 0.0897 | 0.1380 | 0.1394 | 4598 |
| 1920 x 1080 | 32 | 0.0278 | 0.0526 | 0.0804 | 0.1122 | 11664 |
| 3840 x 2160 | 32 | 0.0330 | 0.0981 | 0.1311 | 0.1768 | 7164 |

Three earlier 1080p batched runs averaged 0.0804 to 0.0821 ms GPU time. All 10,000 cells contained foreground pixels. Across 540,000 matrices, maximum absolute basis and position errors were 0.0000088 and 0.0008202. Larger sprites, mixed resources and complex rigs require separate measurements.
