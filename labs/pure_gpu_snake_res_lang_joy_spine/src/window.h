#pragma once

#include "gpu.h"
#include "progress.h"
#include "gamepads.h"

#include <array>
#include <chrono>
#include <cmath>
#include <deque>
#include <filesystem>

namespace snake {

enum class SliderScale { Centered, Logarithmic, Music, Grass };
struct Slider {
    // Frame offsets are relative to the shader origin, independent of the user defaults.
    int x, y, half, minimum, maximum, origin, defaultValue;
    int Frame::*offset;
    const wchar_t* section;
    const wchar_t* key;
    SliderScale scale;
};
inline constexpr std::array<Slider, 6> sliders{{
    {SLIDER_X, SCENE_Y, SLIDER_HALF, BRIGHTNESS_MIN, BRIGHTNESS_MAX, 100, 100, &Frame::brightnessOffset,
     L"Display", L"ScenePercent", SliderScale::Logarithmic},
    {SLIDER_X, VOLUME_Y, SLIDER_HALF, VOLUME_MIN, EFFECTS_VOLUME_MAX, 100, 100, &Frame::volumeOffset,
     L"Audio", L"VolumePercent", SliderScale::Centered},
    {SLIDER_X, SPEED_Y, SLIDER_HALF, SPEED_MIN, SPEED_MAX, 100, DEFAULT_SPEED, &Frame::speedOffset,
     L"Game", L"SpeedPercent", SliderScale::Centered},
    {SLIDER_X, MUSIC_Y, SLIDER_HALF, VOLUME_MIN, VOLUME_MAX, DEFAULT_MUSIC_VOLUME, DEFAULT_MUSIC_VOLUME, &Frame::musicOffset,
     L"Audio", L"MusicPercent", SliderScale::Music},
    {SLIDER_X, GRASS_Y, SLIDER_HALF, 0, MAX_GRASS, DEFAULT_GRASS, DEFAULT_GRASS, &Frame::grassOffset,
     L"Display", L"GrassCount", SliderScale::Grass},
    {SLIDER_X, GRASS_SCALE_Y, SLIDER_HALF, GRASS_SCALE_MIN, GRASS_SCALE_MAX, DEFAULT_GRASS_SCALE, DEFAULT_GRASS_SCALE,
     &Frame::grassScaleOffset, L"Display", L"GrassScalePercent", SliderScale::Centered},
}};

struct FrameRate {
    using Clock = std::chrono::steady_clock;
    Clock::time_point start;
    uint frames = 0;
    uint fps = 0;

    void presented(Clock::time_point now) {
        ++frames;
        const auto elapsed = now - start;
        if (elapsed < std::chrono::milliseconds(250)) return;
        fps = static_cast<uint>(std::lround(frames / std::chrono::duration<double>(elapsed).count()));
        start = now;
        frames = 0;
    }
};

inline void advanceClock(Frame& frame, uint elapsed, uint mode, uint level) {
    // Keep input repeat timing independent of the frozen animation clock.
    frame.deltaMs = std::min(elapsed, MAX_FRAME_MS);
    if (ClockFrozen(mode) || (mode == PLAYING && (frame.actions & ACTION_START))) return;
    frame.timeMs += elapsed;
    frame.flowPhase = AdvanceFlow(frame.flowPhase, frame.deltaMs, frame.flowOffset, level);
}

inline bool rewindGame(Progress& progress, Gpu& gpu) {
    if (!progress.undo()) return false;
    gpu.restoreState(progress.state());
    return true;
}

struct TurnBuffer {
    std::deque<uint> pending;
    uint queued = 0;

    void observe(const Game& game) {
        queued = game.mode == PLAYING && !game.safety ? game.turnState & TURN_COUNT_MASK : 0;
    }

    void prepare(Frame& frame) {
        if (frame.actions & (ACTION_RESET | ACTION_BLUR | ACTION_START | ACTION_SPACE | ACTION_ESCAPE | ACTION_UNDO | ACTION_SAFETY)) {
            pending.clear();
            queued = 0;
        }
        if (frame.direction < NONE) pending.push_back(frame.direction);
        frame.direction = NONE;
        // Reserve one slot per frame whose readback may still be in flight.
        if (!pending.empty() && queued + Gpu::bufferCount < TURN_CAPACITY) {
            frame.direction = pending.front();
            pending.pop_front();
        }
    }
};

// Traverse the visible columns in reading order. Slider Y values are unique
// and outside the hit-ID range used by the clickable actions.
inline constexpr uint menuItems[] = {
    RESET_HIT, 5, SCENE_Y, SPEED_Y, VOLUME_Y, MUSIC_Y, GRASS_Y, GRASS_SCALE_Y,
    11, 7, 12, 13, EXIT_HIT, DEFAULTS_HIT
};

inline constexpr size_t rightColumn = 8;
inline constexpr size_t rightRows = std::size(menuItems) - rightColumn;

// Window state and callbacks exercised directly by the display smoke tests.
extern Frame input;
extern bool captureRequested;
extern std::filesystem::path settingsPath;
extern bool panelOpen;
void syncMode(HWND window, uint mode);
extern int* draggedOffset;
extern bool previewPending;
extern uint lastPreviewMs;
extern uint mouseDirection;
extern bool mouseUndoHeld;
extern bool confirmPending;
extern uint dialogChoice;

bool takeVolumePreview(uint now);
int thumbPosition(const Slider& slider, int offset);
void saveSetting(const wchar_t* section, const wchar_t* key, int value);
uint loadLanguage(LANGID system);
int readOffset(const Slider& slider);
void loadDisplaySettings(Frame& frame);
void loadPlaySettings(Frame& frame);
bool undoHeld();
uint pauseView();
bool undoDue(const Frame& frame);
void activateItem(HWND hwnd, uint hit);
LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM key, LPARAM flags);
Frame gameFrame(HWND window, PadInput pad);

void smokeDisplay(HWND window, Gpu& gpu);

} // namespace snake
