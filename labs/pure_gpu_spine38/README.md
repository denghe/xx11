# GPU Spine 3.8 animation lab

This standalone D3D12 lab uses the repository's spine-runtimes-cpp-38 and the [official Spine exports](https://github.com/EsotericSoftware/spine-runtimes/tree/8b4844bd4b193ba9e54487ed397a777993cbad56/examples). The build embeds the JSON, atlas and PNG from `resources/` and precompiled SM 6.0 DXIL from [the shared runtime](../gpu_spine38/) as Windows RCDATA. Rebuild after editing these files. See the upstream [Spine Runtimes license](https://github.com/EsotericSoftware/spine-runtimes/blob/3.8/LICENSE) and applicable example asset terms before redistribution.

## Build and run from the repository root

Use Windows, CMake 4+, MSVC, Python 3.8+ Windows SDK DXC and a D3D12 hardware adapter supporting SM 6.0. Python is only needed at build time and uses the standard library. The executable can run without external Spine assets or shader files. The root build also discovers this target with XX_BUILD_LABS enabled.

```powershell
cmake -S labs/pure_gpu_spine38 -B build/sp38 -A x64
cmake --build build/sp38 --config Release --target labs_pure_gpu_spine38
$exe = 'build/sp38/Release/labs_pure_gpu_spine38.exe'
python tests/phys/run_silent.py --exe $exe --timeout 60 --log build/sp38/bench.log -- --count 10000 --batches 512 --png "$PWD\build\sp38\crowd.png"
python tests/phys/run_silent.py --exe $exe --timeout 60 --log build/sp38/single.log -- --count 10000 --batch-size 1 --batches 4096
python tests/phys/run_silent.py --exe $exe --timeout 60 --log build/sp38/uhd.log -- --count 10000 --width 3840 --height 2160 --batches 512
python tests/phys/run_silent.py --exe $exe --timeout 30 --log build/sp38/detail.log -- --count 6 --width 960 --height 540 --png "$PWD\build\sp38\detail.png" --preview-seconds 3
```

Run without arguments in CLion to open the main menu. The initial selection is Spineboy ESS walking at 1920 x 1080 with one character at the source playback speed. Select a model, a clip, a population (1, 100, 10,000, 50,000 or 100,000) and a render resolution. Each card remembers its clip until exit. Preview starts immediately and scales the window to fit the desktop. Scroll to zoom around the pointer (0.25x to 256x) and drag with the right mouse button to pan. Escape or closing the preview restores the menu with the previous selection.

The benchmark button runs validation, 96 warmup frames and 512 individual submissions on a worker thread. The menu shows GPU animation, draw and total time plus offscreen throughput. Existing command-line workloads bypass the menu. Use a positive `--preview-seconds` value for a timed preview.

The isolated menu check exercises all eight cards, repeated preview creation and a benchmark. It writes `menu-smoke-<timestamp>.png` and `menu-result-<timestamp>.png` beside the executable when using this launcher.

```powershell
python tests/phys/run_silent.py --exe $exe --timeout 60 --log build/sp38/menu.log -- --menu-smoke
```

Both preview modes use a zero sync interval and allow windowed tearing when supported by DXGI. The title reports successful Present calls per second over each half-second interval. The display may show fewer frames.

The preview uses wall time and a flip swap chain. A private desktop may report DXGI_STATUS_OCCLUDED for every Present. The log counts those calls separately. They cannot establish visible display FPS.

## Embedded tracks and incremental builds

The build runs `pack_tracks.py` on the rig JSON files listed in CMake. It writes `assets/tracks.bin` only when the packed bytes change. The resource compiler embeds this file as `IDR_TRACKS` alongside the original exports. A separate resource script embeds the DXIL variants. Distribute only `labs_pure_gpu_spine38.exe`. The STB image decoder and PNG writer compile in `stb.cpp`. Neither the menu nor the test suite includes generated C++ headers.

