// tu_render.cpp - Render translation unit: camera, embed data, shaders, spine, text effects.
//
// Built when XX_UNITY_BUILD is OFF; the single-unit build still goes through xx.cpp.
// Every engine .cpp belongs to exactly one TU, so add new files to the TU matching their layer.
// Rationale, group boundaries and the verification gate: docs/tu-split-plan.md

#include "xx_camera.cpp"
#include "xx_embeds.cpp"
#include "xx_shader_hpbar.cpp"
#include "xx_shader_line.cpp"
#include "xx_shader_numbers.cpp"
#include "xx_shader_quad.cpp"
#include "xx_shader_quad_gray.cpp"
#include "xx_shader_quad_light.cpp"
#include "xx_shader_quad_outline.cpp"
#include "xx_shader_quad_ex.cpp"
#include "xx_shader_spine38.cpp"
#include "xx_shader_texvert.cpp"
#include "xx_shader_tiled.cpp"
#include "xx_spine.cpp"
#include "xx_spine38.cpp"
#include "xx_effect_text.cpp"
#include "xx_bmtext.cpp"
#include "xx_s9.cpp"
#include "xx_s9b.cpp"
