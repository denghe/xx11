#ifndef SNAKE_GAME_H
#define SNAKE_GAME_H

// One definition of the GPU memory layout, compiled by both C++ and DXC.
// Keep fields 32-bit. In particular, C++ bool and HLSL bool differ in size.
#ifdef __cplusplus
#include <cstdint>
namespace snake {
using uint = std::uint32_t;
#endif

static const uint COLS = 33, ROWS = 16, CELL_COUNT = COLS * ROWS;
static const uint CANVAS_W = 1280, CANVAS_H = 800;
static const uint CELL_SIZE = 36, START_X = COLS / 2;
static const uint INITIAL_LENGTH = 10, SHED_LENGTH = 25, SKIN_DELAY = 20;
// Live cells store their age directly. Skin packs a segment age in bits 0..7,
// a movement countdown in bits 8..15, and a shed ID in bits 16..27.
static const uint CELL_KIND_MASK = 0xf0000000u, APPLE_CELL = 0x10000000u;
static const uint SKIN_CELL = 0x20000000u, ROTTEN_CELL = 0x30000000u;
static const uint SKIN_ID_MASK = 0x0fff0000u;
// Brightness is logarithmic; music reserves most of its track for quiet levels.
static const int SLIDER_Y = 100, SLIDER_HALF = 104;
static const int SCENE_SLIDER_X = 152, RIM_SLIDER_X = 396, SPEED_SLIDER_X = 640;
static const int VOLUME_SLIDER_X = 884, MUSIC_SLIDER_X = 1128, DEFAULT_MUSIC_VOLUME = 40;
static const int VOLUME_MIN = 0, VOLUME_MAX = 100, SPEED_MIN = 10, SPEED_MAX = 300;
static const float MUSIC_FINE_MAX = 20.0f, MUSIC_FINE_TRACK = 0.8f;

// Share forward and inverse music mappings between mouse input and drawing.
inline float MusicSliderPosition(float percent) {
    return percent <= MUSIC_FINE_MAX ? percent / MUSIC_FINE_MAX * MUSIC_FINE_TRACK :
        MUSIC_FINE_TRACK + (percent - MUSIC_FINE_MAX) / (VOLUME_MAX - MUSIC_FINE_MAX) * (1 - MUSIC_FINE_TRACK);
}

inline float MusicSliderVolume(float position) {
    return position <= MUSIC_FINE_TRACK ? position / MUSIC_FINE_TRACK * MUSIC_FINE_MAX :
        MUSIC_FINE_MAX + (position - MUSIC_FINE_TRACK) / (1 - MUSIC_FINE_TRACK) * (VOLUME_MAX - MUSIC_FINE_MAX);
}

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
static const uint SOUND_START = 1, SOUND_MOVE = 2, SOUND_TURN = 4, SOUND_APPLE = 8;
static const uint SOUND_BONUS = 16, SOUND_SHED = 32, SOUND_RIPEN = 64, SOUND_EAT_SKIN = 128;
static const uint SOUND_PAUSE = 256, SOUND_RESUME = 512, SOUND_RESET = 1024, SOUND_LOST = 2048;
static const uint SOUND_COUNT = 12, SOUND_ALL = (1u << SOUND_COUNT) - 1;

// The header and grid each have read and write views of one allocation.
// The heap order feeds one descriptor table: two UAVs followed by seven SRVs.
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
    uint soundOff;
    int volumeOffset; // Percentage points relative to full volume.
    int speedOffset; // Percentage points relative to normal speed.
    int musicOffset; // Percentage points relative to the default music volume.
};

// The first structured view covers just this header.
struct Game {
    uint mode;
    uint head;
    uint direction;
    uint length;
    uint appleCount;
    uint score;
    uint best;
    uint seed;
    uint elapsedUnits; // Simulation time in hundredths of a millisecond.
    uint turn1;
    uint turn2;
    uint eatenCell;
    uint eatenMs;
    uint lostMs;
    uint redEaten;
    uint shedCount;
    uint soundEvents;
    uint soundColumns[SOUND_COUNT]; // Last emitting column for each event in this dispatch.
};

#ifdef __cplusplus
// The grid follows the header in the same GPU buffer and CPU readback.
struct GameState {
    Game header;
    uint cells[CELL_COUNT]; // Empty, live age, apple, solid skin or edible skin.
};

struct SoundEvents {
    uint events = 0;
    float pans[SOUND_COUNT]{};
};

static_assert(sizeof(Frame) == 17 * sizeof(uint));
static_assert(sizeof(Game) == (17 + SOUND_COUNT) * sizeof(uint));
static_assert(sizeof(GameState) == (17 + SOUND_COUNT + CELL_COUNT) * sizeof(uint));
} // namespace snake
#else
ConstantBuffer<Frame> frame : register(b0);
#endif

#endif
