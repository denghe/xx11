# Shared GPU Spine 3.8 runtime

Both Windows labs link the gpu_spine38 CMake interface target. Each executable embeds its own assets and DXIL entry points. Build either application from its own directory or enable labs in the repository build. The Windows SDK must provide dxc.exe. Set SPINE_DXC in the CMake cache for a custom installation.

- runtime.h defines the CPU and GPU data layout, device, root signature, pipeline creation, pose dispatch and scene bindings.
- animation_state.h owns the allocator ring, queue parser, frame submission, fences, optional copy queue and event callbacks. Both renderers use PlaybackRuntime. The meadow leaves queue playback and events disabled.
- spine.hlsl evaluates key ranges, Spine curves, bone inheritance and weighted skinning. The original lab uses the constraint, timeline and AnimationState variants. MIXED_RIGS handles multiple independent skeletons with per-instance offsets, phase and speed. It requires parent-first bones, static mesh selection and no constraints or deform tracks.
- binary.h and binary.cmake capture key values and control points while reading Spine 3.8 binary exports. The vendored reader normally replaces the control points with a curve table. CMake instruments a private copy in the build tree. Check the hooks when updating the Spine submodule.
- shaders.cmake builds the selected cs_6_0, vs_6_0 and ps_6_0 entry points and embeds their bytecode as RCDATA. Drivers still create pipeline states on the target machine.

The two applications retain their own asset loaders, camera and UI. The original lab packs JSON timelines and uses the CPU to determine some camera bounds. The meadow reads binary tracks directly. Neither needs a baked pose cache.
