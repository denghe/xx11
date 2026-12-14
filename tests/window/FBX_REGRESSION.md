Build the optional deterministic capture executable from the window example:

```powershell
cmake -S examples/window -B .codex-build-window -DXX_BUILD_FBX_REGRESSION=ON
cmake --build .codex-build-window --config Release --target fbx_math_regression --parallel 4
python tests/phys/run_silent.py --exe .codex-build-window/Release/fbx_math_regression.exe --log build/fbx-baseline.log --timeout 90 -- "$PWD/.codex-build-window/fbx-directxmath/baseline" "$PWD/examples/window"
```

Capture the baseline before changing the baker. Preserve that executable, its
source snapshot, and the output directory. After rebuilding the changed baker,
capture into a separate, fresh directory, then compare:

```powershell
python tests/phys/run_silent.py --exe .codex-build-window/Release/fbx_math_regression.exe --log build/fbx-candidate.log --timeout 90 -- "$PWD/.codex-build-window/fbx-directxmath/candidate" "$PWD/examples/window"
python tests/window/compare_fbx_captures.py .codex-build-window/fbx-directxmath/baseline .codex-build-window/fbx-directxmath/candidate --output .codex-build-window/fbx-directxmath/comparison
```

The executable uses a hidden window, a minimal `GameBase`, and a D3D12 device.
It reads the baker's RGBA8 output textures directly. Every pose is selected by
frame index or `Seek(time)`; captures do not depend on wall-clock playback or
desktop visibility. Output contains a manifest, tightly packed top-to-bottom
RGBA files, and RGB PPM previews. Existing manifests are never overwritten.

The 16 cases cover the two animated cubes, the mage, BakeFrame/RenderFrame,
XYZ compound rotations, translation, nonuniform and negative scale, manual and
automatic cameras, General/Auto shaders, and 1x/4x MSAA. An output-local OBJ/MTL
fixture exercises missing normals and overlapping transparent batches. Input
checks cover zero scale, invalid camera directions, NaN light direction, and
the existing acceptance of very small positive aspect/clipping intervals.

The comparison script uses only the Python standard library. It reports exact
case matches, changed pixel counts, maximum/mean channel error, and alpha-mask
differences, with SHA-256 hashes and baseline/candidate/difference PNGs. Defaults
allow maximum error 4/255, mean error 0.02/255, changed pixels 0.1%, and two alpha
coverage pixels. These limits are fixed independently of the result; investigate
failures and inspect the difference images before choosing another threshold.
