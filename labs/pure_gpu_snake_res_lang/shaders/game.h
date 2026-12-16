#ifndef SNAKE_GAME_H
#define SNAKE_GAME_H

// One definition of the GPU memory layout, compiled by both C++ and DXC.
// Keep fields 32-bit. In particular, C++ bool and HLSL bool differ in size.
#ifdef __cplusplus
#include <cstdint>
namespace snake {
using uint = std::uint32_t;
#endif

static const uint COLS = 33, ROWS = 17, CELL_COUNT = COLS * ROWS;
static const uint CANVAS_W = 1280, CANVAS_H = 800;
static const uint CELL_SIZE = 36, START_X = COLS / 2;
static const uint BOARD_X = (CANVAS_W - COLS * CELL_SIZE) / 2;
static const uint BOARD_Y = 416 - ROWS * CELL_SIZE / 2, BOARD_BORDER = 6;
static const uint FOOTER_Y = BOARD_Y + ROWS * CELL_SIZE + BOARD_BORDER;
static const uint MOVE_PERIOD_MS = 150, MAX_FRAME_MS = 50;
static const uint INITIAL_LENGTH = 10, SHED_LENGTH = 25, SKIN_DELAY = 20;
static const uint HISTORY_LIMIT = 1000;
inline uint ShedLength(uint sheds) { return SHED_LENGTH + 5 * sheds; }
// Skin stores 9 bits of age, 4 links, 10 countdown bits and a 5-bit shell ID.
static const uint CELL_KIND_MASK = 0xe0000000u, APPLE_CELL = 0x20000000u;
static const uint SKIN_CELL = 0x40000000u, ROTTEN_CELL = 0x60000000u;
static const uint TREE_CELL = 0x80000000u;
static const uint WHITE = 0, GREEN = 1, BLUE = 2, PURPLE = 3, ORANGE = 4, RED = 5;
static const uint GREEN_APPLE = APPLE_CELL | GREEN;
static const uint POPUP_COUNT = 24, POPUP_MS = 720;
struct ScorePopup {
    uint cell;
    uint level;
    uint timeMs;
};
static const uint TREE_PERIOD = 5, TREE_RADIUS = 1, FRUIT_RADIUS = TREE_RADIUS + 2;
static const uint SKIN_AGE_MASK = 1023u, LINK_SHIFT = 10, SKIN_LINK_MASK = 15u << LINK_SHIFT;
static const uint DECAY_SHIFT = 14, DECAY_MASK = 1023u << DECAY_SHIFT, ID_SHIFT = 24;
static const uint SKIN_ID_MASK = 31u << ID_SHIFT;
inline uint Decay(uint value) { return (value & DECAY_MASK) >> DECAY_SHIFT; }
// Brightness is logarithmic; music reserves most of its track for quiet levels.
static const int SLIDER_X = 450, SLIDER_HALF = 144, DEFAULT_MUSIC_VOLUME = 40;
static const int SCENE_Y = 305, GLOW_Y = 380, SPEED_Y = 455, VOLUME_Y = 530, MUSIC_Y = 605;
static const int VOLUME_MIN = 0, VOLUME_MAX = 100, SPEED_MIN = 10, SPEED_MAX = 300;
static const uint MOVE_PERIOD_UNITS = MOVE_PERIOD_MS * 100;
inline uint MovementUnits(uint deltaMs, int speedOffset) {
    int percent = 100 + speedOffset;
    percent = percent < SPEED_MIN ? SPEED_MIN : percent > SPEED_MAX ? SPEED_MAX : percent;
    return (deltaMs < MAX_FRAME_MS ? deltaMs : MAX_FRAME_MS) * uint(percent);
}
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

static const int GLOW_MIN = 0, GLOW_MAX = 200;
static const int BRIGHTNESS_MIN = 10, BRIGHTNESS_MAX = 1000;
// HDR calibration for the adjustable scene and fixed snake rim.
static const int BASE_SCENE_PERCENT = 219, BASE_RIM_PERCENT = 20;
static const uint READY = 0, PLAYING = 1, PAUSED = 2, LOST = 3, WON = 4;
static const uint RIGHT = 0, DOWN = 1, LEFT = 2, UP = 3, NONE = 4;
static const uint ACTION_INIT = 1, ACTION_RESET = 2, ACTION_SPACE = 4, ACTION_BLUR = 8;
static const uint ACTION_SAFETY = 64, ACTION_UNDO = 128;
static const uint ACTION_TOGGLE_HDR = 16, ACTION_CHECK_DISPLAY = 32;
static const uint HDR_OFF = 0, HDR_ON = 1, HDR_UNAVAILABLE = 2;
static const uint COPY_OK = 1, COPY_FAILED = 2;
static const uint JXR_SAVED = 4, SAVE_FAILED = 8, PNG_SAVED = 16;
static const uint SOUND_START = 1, SOUND_MOVE = 2, SOUND_TURN = 4, SOUND_APPLE = 8;
static const uint SOUND_BONUS = 16, SOUND_SHED = 32, SOUND_RIPEN = 64;
static const uint SOUND_PAUSE = 256, SOUND_RESUME = 512, SOUND_RESET = 1024, SOUND_LOST = 2048;
static const uint SOUND_BLOCK = 4096, SOUND_COLUMNS = 13;
static const uint SOUND_COUNT = SOUND_COLUMNS + RED - GREEN, SOUND_ALL = (1u << SOUND_COUNT) - 1;
// Keep the saved column layout. Blue through red reuse the white pickup column.
inline uint AppleIndex(uint level) {
    return level == WHITE ? 3u : level == GREEN ? 7u : SOUND_COLUMNS + level - BLUE;
}
inline uint AppleSound(uint level) {
    return 1u << AppleIndex(level);
}
inline uint SoundColumn(uint index) { return index < SOUND_COLUMNS ? index : 3u; }

// The header and grid each have read and write views of one allocation.
// The heap order feeds one descriptor table: two UAVs followed by eight SRVs.
static const uint STATE_UAV = 0, CELLS_UAV = 1;
static const uint STATE_SRV = 2, CELLS_SRV = 3;

// Both hit testing and rendering use these logical canvas rectangles.
static const uint FOOTER_COUNT = 14;
static const uint KEY_X[FOOTER_COUNT] = {48, 124, 200, 276, 680, 680, 680, 680,
                                          536, 680, 680, 680, 680, 1128};
static const uint KEY_WIDTH[FOOTER_COUNT] = {60, 60, 60, 60, 300, 300, 300, 300,
                                              176, 300, 300, 300, 300, 112};
static const uint KEY_Y[FOOTER_COUNT] = {737, 737, 737, 737, 260, 308, 356, 404,
                                          737, 452, 500, 548, 596, 737};
static const uint LANG_EN = 0, LANG_ZH = 1;
static const uint FLAG_CN = FOOTER_COUNT + 1, FLAG_US = FOOTER_COUNT + 2;
static const int CN_X = 471, US_X = 565, FLAG_Y = 61;
static const int FLAG_HALF_W = 36, FLAG_HALF_H = 23;
inline uint FlagHit(int x, int y) {
    if (y < FLAG_Y - FLAG_HALF_H - 5 || y >= FLAG_Y + FLAG_HALF_H + 5) return 0;
    int w = FLAG_HALF_W + 5;
    if (x >= CN_X - w && x < CN_X + w) return FLAG_CN;
    if (x >= US_X - w && x < US_X + w) return FLAG_US;
    return 0;
}
static const uint SPACE_HIT = 9;
inline bool ResumeHit(int x, int y) {
    return x >= 724 && x < 980 && y >= 188 && y < 228;
}
inline uint KeyHit(int x, int y, bool paused) {
    if (paused && ResumeHit(x, y)) return SPACE_HIT;
    for (uint i = 0; i < FOOTER_COUNT; ++i) {
        int top = int(KEY_Y[i]);
        if (top < int(FOOTER_Y) && !paused) continue;
        if (x >= int(KEY_X[i]) && x < int(KEY_X[i] + KEY_WIDTH[i]) && y >= top && y < top + 34)
            return i + 1;
    }
    return 0;
}

static const uint PAUSE_NORMAL = 0, PAUSE_REWIND = 1, PAUSE_BRIGHTNESS = 2;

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
    int glowOffset;
    uint captureStatus;
    uint fps;
    uint soundOff;
    int volumeOffset; // Percentage points relative to full volume.
    int speedOffset; // Percentage points relative to normal speed.
    int musicOffset; // Percentage points relative to the default music volume.
    uint hover;
    uint saveError;
    uint heldDirection; // Zero when released, otherwise direction plus one.
    uint language;
    uint pauseView;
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
    uint safety;
    uint undoCount;
    uint eatenCell;
    uint eatenMs;
    uint lostMs;
    uint whiteEaten;
    uint shedCount;
    uint treeCenter;
    uint treeSteps;
    uint blocked;
    uint moving;
    uint popupCursor;
    ScorePopup popups[POPUP_COUNT];
    uint soundEvents;
    uint soundColumns[SOUND_COLUMNS]; // Last emitting column for each event in this dispatch.
};

#ifdef __cplusplus
// The grid follows the header in the same GPU buffer and CPU readback.
struct GameState {
    Game header;
    uint cells[CELL_COUNT]; // Empty, live age, apple, tree, solid skin or edible skin.
};

struct SoundEvents {
    uint events = 0;
    float pans[SOUND_COUNT]{};
};

static_assert(MAX_FRAME_MS * SPEED_MAX <= MOVE_PERIOD_MS * 100);
static_assert(CELL_COUNT - 9 - INITIAL_LENGTH <= SKIN_AGE_MASK);
static_assert(sizeof(Frame) == 22 * sizeof(uint));
static_assert(sizeof(Game) == (22 + 3 * POPUP_COUNT + SOUND_COLUMNS) * sizeof(uint));
static_assert(sizeof(GameState) == (22 + 3 * POPUP_COUNT + SOUND_COLUMNS + CELL_COUNT) * sizeof(uint));
} // namespace snake
#else
ConstantBuffer<Frame> frame : register(b0);
#endif

#endif
