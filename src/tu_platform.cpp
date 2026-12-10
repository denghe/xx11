// tu_platform.cpp - Platform translation unit: window, input, device, D3D11 backend, image decoding.
//
// Built when XX_UNITY_BUILD is OFF; the single-unit build still goes through xx.cpp.
// Every engine .cpp belongs to exactly one TU, so add new files to the TU matching their layer.
// Rationale, group boundaries and the verification gate: docs/tu-split-plan.md

#if defined(_WIN32)
#include "xx_platform_win32.cpp"
#include "xx_dx11.cpp"
#include "xx_gamepad.cpp"
#endif

#include "xx_bmfont.cpp"
#include "xx_frame.cpp"
#include "xx_stbimage.cpp"
#include "xx_framebuffer.cpp"
#include "xx_gl.cpp"
#include "xx_input.cpp"
#include "xx_scissor.cpp"
