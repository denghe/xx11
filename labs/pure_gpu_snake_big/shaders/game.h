#ifndef SNAKE_GAME_H
#define SNAKE_GAME_H

// One definition of the GPU memory layout, compiled by both C++ and DXC.
// Keep fields 32-bit. In particular, C++ bool and HLSL bool differ in size.
#ifdef __cplusplus
#include <cstdint>
namespace snake {
using uint = std::uint32_t;
#endif

static const uint COLS = 619, ROWS = 300, CELL_COUNT = COLS * ROWS;
static const uint CANVAS_W = 1280, CANVAS_H = 800;
static const uint CELL_SIZE = 36, START_X = COLS / 2, START_Y = ROWS / 2;
static const uint BOARD_X = 46, BOARD_Y = 128, BOARD_W = 1188, BOARD_H = 576;
// Bottom speed control. The track uses a two-sided logarithmic scale with
// 1x at the center: 0.2x at the left edge and 100000x at the right edge.
static const float SPEED_MIN = 0.2f, SPEED_MAX = 100000.0f;
static const uint MAX_FRAME_MS = 50;
static const int FOOTER_STATUS_Y = BOARD_Y + BOARD_H + 26, FOOTER_KEYS_Y = CANVAS_H - 26;
static const int SPEED_X = 300, SPEED_HALF = 176, SPEED_Y = FOOTER_STATUS_Y;
// Each half of a track is logarithmic, with its default at the midpoint.
static const int SLIDER_X = 668, SLIDER_HALF = 148;
static const int SCENE_SLIDER_Y = 42, RIM_SLIDER_Y = 94;
static const int BRIGHTNESS_MIN = 10, BRIGHTNESS_MAX = 1000;
// The calibrated scene and rim each read 100% at the center of their track.
static const int BASE_SCENE_PERCENT = 219, BASE_RIM_PERCENT = 20;
static const uint READY = 0, PLAYING = 1, PAUSED = 2, LOST = 3, WON = 4;
static const uint RIGHT = 0, DOWN = 1, LEFT = 2, UP = 3, NONE = 4;
static const uint ACTION_INIT = 1, ACTION_RESET = 2, ACTION_SPACE = 4, ACTION_BLUR = 8;
static const uint ACTION_TOGGLE_HDR = 16, ACTION_CHECK_DISPLAY = 32;
static const uint ACTION_TOGGLE_AUTO = 64;
static const uint HDR_OFF = 0, HDR_ON = 1, HDR_UNAVAILABLE = 2;
static const uint COPY_OK = 1, COPY_FAILED = 2;
static const uint JXR_SAVED = 4, SAVE_FAILED = 8, PNG_SAVED = 16;

// The compute view of the grid also includes the body ring after the grid.
// The heap order feeds one descriptor table: two UAVs followed by two SRVs.
static const uint STATE_UAV = 0, CELLS_UAV = 1;
static const uint STATE_SRV = 2, CELLS_SRV = 3;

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
    uint fps;
    float zoom;
    float speed;
};

// The first structured view covers just this header.
struct Game {
    uint mode;
    uint head;
    uint direction;
    uint length;
    uint food;
    uint score;
    uint best;
    uint seed;
    uint elapsedUs;
    uint turn1;
    uint turn2;
    uint autoMode; // 0 off, 1 following the cycle, 2 blocked by a bent body.
    uint tail;     // Cell index of the age-1 tail segment.
    uint tailSlot; // Slots run from 1 to CELL_COUNT and wrap back to 1.
};

// Only the endpoints change on a move. Decode the current age on demand.
inline uint CellAge(uint slot, uint tailSlot) {
    return slot ? 1 + (slot + CELL_COUNT - tailSlot) % CELL_COUNT : 0;
}

#ifdef __cplusplus
// Readback covers the header and grid, excluding the GPU-only body ring.
struct GameState {
    Game header;
    uint cells[CELL_COUNT]; // 0 = empty, otherwise a circular slot number
};

static_assert(sizeof(Frame) == 15 * sizeof(uint));
static_assert(sizeof(Game) == 14 * sizeof(uint));
static_assert(sizeof(GameState) == (14 + CELL_COUNT) * sizeof(uint));
} // namespace snake
#else
ConstantBuffer<Frame> frame : register(b0);
#endif

#endif