The binary starts with SP38 and version byte 1. Each clip stores two null-terminated UTF-8 names, a signed 8-bit fixture index and a little-endian 32-bit block length. Each channel has an 8-bit type, a null-terminated target, a little-endian 32-bit key count and seven little-endian floats per key. The loader copies only selected clips. The menu filters the same catalog by available scenes. The test runner reads all fixtures.

Before the shared DXIL build, Release with CLion Ninja and MSVC took 4.067 s for a main.cpp rebuild, down from 46.344 s. The following single-run wall times include Ninja startup and linking where needed. Input timestamps were refreshed one at a time and restored.

| Input | Work | Seconds |
|---|---|---:|
| None | No work | 0.039 |
| main.cpp | Compile main, link | 4.067 |
| menu.h | Compile main, link | 4.062 |
| stb.cpp | Compile STB, link | 0.569 |
| PNG or atlas | RC, link | 0.208 |
| spine.hlsl | RC, link | 0.210 |
| spine.rc | RC, link | 0.207 |
| Rig JSON | Pack, RC, link | 0.278 |
| Packer with identical output | Pack only | 0.102 |

A separate clean lab build used the existing Spine library. Editing an actual JSON key there took 0.277 s. The resulting executable contained the updated binary and no copy of the previous binary. All 8,756 keys in 1,636 channels matched the legacy float data byte for byte on the unchanged exports.

## Animation selection and tests

The build reads the embedded exports and generates both the menu catalog and clip tracks. Select an original clip with `--model` and `--animation`. CLI defaults remain `spineboy-ess`, `walk` and 100,000 instances. An unknown clip fails instead of falling back to walk.

| Model | Clips |
|---|---|
| spineboy-ess | death, hit, idle, jump, run, shoot, walk |
| spineboy-pro | aim, death, hoverboard, idle, idle-turn, jump, portal, run, run-to-idle, shoot, walk |
| raptor-pro | gun-grab, gun-holster, jump, roar, walk |
| stretchyman-pro | sneak |
| vine-pro | grow |
| tank-pro | drive, shoot |
| mix-and-match-pro | aware, blink, dance, dress-up, idle, walk |

The eight cards expose 33 original clips plus playlists. Vine opens on grow, Tank on drive and Mix-and-Match on walk with the official full-skins/girl skin. Tank follows tank-root horizontally. Try drive + shoot, shoot + drive (50%) and walk + blink for simultaneous playback.

Spineboy Pro's original `aim` has zero duration and tracks the cursor in preview. The Spineboy Aim card offers walking with aim and optional shooting. All other clips loop. The menu's full check selects each original clip through its controls, validates one instance and runs the preview for at least one cycle. The second loop checks 10,000 instances per clip at three sample times with different per-instance phases.

```powershell
python tests/phys/run_silent.py --exe $exe --timeout 300 --log build/sp38/menu-all.log -- --menu-all
foreach ($model in 'spineboy-ess','spineboy-pro','raptor-pro','checks/stretchyman-pro','checks/vine-pro','checks/tank-pro','checks/mix-and-match-pro') {
    $json = Get-Content "labs/pure_gpu_spine38/resources/$model.json" -Raw | ConvertFrom-Json
    $model = Split-Path $model -Leaf
    foreach ($clip in $json.animations.PSObject.Properties.Name) {
        $stem = "$PWD\build\sp38\p0-$model-$clip"
        python tests/phys/run_silent.py --exe $exe --timeout 60 --log "$stem.log" -- --model $model --animation $clip --count 10000 --batches 1 --png "$stem.png"
        if ($LASTEXITCODE) { throw "Failed $model / $clip" }
    }
}
```

The reference check includes active attachment selection, RGBA, bone matrices and active skinned vertices. The portal closes and Vine grows from zero scale. Their enlarged tile coverage check uses a fixed phase of 0.58 while the native screenshot, reference checks and benchmark retain normal playback.

## P1 constraint tests

Run the comparison on a private desktop after the Release build.

