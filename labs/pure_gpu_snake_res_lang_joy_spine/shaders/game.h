#ifndef SNAKE_GAME_H
#define SNAKE_GAME_H

// One definition of the GPU memory layout, compiled by both C++ and DXC.
// Keep fields 32-bit. In particular, C++ bool and HLSL bool differ in size.
#ifdef __cplusplus
#include <cmath>
#include <cstdint>
namespace snake {
using uint = std::uint32_t;
#endif

static const uint COLS = 33, ROWS = 17, CELL_COUNT = COLS * ROWS;
static const uint CANVAS_W = 1280, CANVAS_H = 800;
static const uint CELL_SIZE = 36, START_X = COLS / 2;
// The foliage field extends one cell past each board edge; the board is a crop.
static const uint GRASS_MARGIN = CELL_SIZE, GRASS_COLS = COLS + 2, GRASS_ROWS = ROWS + 2;
static const uint GRASS_W = GRASS_COLS * CELL_SIZE, GRASS_H = GRASS_ROWS * CELL_SIZE;
static const uint BOARD_X = (CANVAS_W - COLS * CELL_SIZE) / 2;
static const uint BOARD_Y = 416 - ROWS * CELL_SIZE / 2, BOARD_BORDER = 6;
static const uint FOOTER_Y = BOARD_Y + ROWS * CELL_SIZE + BOARD_BORDER;
// A tile has a one-pixel grid near the contour and a coarser outer skirt.
static const uint FIELD_TILE = 160, FIELD_COLS = 12, FIELD_SIZE = FIELD_TILE * FIELD_COLS;
static const uint FIELD_TAIL = 40, FIELD_BODY = 48, FIELD_APPLE = 53, FIELD_SKIN = 77;
static const uint FIELD_REACH = 4, FIELD_STRIDE = 1 + (2 * FIELD_REACH + 1) * (2 * FIELD_REACH + 1);
inline uint SkinField(uint links, uint broken) {
    uint first = links & (~links + 1u);
    return FIELD_SKIN + 4 * links + uint((broken & first) != 0) + 2 * uint((broken & ~first) != 0);
}
inline uint ShellHash(uint x, uint y, uint seed) {
    uint h = x * 0x9e3779b9u ^ y * 0x85ebca6bu ^ seed;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    return h & 255u;
}
static const uint MOVE_PERIOD_MS = 150, MAX_FRAME_MS = 50;
static const uint INITIAL_LENGTH = 5, SHED_LENGTH = 10, SKIN_DELAY = 20;
static const uint HISTORY_LIMIT = 1000;
// Each shed starts the next goal two segments higher: 10, 12, 14, ...
inline uint ShedLength(uint sheds) { return SHED_LENGTH + 2 * sheds; }
// Skin stores 10 bits of age, 4 links, 10 countdown bits and a 5-bit shell ID.
static const uint CELL_KIND_MASK = 0xe0000000u, APPLE_CELL = 0x20000000u;
static const uint SKIN_CELL = 0x40000000u, ROTTEN_CELL = 0x60000000u;
static const uint TREE_CELL = 0x80000000u;
static const uint WHITE = 0, GREEN = 1, BLUE = 2, PURPLE = 3, ORANGE = 4, RED = 5;
static const uint EVOLUTION_MS = 800;
// Level counts sheds inside the current stage. Every fixed stage clears at its
// own shed goal; the seventh stage is endless and never clears.
inline uint SnakeLevel(uint sheds) { return sheds + 1; }
// A fixed stage clears after one more shed than the stage before it: 2, 3, 4,
// 5, 6 and 7 sheds, which is level 3 through 8. The seventh stage is endless.
inline uint StageSheds(uint stage) { return stage < 1 ? 2 : stage + 1; }
static const uint FIXED_STAGES = 6, STAGE_COUNT = FIXED_STAGES + 1;
inline bool EndlessStage(uint stage) { return stage >= STAGE_COUNT; }
// Stage N wears skin N. The endless stage keeps the full spectrum skin, so
// level ups show up as a wider, brighter and faster halo instead.
inline uint PaintLevel(uint stage) { return EndlessStage(stage) ? 10 : (stage ? stage : 1); }
inline bool StageCleared(uint stage, uint level) {
    return !EndlessStage(stage) && level > StageSheds(stage);
}
// Clearing a stage adds one apple tree to the next one.
static const uint TREE_MAX = 7;
inline uint TreeCount(uint stage) {
    return stage < 1 ? 1 : stage > TREE_MAX ? TREE_MAX : stage;
}
// The endless halo: width in cells and brightness gain both grow with the level.
inline float HaloWidth(uint stage, uint level) {
    if (!EndlessStage(stage)) return 0;
    float wide = 1.0f + 0.25f * float(level > 0 ? level - 1 : 0);
    return wide > 5.5f ? 5.5f : wide;
}
inline uint HaloGain(uint stage, uint level) {
    return EndlessStage(stage) ? 9 + (level > 0 ? level : 1) : 0;
}
static const uint GREEN_APPLE = APPLE_CELL | GREEN;
static const uint POPUP_COUNT = 24, POPUP_MS = 720;
struct ScorePopup {
    uint cell;
    uint level;
    uint timeMs;
};
static const uint TREE_PERIOD = 5, TREE_RADIUS = 1, FRUIT_RADIUS = TREE_RADIUS + 2;
// Trunk centres must be farther apart than this in Chebyshev distance, which
// leaves two clear cells between neighbouring 3x3 footprints.
static const uint TREE_SPACING = 2 * TREE_RADIUS + 2;
static const uint SKIN_AGE_MASK = 1023u, LINK_SHIFT = 10, SKIN_LINK_MASK = 15u << LINK_SHIFT;
static const uint DECAY_SHIFT = 14, DECAY_MASK = 1023u << DECAY_SHIFT, ID_SHIFT = 24;
static const uint SKIN_ID_MASK = 31u << ID_SHIFT;
inline uint Decay(uint value) { return (value & DECAY_MASK) >> DECAY_SHIFT; }
// Brightness is logarithmic; music reserves most of its track for quiet levels.
static const int SLIDER_X = 460, SLIDER_HALF = 160, DEFAULT_MUSIC_VOLUME = 20;
static const int MENU_TOP = 279, MENU_STEP = 60;
static const int SLIDER_STEP = MENU_STEP, SCENE_Y = MENU_TOP + 2 * MENU_STEP + 11, SPEED_Y = SCENE_Y + SLIDER_STEP;
static const int VOLUME_Y = SPEED_Y + SLIDER_STEP, MUSIC_Y = VOLUME_Y + SLIDER_STEP;
// The meadow is a fixed landscape feature now: the count never changes and only
// the stage and level decide how large the plants grow. The frame still carries
// offsets relative to these origins so the rendering tests can vary both.
static const int DEFAULT_GRASS = 20000, MAX_GRASS = 100000;
static const int DEFAULT_GRASS_SCALE = 800, GRASS_SCALE_MIN = 10, GRASS_SCALE_MAX = 3000;
// The six fixed stages ramp the plants from 20% by 80 percentage points per
// stage (20%, 100%, 180%, 260%, 340%, 420%). The endless stage keeps its own
// ramp: 300% plus 10% for every level up to the 800% ceiling.
static const int GRASS_SCALE_START = 20, GRASS_SCALE_STAGE_STEP = 80;
static const int GRASS_SCALE_ENDLESS_START = 420, GRASS_ENDLESS_STEP = 20;
inline int GrassScaleForStage(uint stage, uint level) {
    if (EndlessStage(stage)) {
        int grown = GRASS_SCALE_ENDLESS_START + GRASS_ENDLESS_STEP * int(level > 0 ? level - 1 : 0);
        return grown < DEFAULT_GRASS_SCALE ? grown : DEFAULT_GRASS_SCALE;
    }
    uint step = stage > 0 ? stage - 1 : 0;
    if (step > FIXED_STAGES) step = FIXED_STAGES;
    return GRASS_SCALE_START + GRASS_SCALE_STAGE_STEP * int(step);
}
static const int EFFECT_MAX = 200;
// A tenth of baseline speed is one step, including fractional slider settings.
static const uint FLOW_PERIOD = 10000 * 1000;
// The endless stage also speeds the spectrum up, up to six times the base rate.
inline uint FlowSteps(uint stage, uint level) {
    uint steps = EndlessStage(stage) ? 10 + (level > 0 ? level - 1 : 0) : 10;
    return steps > 60 ? 60 : steps;
}
inline uint AdvanceFlow(uint phase, uint ms, int offset, uint steps) {
    return (phase + ms * uint(100 + offset) * steps) % FLOW_PERIOD;
}
static const int VOLUME_MIN = 0, VOLUME_MAX = 100, SPEED_MIN = 10, SPEED_MAX = 200;
// Pace follows the meadow's shape: the six fixed stages step from half speed to
// full speed, then the endless stage adds one point per level up to the ceiling.
// The slider is a multiplier from 0.10x to 2.00x on top of that pace, and the
// combined result stops at PACE_MAX, the fastest the fixed-tick accumulator allows.
static const int PACE_MAX = 300;
static const int SPEED_START = 50, SPEED_STAGE_TOP = 100, SPEED_ENDLESS_STEP = 1;
inline int StageSpeedPercent(uint stage, uint level) {
    if (EndlessStage(stage)) {
        int grown = SPEED_STAGE_TOP + SPEED_ENDLESS_STEP * int(level > 0 ? level - 1 : 0);
        return grown < PACE_MAX ? grown : PACE_MAX;
    }
    uint step = stage > 0 ? stage - 1 : 0;
    if (step > FIXED_STAGES) step = FIXED_STAGES;
    return SPEED_START + (SPEED_STAGE_TOP - SPEED_START) * int(step) / int(FIXED_STAGES);
}
static const uint MOVE_PERIOD_UNITS = MOVE_PERIOD_MS * 100;
// Manual movement and rewind both allow at least one normal interval for release.
// A zero pace keeps the slider's own percent, which is what tests and the rewind
// repeat ask for; the game passes the stage and level pace in percent.
inline uint MovementUnits(uint deltaMs, int speedOffset, bool firstRepeat, uint pace) {
    if (firstRepeat && speedOffset > 0) speedOffset = 0;
    int percent = (100 + speedOffset) * int(pace ? pace : 100u) / 100;
    percent = percent < SPEED_MIN ? SPEED_MIN : percent > PACE_MAX ? PACE_MAX : percent;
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

// Use a quadratic upper range to keep small changes near 1,000 accessible.
inline float GrassSliderPosition(float count) {
    if (count <= DEFAULT_GRASS) return count / DEFAULT_GRASS - 1;
#ifdef __cplusplus
    using std::sqrt;
#endif
    return sqrt((count - DEFAULT_GRASS) / (MAX_GRASS - DEFAULT_GRASS));
}

inline float GrassSliderCount(float position) {
    return DEFAULT_GRASS + (position <= 0 ? position * DEFAULT_GRASS :
        position * position * (MAX_GRASS - DEFAULT_GRASS));
}

static const int DEFAULT_RADIUS = 71, DEFAULT_GLOW_POWER = 17, DEFAULT_SPEED = 100;
static const int DEFAULT_FLOW = 200, FLOW_MAX = 400, EFFECTS_VOLUME_MAX = 200;

// Normalized distance from the default, with a separate range on each side.
inline float CenteredPosition(float value, float low, float center, float high) {
    return (value - center) / (value < center ? center - low : high - center);
}

inline float CenteredValue(float position, float low, float center, float high) {
    return center + position * (position < 0 ? center - low : high - center);
}

static const int GLOW_MIN = 0, GLOW_MAX = 200;
static const int BRIGHTNESS_MIN = 10, BRIGHTNESS_MAX = 1000;
// HDR calibration for the adjustable scene and fixed snake rim.
static const int BASE_SCENE_PERCENT = 219, BASE_RIM_PERCENT = 20;
static const uint READY = 0, PLAYING = 1, PAUSED = 2, LOST = 3, WON = 4, FROZEN = 5, FROZEN_MENU = 6;
static const uint ENDING = 7;
inline bool MenuOpen(uint mode) { return mode == PAUSED || mode == FROZEN_MENU; }
inline bool ClockFrozen(uint mode) { return mode == FROZEN || mode == FROZEN_MENU; }
inline bool UsesSpaceKey(uint mode) { return mode == READY || mode == LOST || mode == WON || mode == ENDING; }
static const uint TURN_CAPACITY = 14, TURN_COUNT_MASK = 15;
static const uint RIGHT = 0, DOWN = 1, LEFT = 2, UP = 3, NONE = 4;
static const uint ACTION_INIT = 1, ACTION_RESET = 2, ACTION_SPACE = 4, ACTION_BLUR = 8;
static const uint ACTION_SAFETY = 64, ACTION_UNDO = 128;
static const uint ACTION_START = 256, ACTION_ESCAPE = 512;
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
static const uint FOOTER_COUNT = 13;
// A, W, S, D share a three-column grid with W directly above S.
static const int FOOTER_CENTER = (FOOTER_Y + CANVAS_H) / 2, ACTION_TOP = FOOTER_CENTER - 17;
static const uint MOVE_SIZE = 26, MOVE_TOP = FOOTER_CENTER - MOVE_SIZE, MOVE_BOTTOM = FOOTER_CENTER;
static const uint MOVE_LEFT = 54, MOVE_MIDDLE = MOVE_LEFT + MOVE_SIZE;
static const int PAD_X = MOVE_MIDDLE + MOVE_SIZE / 2, PAD_RADIUS = 26, PAD_ARM = 10;

// Match the four footer direction IDs. The central hub is neutral.
inline uint PadHit(int x, int y) {
    int dx = x - PAD_X, dy = y - FOOTER_CENTER;
    int ax = dx < 0 ? -dx - 1 : dx, ay = dy < 0 ? -dy - 1 : dy;
    int along = ax > ay ? ax : ay, across = ax > ay ? ay : ax;
    if (along < PAD_ARM || along >= PAD_RADIUS || across >= PAD_ARM ||
        along + across >= PAD_RADIUS + PAD_ARM - 3) return 0;
    return ax > ay ? (dx < 0 ? 1 : 4) : (dy < 0 ? 2 : 3);
}
static const int MENU_LEFT = 170, FREEZE_LEFT = 340, FULLSCREEN_LEFT = 540;
static const int SHOT_LEFT = 730, REWIND_LEFT = 920, FOOTER_RIGHT = 1260;
static const uint KEY_X[FOOTER_COUNT] = {
    MOVE_LEFT, MOVE_MIDDLE, MOVE_MIDDLE, MOVE_MIDDLE + MOVE_SIZE, 300, REWIND_LEFT, 700,
    SHOT_LEFT, MENU_LEFT, 300, 700, 700, 700
};
static const uint KEY_WIDTH[FOOTER_COUNT] = {
    MOVE_SIZE, MOVE_SIZE, MOVE_SIZE, MOVE_SIZE, 320, FOOTER_RIGHT - REWIND_LEFT, 280,
    REWIND_LEFT - SHOT_LEFT, FREEZE_LEFT - MENU_LEFT, 320, 280, 280, 280
};
static const uint ROW_TOP = MENU_TOP - 17;
static const uint KEY_Y[FOOTER_COUNT] = {
    MOVE_BOTTOM, MOVE_TOP, MOVE_BOTTOM, MOVE_BOTTOM, ROW_TOP + MENU_STEP, ACTION_TOP, ROW_TOP + MENU_STEP, ACTION_TOP,
    ACTION_TOP, ROW_TOP, ROW_TOP, ROW_TOP + 2 * MENU_STEP, ROW_TOP + 3 * MENU_STEP
};
static const uint LANG_EN = 0, LANG_ZH = 1;
static const uint FLAG_CN = FOOTER_COUNT + 1, FLAG_US = FOOTER_COUNT + 2;
static const int CN_X = 1138, US_X = 1210, FLAG_Y = 52;
static const int FLAG_HALF_W = 27, FLAG_HALF_H = 18;
inline uint FlagHit(int x, int y) {
    if (y < FLAG_Y - FLAG_HALF_H - 5 || y >= FLAG_Y + FLAG_HALF_H + 5) return 0;
    int w = FLAG_HALF_W + 5;
    if (x >= CN_X - w && x < CN_X + w) return FLAG_CN;
    if (x >= US_X - w && x < US_X + w) return FLAG_US;
    return 0;
}
static const uint UNDO_HIT = 6;
static const uint SHOT_HIT = 8, PRIMARY_HIT = 9, RESET_HIT = 10, DEFAULTS_HIT = FOOTER_COUNT + 3;
inline bool FooterShortcut(uint hit) { return hit == SHOT_HIT || hit == UNDO_HIT; }
static const int EXIT_X = 840, EXIT_Y = MENU_TOP + 4 * MENU_STEP;
static const int DEFAULTS_X = EXIT_X, DEFAULTS_Y = EXIT_Y + MENU_STEP;
static const uint EXIT_HIT = DEFAULTS_HIT + 1, CANCEL_HIT = EXIT_HIT + 1, ACCEPT_HIT = EXIT_HIT + 2;
static const int CANCEL_X = 505, ACCEPT_X = 775, CHOICE_Y = 484;
static const int CHOICE_HALF_W = 116, CHOICE_HALF_H = 29;
inline uint DialogHit(int x, int y) {
    if (y < CHOICE_Y - CHOICE_HALF_H || y >= CHOICE_Y + CHOICE_HALF_H) return 0;
    if (x >= CANCEL_X - CHOICE_HALF_W && x < CANCEL_X + CHOICE_HALF_W) return CANCEL_HIT;
    if (x >= ACCEPT_X - CHOICE_HALF_W && x < ACCEPT_X + CHOICE_HALF_W) return ACCEPT_HIT;
    return 0;
}
inline bool MenuButtonHit(int x, int y, int cx, int cy) {
    return x >= cx - 140 && x < cx + 140 && y >= cy - 21 && y < cy + 21;
}
static const uint CONFIRM_HIT = ACCEPT_HIT + 1, FREEZE_HIT = CONFIRM_HIT + 1;
static const uint FULLSCREEN_HIT = FREEZE_HIT + 1;
inline bool ShowFreeze(uint mode) { return mode == PLAYING || mode == FROZEN; }
// Share the available space equally when the freeze action is hidden.
inline int FullscreenLeft(uint mode) { return ShowFreeze(mode) ? FULLSCREEN_LEFT : MENU_LEFT + (REWIND_LEFT - MENU_LEFT) / 3; }
inline int ShotLeft(uint mode) { return ShowFreeze(mode) ? SHOT_LEFT : REWIND_LEFT - (REWIND_LEFT - MENU_LEFT) / 3; }
inline uint FooterHit(int x, int y, uint mode) {
    if (y >= ACTION_TOP && y < ACTION_TOP + 34 && x >= MENU_LEFT && x < FOOTER_RIGHT) {
        if (x < FREEZE_LEFT) return PRIMARY_HIT;
        if (x < FullscreenLeft(mode)) return ShowFreeze(mode) ? FREEZE_HIT : PRIMARY_HIT;
        if (x < ShotLeft(mode)) return FULLSCREEN_HIT;
        return x < REWIND_LEFT ? SHOT_HIT : UNDO_HIT;
    }
    return 0;
}
inline uint PauseHeaderHit(int x, int y, uint padHints) {
    if (x < (padHints ? 724 : 610) || x >= 996 || y < 188 || y >= 228) return 0;
    return x < 868 ? CONFIRM_HIT : PRIMARY_HIT;
}
inline uint KeyHit(int x, int y, bool paused) {
    if (paused && MenuButtonHit(x, y, EXIT_X, EXIT_Y)) return EXIT_HIT;
    if (paused && MenuButtonHit(x, y, DEFAULTS_X, DEFAULTS_Y)) return DEFAULTS_HIT;
    for (uint i = 0; i < FOOTER_COUNT; ++i) {
        int top = int(KEY_Y[i]);
        if (top < int(FOOTER_Y) && !paused) continue;
        if (x >= int(KEY_X[i]) && x < int(KEY_X[i] + KEY_WIDTH[i]) && y >= top && y < top + (i < 4 ? int(MOVE_SIZE) : 34))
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
    int glowOffset; // Food halo radius.
    int glowPowerOffset; // Food halo and reflection brightness.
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
    int flowOffset;
    int auraOffset;
    uint flowPhase; // Microseconds at the effective speed.
    uint padHints;
    uint dialogAction; // Pending confirmation hit ID or zero.
    int grassOffset; // Plant count relative to DEFAULT_GRASS.
    int grassScaleOffset; // Percentage points relative to the default plant size.
    uint menuFocus; // Action hit ID or slider track Y, zero outside pad navigation.
    uint pacePercent; // Stage and level pace; zero keeps the slider pace.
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
    uint shedCount; // Sheds inside the current stage, so level restarts on continue.
    uint stage; // 1 through STAGE_COUNT; the last one is endless.
    uint treeCount;
    uint treeTurn; // Reserved: the orchard refills per tree, kept for save layout.
    uint trees[TREE_MAX];
    uint treeSteps;
    // Safety stores the blocked key. Automatic play packs a 4-bit count
    // followed by 2-bit directions in arrival order, oldest first.
    uint turnState;
    uint moving; // 0 idle, 1 continuous movement, 2 waiting for the first manual repeat.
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
    uint shedLevel = 0;
    uint events = 0;
    float pans[SOUND_COUNT]{};
};

static_assert(MAX_FRAME_MS * PACE_MAX <= MOVE_PERIOD_MS * 100);
static_assert(CELL_COUNT - 9 - INITIAL_LENGTH <= SKIN_AGE_MASK);
static_assert(sizeof(Frame) == 32 * sizeof(uint));
static_assert(sizeof(Game) == (31 + 3 * POPUP_COUNT + SOUND_COLUMNS) * sizeof(uint));
static_assert(sizeof(GameState) == (31 + 3 * POPUP_COUNT + SOUND_COLUMNS + CELL_COUNT) * sizeof(uint));
} // namespace snake
#else
ConstantBuffer<Frame> frame : register(b0);
// A continuous spectrum travels from tail to head once every fourteen cells.
float PrismPhase(float path) {
    return path / 14.0 - float(frame.flowPhase) / FLOW_PERIOD;
}

float3 Prism(float phase) {
    float3 rgb = saturate(abs(frac(-phase + float3(0, 2.0 / 3, 1.0 / 3)) * 6 - 3) - 1);
    rgb = rgb * rgb * (3 - 2 * rgb);
    // Lift blue and violet so the dark side of the crystal stays visible.
    return lerp(float3(0.16, 0.24, 0.34), 1, rgb) + float3(0, 0.15, 0) * rgb.b * (1 - rgb.g);
}

uint Loop(uint count, uint fps) {
    return (frame.timeMs % (count * 1000)) * fps / 1000 % count;
}
uint AppleFrame() {
    return frame.timeMs % 3000 >= 2250 ? 12 + Loop(12, 16) : Loop(12, 12);
}
uint HeadFrame(uint mode, uint eatenCell, uint eatenMs, uint lostMs) {
    if (mode == LOST) return 24 + min(frame.timeMs - lostMs, 999u) * 16 / 1000;
    uint elapsed = frame.timeMs - eatenMs;
    if (eatenCell < CELL_COUNT && elapsed < 400) return 16 + elapsed / 50;
    return mode == READY ? Loop(8, 8) : 8 + Loop(8, 12);
}
#endif

#endif
