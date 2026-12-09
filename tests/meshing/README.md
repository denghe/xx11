# Meshing CPU tests

These standalone targets build the standard C++ voxel modules and an enkiTS
worker test, plus camera math and conservative frustum tests using the local
header-only DirectXMath/DirectXCollision package. They do not link the window,
graphics backend, or `xx` library. CTest runs `meshing_cpu`, `meshing_async`, and
`meshing_camera`.

```powershell
cmake -S tests/meshing -B build/meshing-cpu -G "Visual Studio 18 2026" -A x64
cmake --build build/meshing-cpu --config Debug --parallel 4
ctest --test-dir build/meshing-cpu -C Debug --output-on-failure
```

The reference oracle enumerates directed unit faces with material IDs. Generated
rectangles are expanded into the same representation and checked for missing,
extra, and duplicate faces. Tests also validate triangle winding, barycentric
data, exact heightmap bounds after edits, boundary invalidation, lazy allocation,
map dimensions, repeated lifetimes, and retained output capacity.

`meshing_async` exercises the real enkiTS workers using deterministic gates. It
checks that submission and polling stay on the caller while CPU builds run on
workers, limits in-flight snapshots, and rejects results after edits to the
chunk, any of its six neighbor slabs, mesh policy changes, or world replacement
at the same address. It also covers no-op edits, owned snapshots after world
destruction, world moves, worker exceptions, upload handler failures, retry,
cancellation, and shutdown/destruction with work in flight. Successful result
acceptance deliberately leaves dirty clearing to the GPU upload owner.

`meshing_camera` compares the migrated right-handed view/projection matrices
and projected points against the independent scalar implementation retained
from before migration. It checks invalid camera directions and compatibility
with small near/far intervals. Its conservative culling oracle transforms all
eight chunk-box corners and evaluates the D3D clip inequalities independently
of the production plane extraction and `BoundingBox` test. Cases include boxes
inside, outside, intersecting, or touching the near/far and side planes, large
far/near ratios, and randomized cameras and boxes.

The renderer extracts planes directly from the same VP uploaded to the shader;
it does not reconstruct the frustum through inverse(projection). Complete 32³
chunk boxes and a small outward plane margin preserve visible geometry while
an edit is waiting to replace its old GPU mesh. Culling only gates drawing, so
offscreen edits still finish normal enkiTS submission, revision checks, and GPU
upload. Camera changes do not invalidate meshes.

World edits go through `Map::SetVoxel`; direct `Chunk::SetVoxel` only updates that
chunk and its heightmaps, so it is for local data access and initialization.

To measure the original 64³ hills scene without graphics, build Release and run
`build/meshing-cpu/Release/meshing_cpu_benchmark.exe`. It reports the mean CPU time
for regenerating all resident chunks over 200 iterations after ten warmup runs.
This benchmark does not measure camera math, snapshot capture, enkiTS scheduling,
GPU upload, or rendering.

The example's separate `--smoke` entry uses a hidden window and real D3D11
readback. In addition to the existing rendering and asynchronous-lifetime
checks, it compares culling enabled/disabled for seven fixed camera views in
solid and wireframe modes (14 comparisons), requiring identical pixels. It
also checks culling statistics, camera motion without rebuilding, and stale
results from consecutive offscreen edits. `Chunks` in the example UI means
drawn/allocated chunks; `Culled` counts rejected nonempty resident GPU meshes;
`Vertices` means drawn/total resident vertices.

```powershell
cmake -S examples/meshing -B build/meshing -G "Visual Studio 18 2026" -A x64
cmake --build build/meshing --config Release --target examples_meshing --parallel 4
& .\build\meshing\Release\examples_meshing.exe --smoke build/meshing-after
```

The same run saves fixed-camera PPM captures, `benchmark-info.txt` with GPU and
build metadata, and `culling-benchmark.csv` with raw timing samples. The scene
is a fixed 256×128×256 regression terrain, viewed from a wide, local interior, and
away-facing camera. Each culling mode has seven batches of 20 frames, with
alternating sample order and warmup before each batch. Static rendering timings
exclude chunk meshing, vertex-buffer uploads, warmup, readback, and query waits;
per-frame camera/constant updates and drawing remain included. CPU time measures
Render wall time; GPU timestamps measure elapsed time across a command batch,
including possible CPU submission gaps and excluding Present. GPU elapsed time
is not a measurement of GPU active execution alone.

After saving pre-migration and migrated smoke directories, compare all baseline
PPM files by name:

```powershell
python tests/meshing/compare_meshing_captures.py build/meshing-before build/meshing-after --output build/meshing-image-comparison.csv
```

The script writes per-image metrics and fails on missing/different dimensions,
mean absolute channel error above 0.05 on the 0..255 scale, or more than 1%
changed pixels. Thresholds can be set with `--max-mae` and
`--max-changed-fraction`. These cross-version allowances are separate from the
exact culling-on/off comparisons enforced by the GPU checks themselves.
Recorded migration results are in
[the DirectXMath validation report](../../docs/meshing-directxmath-validation.md).
