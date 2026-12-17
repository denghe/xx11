# Summer Meadow

Summer Meadow uses [the shared D3D12 runtime](../gpu_spine38/) and embeds six Spine 3.8.75 plants in one executable. The loader extracts 547 original keys from the binary idle clips. Each frame the GPU evaluates the curves, computes world transforms and skins the weighted meshes. Instances are grouped by rig for compute. The index stream retains depth order for transparency. Changing density or species rebuilds the buffers and can briefly pause playback.

Build with MSVC, CMake 4+, Windows SDK DXC and an SM 6.0 GPU. The HUD follows the DirectWrite atlas approach in [the snake lab](../pure_gpu_snake_res_lang_joy/src/atlas.cpp). The application creates one grayscale glyph texture, handles input through Win32 and draws rounded rectangles and glyphs with a single instanced draw. Chinese labels use Microsoft YaHei when available. English labels use Segoe UI.

## Rendering

The six rigs have one to five influences per vertex. The mixed-rig shader uses 16-byte vertices and 16-byte influences, validates the maximum at load time and unrolls the skinning loop. The full character pipeline retains its deform and color fields.

A front-to-back depth pass draws every fourth, fourteenth or thirty-second plant for the 10k, 50k or 100k workloads. It writes depth only for fully opaque samples. Both passes use the same poses, vertex shader and texture sampling. The main pass keeps every plant in back-to-front order, accepts equal depth, skips transparent samples and leaves depth unchanged. Equal depths preserve attachment order within a plant. The extra resources are a D32 depth texture (7.91 MiB at 1080p) and a subset of the original indices. These strides were tuned on the RX 9070.

## Controls

Start with all six species and 10,000 plants. Toggle individual species or select all plants or grasses only. At least one species stays active. Wind speed ranges from 0.1x to 3x.

- Press 1 through 5 for 1,000, 5,600, 10,000, 50,000 or 100,000 plants.
- Use the wheel over the meadow to zoom from 1x to 4x. Space pauses animation. R restores the defaults.
- Tab and the arrow keys move focus. Enter activates a button. Left and Right adjust the focused slider.
- M toggles the menu. Escape returns to the menu or exits from the menu.
- The HUD measures non-occluded Present calls over half-second intervals. The swap chain uses sync interval zero and enables tearing when supported. Window composition and driver settings can still affect displayed FPS. The 1920 x 1080 target scales to the client area.

## Build and silent checks

From the repository root run the following commands.

```powershell
cmake -S labs/pure_gpu_spine38_glass -B build/glass
cmake --build build/glass --config Release --target labs_pure_gpu_spine38_glass
$exe = "build/glass/Release/labs_pure_gpu_spine38_glass.exe"
foreach ($mode in 'test','bench') {
    $stamp = Get-Date -Format yyyyMMddHHmmssfff
    python tests/phys/run_silent.py --exe $exe --timeout 150 --log "build/glass/$mode-$stamp.log" -- "--$mode"
    if ($LASTEXITCODE) { throw "Failed $mode" }
}
```

The test compares all bone matrices and mesh vertices against Spine C++ over 1,026 time points across six clips. It includes loop boundaries, key times and their neighbors. The maximum absolute errors on RX 9070 were 0.00000128 in the basis, 0.0001640 in translation and 0.0001831 in vertex coordinates. It also checks zoom, wind speed and the grass filter. The test saves uniquely named menu and field PNGs beside the executable, checks movement and pause, exercises the selection logic, and submits frames at all five densities. It calls the input handlers directly. It compares 26 full-frame readbacks with and without occlusion at multiple times, densities and zoom levels. The maximum observed difference was one channel level on at most ten pixels per image.

## Radeon RX 9070 measurements

Release, 1920 x 1080, six species, 1x zoom. Each of three rounds warms up 32 frames per pass and measures 256 frames with GPU timestamps. The table gives the median of each per-round statistic. The full pass includes compute, sky, skinning and alpha-blended drawing. Animation runs separately with compute only. The reciprocal of mean full GPU time gives GPU FPS. The benchmark excludes menu, swap-chain copy, Present and scene setup. Pipeline statistics check the dispatched thread count and triangle count, including the additional depth pass and one full-screen sky triangle.

Both builds use D3D12 SM 6.0 and evaluate the original Spine keys. The baseline is the executable saved before compact skinning and the opaque depth pass. The additional indices cost about 6 MiB at 100,000 plants.

| Plants | Bones | Color triangles | Depth triangles | Build | Animation ms | Full ms | Full P95 ms | GPU FPS |
|---:|---:|---:|---:|---|---:|---:|---:|---:|
| 10,000 | 343,423 | 1,619,654 | 0 | Before | 0.1130 | 0.8873 | 0.9124 | 1127.0 |
| 10,000 | 343,423 | 1,619,654 | 405,413 | After | 0.1119 | 0.5448 | 0.5695 | 1835.4 |
| 50,000 | 1,709,473 | 8,058,751 | 0 | Before | 0.3215 | 4.1579 | 4.9099 | 240.5 |
| 50,000 | 1,709,473 | 8,058,751 | 569,671 | After | 0.3175 | 1.9488 | 1.9979 | 513.1 |
| 100,000 | 3,421,051 | 16,125,693 | 0 | Before | 0.9250 | 8.3404 | 8.4360 | 119.9 |
| 100,000 | 3,421,051 | 16,125,693 | 502,326 | After | 0.8984 | 4.0121 | 4.0963 | 249.2 |
