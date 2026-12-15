#ifndef SNAKE_GAME_H
#define SNAKE_GAME_H

// One definition of the GPU memory layout, compiled by both C++ and DXC.
// Keep fields 32-bit. In particular, C++ bool and HLSL bool differ in size.
#ifdef __cplusplus
#include <cstdint>
namespace snake {
using uint = std::uint32_t;
#endif

static const uint COLS = 28, ROWS = 16, CELL_COUNT = COLS * ROWS;
static const uint CANVAS_W = 1152, CANVAS_H = 800;
// Each half of a track is logarithmic, with its default at the midpoint.
static const int SLIDER_X = 615, SLIDER_HALF = 100;
static const int SCENE_SLIDER_Y = 42, RIM_SLIDER_Y = 94;
static const int BRIGHTNESS_MIN = 10, BRIGHTNESS_MAX = 1000;
// The calibrated scene and rim each read 100% at the center of their track.
static const int BASE_SCENE_PERCENT = 219, BASE_RIM_PERCENT = 20;
static const uint READY = 0, PLAYING = 1, PAUSED = 2, LOST = 3, WON = 4;
static const uint RIGHT = 0, DOWN = 1, LEFT = 2, UP = 3, NONE = 4;
static const uint ACTION_INIT = 1, ACTION_RESET = 2, ACTION_SPACE = 4, ACTION_BLUR = 8;
static const uint ACTION_TOGGLE_HDR = 16, ACTION_CHECK_DISPLAY = 32;
static const uint HDR_OFF = 0, HDR_ON = 1, HDR_UNAVAILABLE = 2;
static const uint COPY_OK = 1, COPY_FAILED = 2;
static const uint JXR_SAVED = 4, SAVE_FAILED = 8, PNG_SAVED = 16;

// Slots in the shader-visible heap. Both views point to the same allocation.
static const uint STATE_UAV = 0, STATE_SRV = 1;

// Zero fullscreen dimensions select the fixed windowed canvas.
struct Frame {
    uint deltaMs;
    uint direction;
    uint actions;
    uint seed;
    uint timeMs;
    uint fullscreenWidth;
    uint fullscreenHeight;
    uint vsyncOff;
    uint hdr;
    int brightnessOffset; // Percentage points relative to 100%.
    int rimBrightnessOffset;
    uint captureStatus;
};

// One StructuredBuffer element. Cell indices are y * COLS + x, starting at
// the top left. Consecutive ages tell the renderer which neighbors connect.
struct Game {
    uint mode;
    uint head;
    uint direction;
    uint length;
    uint food;
    uint score;
    uint best;
    uint seed;
    uint elapsedMs;
    uint turn1;
    uint turn2;
    uint cells[CELL_COUNT]; // 0 = empty, 1 = tail, length = head
};

#ifdef __cplusplus
static_assert(sizeof(Frame) == 12 * sizeof(uint));
static_assert(sizeof(Game) == (11 + CELL_COUNT) * sizeof(uint));
} // namespace snake
#else
ConstantBuffer<Frame> frame : register(b0);
#endif

#endif
