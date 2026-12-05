# FBX snapshot samples

`cube_rotate.fbx` and `cube_scale.fbx` are low-poly animation samples from the
ufbx test-data repository. They are included for exercising the FBX animation
import and frame-baking path in this example:

- https://github.com/ufbx/ufbx/blob/master/data/max2009_cube_anim_6100_ascii.fbx
- https://github.com/ufbx/ufbx/blob/master/data/maya_transform_animation_6100_ascii.fbx

The sample files contain the `Take 001` animation stack and are redistributed
unchanged apart from their local filenames.

`FbxFrameBaker::Bake(path, animationName, fps, width, height)` samples the named
stack into `xx::Frame` textures. It evaluates node transforms and skinning,
triangulates the mesh, and uses a small flat-lit software rasterizer with a
transparent background; it is intended for low-poly sprite baking rather than
textured real-time 3D rendering. Open the demo from the main menu or run
`examples_window --frames`.

For higher-quality output, `FbxGpuFrameBaker` uses D3D11 for indexed mesh
drawing, depth testing, lighting, and optional MSAA; frames remain GPU textures
without a readback. Its material shader supports the common metallic/roughness
subset: base color and factor, roughness, metalness, normal, emissive, opacity,
and specular values/maps, along with legacy FBX diffuse/specular values and
transparency factor. It uses a GGX/Schlick BRDF, directional and up to four
point lights, alpha blending/clip, and optional exposure/tone mapping. Textures
support embedded or external image data, UV-set selection/transforms, sRGB
sampling for color maps, wrap/filter settings, and up to seven UV sets.

Materials using only the base-color texture automatically use a specialized
shader with one texture, one sampler, and one UV channel. It shares the full
shader's lighting, color conversion, transparency, and tone-mapping formulas.
Materials using other texture channels retain the general shader. Set
`Options::shaderMode` to `ShaderMode::General` to force the general path for
rendering comparisons; the default is `ShaderMode::Auto`.

This is not a complete general-purpose PBR implementation. Ambient occlusion,
clearcoat, sheen, transmission/refraction, subsurface, IOR, anisotropy,
displacement, packed ORM channel conventions, and general layered/shader graphs
are not implemented. The `mage.fbx` stand sample is a legacy Phong material with
a diffuse texture, so it demonstrates textured legacy material support rather
than validating metallic/roughness PBR maps.

Sampling and rendering options are separate in `BakeOptions`. Reusable baker
instances load a model, animation, materials, and textures once. `Bake()` and
`BakeFrame()` produce independent snapshots at the configured sampling FPS.
For live previews, call `Update(deltaSeconds)` with the actual elapsed time,
then `RenderFrame(renderOptions, transform)` to render the current pose. Live
animation evaluation uses the exact animation time and loops over the source
clip; it is independent of the offline sampling FPS and frame limit. `Seek()`
sets the playback time in seconds. `RenderFrame()` reuses its output texture,
so its previous result is overwritten on the next render; use `BakeFrame()`
when retaining independent snapshots.

The interactive Mage stand is available from the menu or through
`examples_window --model-viewer`; drag or use WASD to orbit, the wheel or Q/E
to zoom, Space to pause/resume, `[`/`]` to pause and step, and R to reset.
Camera changes render on the next update without a fixed refresh delay.
The animated GPU sample remains available with
`examples_window --gpu-frames` (384 x 384, 24 fps, 42-degree FOV, auto-fit,
4x MSAA).
