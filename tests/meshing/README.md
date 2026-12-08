# Meshing CPU tests

These standalone targets build the standard C++ voxel modules and an enkiTS
worker test. They do not link the window, graphics backend, or `xx` library.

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

World edits go through `Map::SetVoxel`; direct `Chunk::SetVoxel` only updates that
chunk and its heightmaps, so it is for local data access and initialization.

To measure the original 64³ hills scene without graphics, build Release and run
`build/meshing-cpu/Release/meshing_cpu_benchmark.exe`. It reports the mean CPU time
for regenerating all resident chunks over 200 iterations after ten warmup runs.