```powershell
python tests/phys/run_silent.py --exe $exe --timeout 180 --log build/sp38/p1.log -- --p1-check
```

The command uses the same compute pipeline as playback and skips geometry. It dispatches one instance per distinct sample time. Samples include 513 evenly spaced times, bone and constraint keys and their neighbors at plus or minus 10 microseconds. Static poses have one sample. The CPU resets to setup and applies the clip with full-weight Replace so the vendored 3.8 runtime reads the current IK flags between keys. Each GPU world matrix is checked against the corresponding C++ bone. Non-finite values or errors at or above either limit fail the run. See [per-animation measurements](constraints.md).

- The original 23 menu clips cover Spineboy ESS, Spineboy Pro and Raptor Pro. Raptor includes nine paired IK constraints. The Pro rigs use OnlyTranslation and NoRotationOrReflection among their inheritance modes.
- The additional JSON and atlas files under `resources/checks` come from [the same official examples revision](https://github.com/EsotericSoftware/spine-runtimes/tree/8b4844bd4b193ba9e54487ed397a777993cbad56/examples). The atlas files use local names matching their JSON files. Alien exercises delayed and stepped transform keys. Owl uses a negative translation mix. Stretchyman includes NoScale and four IK chains. The complete path stage and all 55 bones are now checked.
- The custom `constraint-cases.json` covers all five inheritance modes, reflected and nonuniform parents, a zero-length joint offset, one-bone compression and uniform scaling, paired stretch and softness, and chained world, local and IK operations. IK mix and softness interpolate while bend direction, compress and stretch change discretely. Transform timelines interpolate rotation, translation, scale and shear mixes.
- For absolute local constraints the 3.8 C++ implementation passes the original applied shear to the current world update, even though it writes the raw shear field. The shader retains the raw delta separately for subsequent resets in the same update. The custom rig forces this sequence by constraining a child before its parent.

The earlier P1 run passed 37 cases covering 802,700 matrices. All 23 menu clips also passed three render validation times each at 10,000 instances and 1920 x 1080. The separate 100,000-instance Spineboy Aim and Raptor walk checks both passed tile validation.

## AnimationState queue, additive and interruption tests

Queue entries are available from the animation menu and from the --queue option. A queue specification uses one slash-separated track per group and comma-separated entries on each track. Each entry accepts clip:delay:mix:alpha:flags:speed:eventThreshold. The flags are once, add, hold, and set. set models setAnimation and creates an interruption chain. GPU state records the current and queued entries, delay, track time, mix time, interrupt alpha, hold state and rotation history per instance. Animation, attachment, color, deform, constraint and draw-order properties use the same per-entry links.

The queue suite contains 24 official-rig cases across Spineboy ESS, Spineboy Pro, Raptor Pro, Tank, Vine, Stretchyman and Mix-and-Match. It covers arbitrary queue length, up to four simultaneous tracks in the tests, Additive entries, hold-previous, time scale, sparse tracks and repeated setAnimation interruptions. Each case compares 301 consecutive frames with varying intervals over five seconds with the vendored C++ AnimationState. The final run reports 24 cases, 0 failed. Run it with

python tests/phys/run_silent.py --exe $exe --timeout 240 --log build/sp38/queue.log -- --queue-check

The implementation supports the timeline families present in these exports. See [event callbacks and benchmarks](events.md) for queue listeners, trigger semantics, sparse GPU event buffers, burst handling, dynamic GPU and readback capacity, independent Copy queue transfers, same-frame delivery and callback latency measurements. Queue changes requested by interactive input are represented by the same interruption state, while the menu uses the deterministic official-rig cases for validation.

## P2 AnimationState tests

Run from the repository root after building Release and setting $exe as shown above.

~~~powershell
python tests/phys/run_silent.py --exe $exe --timeout 180 --log build/sp38/p2.log -- --p2-check
python tests/phys/run_silent.py --exe $exe --timeout 60 --log build/sp38/three.log -- --model spineboy-pro --animation "walk + aim + shoot" --count 10000 --batches 1
~~~

Choose a combination from the animation dropdown. A greater-than sign indicates automatic switching every two seconds of instance time. The fade lasts 350 ms unless marked as a cut. Space takes manual control and toggles the current pair. Further presses during a manual fade are ignored. A plus sign adds a looping higher track using keyed property replacement. In the three-track Spineboy Pro example, walk is track zero, aim is track one and shoot is track two.

All Spineboy previews with aim in the name follow the cursor, including the static aim clip. Each instance maps the same window point through the camera, grid and root transform. Use one character to see the crosshair clearly. The silent tests use synthetic client positions, zoom and pan, verify projected crosshair positions and leave the system pointer alone.

The compute pass resolves each instance from elapsed time, phase, speed and transition timestamps. It writes clocks and mix weights for the vertex shader alongside the poses. The CPU reference reconstructs an official 3.8 AnimationState for each sample, applies the outgoing entry before setting the incoming entry, and checks world matrices, attachment selection, color and skinned vertices. Samples include both sides of switches, fade endpoints, selected attachment keys and two manual reversals. The comparison checks independent snapshots. It does not test persistent rotation history across multiple revolutions.

See the [per-playlist results](constraints.md#animation-state) for the 19 comparisons against AnimationState. The four custom path cases compare bone matrices. The other 15 also check rendered attachment data and vertices.

The original fixed playlists support a two-clip base transition and up to three concurrent tracks with Replace blending. Use the separate queue mode for longer sequences, additive tracks and repeated interruptions.

## P3 path constraints

Select Stretchyman and sneak in the menu. Its 1.8 second clip travels approximately 1,304 units per loop. The vertex shader follows the hip horizontally to keep the character in view. World matrices and reference vertices retain the original motion.

~~~powershell
python tests/phys/run_silent.py --exe $exe --timeout 180 --log build/sp38/p3.log -- --p3-check
python tests/phys/run_silent.py --exe $exe --timeout 90 --log build/sp38/stretch10.log -- --model stretchyman-pro --animation sneak --count 10000 --batches 1
~~~

The GPU transforms weighted or rigid control points with deform keys before solving each chain in the 3.8 update order. Open paths extrapolate at either end. Closed paths wrap. Constant-speed paths use four length steps per cubic and ten subdivisions to recover the curve parameter. Other paths use exported cumulative lengths. A tiny negative component preserves the rotation quadrant of collapsed axes on hardware that loses negative zero.

The path test runs 10 official clips and six custom cases. Stretchyman exercises four limb constraints including an animated zero mix. Vine grows from zero scale. Tank uses 36 tread bones on a closed path with a position timeline in drive. Mix-and-Match exercises four weighted paths across six clips. The custom cases cover fixed and percent position, length, fixed and percent spacing, tangent, chain and chain-scale rotation, reflection, offsets, and position, spacing and mix timelines. The single-track switch case changes between paths with different point counts, hides the attachment and restores it. The override case delays its first attachment key.

The GPU selects a path per instance from the setup attachment and discrete slot keys. A hidden target skips the constraint. Each candidate has its own control points, lengths, weights and deform keys. Switching attachments clears previous deformation. Track mixing applies position, spacing, rotation mix and translation mix independently. The skin stays fixed for the duration of a run.

Run both --p3-check and --p2-check for path coverage. The latter exercises the custom rig with a 40% overlay, a bidirectional crossfade, a three-track overlay and a crossfade with a spacing overlay. These synthetic cases cover attachment and constraint interactions absent from the original exports. Tank's shoot + drive (50%) also checks the official tread position timeline on a higher track.

The full constraint check includes these 16 cases. See [all 52 measurements](constraints.md). A Release run on Radeon RX 9070 at 1920 x 1080 with 10,000 Stretchyman instances measured 0.2247 ms animation and 0.2730 ms drawing over 32 timed frames. Native foreground coverage was 9,997 of 10,000 cells. All 10,000 passed enlarged tile validation.

## Walk workloads

Select a model with `--model`. The default remains `spineboy-ess`. Each run draws a single model, atlas and skin. Crowds execute the selected clip with per-instance phase and speed. This table describes walk only. The render path uses one compute dispatch and one indexed instanced draw, without pose baking, culling or LOD.

| Model | Bones | Meshes | Weighted meshes | Vertices | Triangles | Single / paired IK | Active transform constraints |
|---|---:|---:|---:|---:|---:|---:|---:|
| spineboy-ess | 18 | 0 | 0 | 72 | 36 | 0 / 0 | 0 |
| spineboy-pro | 64 | 8 | 4 | 274 | 339 | 4 / 2 | 0 |
| spineboy-aim | 64 | 8 | 4 | 278 | 341 | 5 / 2 | 3 |
| raptor-pro | 74 | 13 | 12 | 617 | 720 | 0 / 9 | 0 |

The walk clip leaves Spineboy's transform mixes at zero. The additional `spineboy-aim` case overlays the entire aim animation, including its crosshair, IK, transform, bone and deform timelines.

The compute shader evaluates rotation, scale, translation, shear, Bezier curves, all five bone inheritance modes, one- and two-bone IK and all four transform constraint modes. Each deform timeline computes its frame pair and blend once per instance. A setup entry covers time before the first deform key. The vertex shader evaluates stepped attachment visibility and RGBA, interpolates deformation offsets and sums all influences. All potential attachments in a clip have a static index range. Hidden triangles collapse outside the viewport. The pixel shader handles normal and additive blending with premultiplied output and tests portal fragments against the local polygon.

The camera samples bounds at load time. Animation poses are evaluated from the keys at runtime. Rendering is scoped to these exports, with one atlas and one clipping polygon. Tank uses a weighted clipping polygon, two-color smoke and keyed draw order. The shader selects precomputed index streams for its draw-order keys. The skeleton uses identity global scale and origin. Arbitrary rig loading, live skin replacement and unrestricted track graphs remain outside this lab.

## Current support boundaries

The following boundaries are intentional and should be checked before using this prototype with a new export.

- The loader consumes the generated SP38 packed binary and the embedded example assets. It is not a general JSON, binary, atlas or skin importer. One atlas and one clipping polygon are supported by the render path.
- Region and mesh attachments are supported. Bounding-box attachments are ignored. Path attachments are consumed as path-constraint data, but are not rendered as ordinary attachments. Dynamic clipping-mask changes are rejected unless the mask is the only static choice for that slot.
- IK commands accept one- and two-bone chains. Longer IK chains fail during packing. Constraints must be the supported 3.8 IK, transform and path types. Other update-cache objects are rejected.
- Deform data is supported for the exported base, transition and queue layouts. A non-queue transition with more than two deform layers is rejected. Overlapping color or two-color tracks for the same slot are rejected rather than merged.
- Bone inheritance modes 0 through 4 are implemented. Persistent rotation history is implemented for queued playback, but the validation suite does not cover arbitrary multi-revolution histories beyond the exported queues.
- AnimationState supports the queue, additive, hold, interruption, event and constraint cases in the official fixtures. Unrestricted user-authored track graphs, runtime track edits from callbacks and recursive callback-driven submission are outside the prototype.
- Event records use packed 32-bit float-compatible fields for GPU transport. Instance IDs below 100,000 and event indices below 2^24 are exact in the wide spill representation. Larger populations or event tables need a different encoding. The configured event stream also has a finite queue-bound capacity and fails fast on overflow.
- Rendering has no culling, level-of-detail selection, pose baking, general multi-atlas batching, audio dispatch or physics simulation. These are separate production features rather than hidden fallbacks.

These boundaries describe the current implementation. A fixture passing the comparison suite confirms behavior for that fixture and does not imply support for every Spine 3.8 feature outside these cases.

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

### Historical walk results on Radeon RX 9070 before multi-clip support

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
