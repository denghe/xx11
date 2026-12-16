#include "gpu.h"
#include "progress.h"
#include "capture.h"
#include "audio.h"
#include "resource.h"
#include <imm.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <future>
#include <stdexcept>
#include <string_view>

namespace snake {

// Slider settings persist across frames. Game input is consumed once.
static Frame input{0, NONE};
// Keep the most recently pressed direction active until its own key is released.
static constexpr WPARAM moveKeys[] = {VK_RIGHT, VK_DOWN, VK_LEFT, VK_UP, 'D', 'S', 'A', 'W'};
static std::array<WPARAM, 8> heldKeys{};
static size_t heldCount = 0;

static void updateDirection(WPARAM key, bool down) {
    auto end = heldKeys.begin() + heldCount;
    auto it = std::find(heldKeys.begin(), end, key);
    if (it != end) {
        std::move(it + 1, end, it);
        --heldCount;
    }
    if (down) heldKeys[heldCount++] = key;
    input.heldDirection = 0;
    if (heldCount) {
        const auto latest = std::find(std::begin(moveKeys), std::end(moveKeys), heldKeys[heldCount - 1]);
        input.heldDirection = 1 + uint(latest - std::begin(moveKeys)) % 4;
        if (down) input.direction = input.heldDirection - 1;
    }
}

static bool captureRequested = false;
static constexpr DWORD windowStyle = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
static std::filesystem::path settingsPath;
static bool panelOpen = false;
static int* draggedOffset = nullptr;
static int grabOffset = 0;
static int initialOffset = 0;
static int initialThumb = 0;
static bool thumbMoved = false;
static uint draggedSlider = 0;
static bool previewPending = false;
static uint lastPreviewMs = 0;

static bool takeVolumePreview(uint now) {
    if (!previewPending) return false;
    if (input.soundOff || input.volumeOffset == -100 || !panelOpen) {
        previewPending = false;
        return false;
    }
    if (now - lastPreviewMs < 220) return false;
    previewPending = false;
    lastPreviewMs = now;
    return true;
}
enum class SliderScale { Centered, Linear, Logarithmic, Music };
struct Slider {
    // Frame offsets are relative to the shader origin, independent of the user defaults.
    int x, y, half, minimum, maximum, origin, defaultValue;
    int Frame::*offset;
    const wchar_t* section;
    const wchar_t* key;
    SliderScale scale;
};
static const std::array<Slider, 9> sliders{{
    {SLIDER_X, SCENE_Y, SLIDER_HALF, BRIGHTNESS_MIN, BRIGHTNESS_MAX, 100, 100, &Frame::brightnessOffset,
     L"Display", L"ScenePercent", SliderScale::Logarithmic},
    {SLIDER_X, GLOW_Y, SLIDER_HALF, GLOW_MIN, GLOW_MAX, 100, DEFAULT_RADIUS, &Frame::glowOffset,
     L"Display", L"AppleGlowPercent", SliderScale::Centered},
    {SLIDER_X, VOLUME_Y, SLIDER_HALF, VOLUME_MIN, EFFECTS_VOLUME_MAX, 100, 100, &Frame::volumeOffset,
     L"Audio", L"VolumePercent", SliderScale::Centered},
    {SLIDER_X, SPEED_Y, SLIDER_HALF, SPEED_MIN, SPEED_MAX, 100, DEFAULT_SPEED, &Frame::speedOffset,
     L"Game", L"SpeedPercent", SliderScale::Centered},
    {SLIDER_X, MUSIC_Y, SLIDER_HALF, VOLUME_MIN, VOLUME_MAX, DEFAULT_MUSIC_VOLUME, DEFAULT_MUSIC_VOLUME, &Frame::musicOffset,
     L"Audio", L"MusicPercent", SliderScale::Music},
    {SLIDER_X, FLOW_Y, SLIDER_HALF, 0, FLOW_MAX, 100, DEFAULT_FLOW, &Frame::flowOffset,
     L"Display", L"PrismSpeedPercent", SliderScale::Centered},
    {SLIDER_X, AURA_Y, SLIDER_HALF, 0, EFFECT_MAX, 100, 100, &Frame::auraOffset,
     L"Display", L"SnakeGlowPercent", SliderScale::Centered},
    {SLIDER_X, PREVIEW_Y, SLIDER_HALF, PREVIEW_MIN, PREVIEW_MAX, PREVIEW_MIN, 100, &Frame::previewOffset,
     L"Display", L"PreviewLevel", SliderScale::Linear},
    {SLIDER_X, GLOW_POWER_Y, SLIDER_HALF, GLOW_MIN, GLOW_MAX, 100, DEFAULT_GLOW_POWER, &Frame::glowPowerOffset,
     L"Display", L"AppleGlowBrightnessPercent", SliderScale::Centered}
}};

static int thumbPosition(const Slider& slider, int offset) {
    const double value = slider.origin + offset;
    return std::lround(slider.half * (slider.scale == SliderScale::Music ? 2 * MusicSliderPosition(float(value)) - 1 :
        slider.scale == SliderScale::Logarithmic ? std::log10(value / 100.0) :
        slider.scale == SliderScale::Centered ? CenteredPosition(float(value), float(slider.minimum),
            float(slider.defaultValue), float(slider.maximum)) :
        2 * (value - slider.minimum) / (slider.maximum - slider.minimum) - 1));
}

static void saveSetting(const wchar_t* section, const wchar_t* key, int value) {
    if (settingsPath.empty()) return;
    std::error_code error;
    std::filesystem::create_directories(settingsPath.parent_path(), error);
    const auto text = std::to_wstring(value);
    if (error || !WritePrivateProfileStringW(section, key, text.c_str(), settingsPath.c_str()))
        std::fprintf(stderr, "Cannot save %ls/%ls setting\n", section, key);
}

static uint loadLanguage(LANGID system) {
    const uint fallback = PRIMARYLANGID(system) == LANG_CHINESE ? LANG_ZH : LANG_EN;
    if (settingsPath.empty()) return fallback;
    wchar_t value[32]{};
    GetPrivateProfileStringW(L"Interface", L"Language", L"auto", value, 32, settingsPath.c_str());
    if (!_wcsicmp(value, L"zh-CN")) return LANG_ZH;
    if (!_wcsicmp(value, L"en")) return LANG_EN;
    return fallback;
}

static void toggleSound() {
    input.soundOff ^= 1;
    saveSetting(L"Audio", L"Muted", input.soundOff);
}

static void restoreSliders() {
    for (const auto& slider : sliders) {
        input.*slider.offset = slider.defaultValue - slider.origin;
        saveSetting(slider.section, slider.key, slider.defaultValue);
    }
}

static int readOffset(const Slider& slider) {
    const int value = settingsPath.empty() ? slider.defaultValue :
        int(GetPrivateProfileIntW(slider.section, slider.key, slider.defaultValue, settingsPath.c_str()));
    return (value >= slider.minimum && value <= slider.maximum ? value : slider.defaultValue) - slider.origin;
}

static void loadDisplaySettings(Frame& frame) {
    auto read = [](const wchar_t* key, int fallback) {
        if (settingsPath.empty()) return fallback;
        const UINT value = GetPrivateProfileIntW(L"Display", key, fallback, settingsPath.c_str());
        return value >= BRIGHTNESS_MIN && value <= BRIGHTNESS_MAX ? int(value) : fallback;
    };
    // Older files stored absolute percentages, sometimes with one shared value.
    auto relative = [](int value, int base) {
        if (!value) return sliders[0].defaultValue;
        return std::clamp((value * 100 + base / 2) / base, BRIGHTNESS_MIN, BRIGHTNESS_MAX);
    };
    const int scene = read(L"Brightness", 0);
    frame.brightnessOffset = read(L"ScenePercent", relative(scene, BASE_SCENE_PERCENT)) - sliders[0].origin;
    frame.glowOffset = readOffset(sliders[1]);
}

static void loadPlaySettings(Frame& frame) {
    for (uint i = 2; i < sliders.size(); ++i)
        frame.*sliders[i].offset = readOffset(sliders[i]);
    frame.soundOff = !settingsPath.empty() && GetPrivateProfileIntW(L"Audio", L"Muted", 0, settingsPath.c_str()) == 1;
}

static void finishDrag(HWND window) {
    if (!draggedOffset) return;
    const bool changed = *draggedOffset != initialOffset;
    const auto& slider = sliders[draggedSlider];
    draggedOffset = nullptr;
    if (GetCapture() == window) ReleaseCapture();
    if (!changed) return;
    saveSetting(slider.section, slider.key, slider.origin + input.*slider.offset);
}

static void adjustSlider(HWND window, LPARAM position, bool start) {
    RECT client{};
    if (!GetClientRect(window, &client) || !client.right || !client.bottom) return;
    // Invert DXGI window scaling or the centered fullscreen fit in DrawGame.
    double sx = double(client.right) / CANVAS_W, sy = double(client.bottom) / CANVAS_H;
    if (input.fullscreenWidth) sx = sy = std::min(sx, sy);
    const int canvasX = std::lround((GET_X_LPARAM(position) - client.right * 0.5) / sx + CANVAS_W * 0.5);
    if (start) {
        const int y = std::lround((GET_Y_LPARAM(position) - client.bottom * 0.5) / sy + CANVAS_H * 0.5);
        for (uint i = 0; i < sliders.size(); ++i) {
            const auto& slider = sliders[i];
            if (std::abs(canvasX - slider.x) > slider.half + 10 || std::abs(y - slider.y) > 14) continue;
            SetCapture(window);
            if (GetCapture() == window) {
                draggedOffset = &(input.*slider.offset);
                draggedSlider = i;
            }
            break;
        }
    }
    if (!draggedOffset) return;
    const auto& slider = sliders[draggedSlider];
    const int x = canvasX - slider.x;
    const int mark = thumbPosition(slider, slider.defaultValue - slider.origin);
    if (start) {
        thumbMoved = false;
        initialOffset = *draggedOffset;
        initialThumb = thumbPosition(slider, initialOffset);
        grabOffset = std::abs(x - initialThumb) <= 8 && x != mark ? x - initialThumb : 0;
    }
    const int step = std::clamp(x - grabOffset, -slider.half, slider.half);
    // Ease out of the snap zone so small changes remain available near the mark.
    constexpr int snap = 5, transition = 25;
    const int distance = std::abs(step - mark);
    const float mapped = distance >= transition ? float(step) :
        float(mark) + (step < mark ? -1.f : 1.f) * float(std::max(0, distance - snap) * transition) / (transition - snap);
    int value = slider.scale == SliderScale::Music ?
        std::lround(MusicSliderVolume((mapped + float(slider.half)) / float(2 * slider.half))) :
        slider.scale == SliderScale::Logarithmic ? std::lround(100 * std::pow(10.0, double(mapped) / slider.half)) :
        slider.scale == SliderScale::Centered ?
            std::lround(CenteredValue(mapped / float(slider.half), float(slider.minimum),
                float(slider.defaultValue), float(slider.maximum))) :
        std::lround(slider.minimum + (double(mapped) + slider.half) * double(slider.maximum - slider.minimum) / (2 * slider.half));
    // Preserve exact saved values on an unmoved thumb, including nonlinear scales.
    thumbMoved |= step != initialThumb;
    const int offset = !thumbMoved ? initialOffset : distance <= snap ?
        slider.defaultValue - slider.origin : std::clamp(value, slider.minimum, slider.maximum) - slider.origin;
    if (draggedOffset == &input.volumeOffset && (start || offset != *draggedOffset))
        previewPending = true;
    *draggedOffset = offset;
}

static void toggleFullscreen(HWND window) {
    static RECT windowed{};
    const bool entering = !input.fullscreenWidth;
    RECT target = windowed;
    if (entering) {
        MONITORINFO monitor{sizeof(MONITORINFO)};
        if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) ||
            !GetWindowRect(window, &windowed)) return;
        target = monitor.rcMonitor;
    }

    const LONG style = GetWindowLongW(window, GWL_STYLE);
    const DWORD next = entering ? WS_POPUP : windowStyle;
    if (!SetWindowLongW(window, GWL_STYLE, (style & ~(windowStyle | WS_POPUP)) | next)) return;
    const int width = target.right - target.left, height = target.bottom - target.top;
    if (!SetWindowPos(window, HWND_TOP, target.left, target.top, width, height,
                      SWP_FRAMECHANGED | SWP_NOACTIVATE)) {
        SetWindowLongW(window, GWL_STYLE, style);
        return;
    }
    input.fullscreenWidth = entering ? width : 0;
    input.fullscreenHeight = entering ? height : 0;
}

static constexpr WPARAM footerKeys[FOOTER_COUNT] = {
    'A', 'W', 'S', 'D', 'C', VK_BACK, 'M', 'P', VK_SPACE, 'R', 'F', 'V', 'H', VK_ESCAPE
};
static uint mouseDirection = 0;
static bool backspaceHeld = false, mouseUndoHeld = false;

// These views affect rendering only. The simulation remains paused.
static uint pauseView() {
    if (backspaceHeld || mouseUndoHeld) return PAUSE_REWIND;
    bool exposure = draggedOffset == &input.brightnessOffset || draggedOffset == &input.glowOffset ||
                    draggedOffset == &input.glowPowerOffset;
    return exposure ? PAUSE_BRIGHTNESS : PAUSE_NORMAL;
}

// Use the movement clock instead of the operating system's keyboard repeat rate.
static bool undoDue(const Frame& frame) {
    static uint elapsed = 0;
    if (frame.actions & ACTION_UNDO) {
        elapsed = 0;
        return true;
    }
    if (!backspaceHeld && !mouseUndoHeld) return false;
    elapsed += MovementUnits(frame.deltaMs, frame.speedOffset);
    if (elapsed < MOVE_PERIOD_UNITS) return false;
    elapsed -= MOVE_PERIOD_UNITS;
    return true;
}

static uint controlAt(HWND window, LPARAM position) {
    RECT client{};
    if (!GetClientRect(window, &client) || !client.right || !client.bottom) return 0;
    double sx = double(client.right) / CANVAS_W, sy = double(client.bottom) / CANVAS_H;
    if (input.fullscreenWidth) sx = sy = std::min(sx, sy);
    int x = int((GET_X_LPARAM(position) - client.right * 0.5) / sx + CANVAS_W * 0.5);
    int y = int((GET_Y_LPARAM(position) - client.bottom * 0.5) / sy + CANVAS_H * 0.5);
    return y < int(BOARD_Y) ? FlagHit(x, y) : KeyHit(x, y, panelOpen && pauseView() != PAUSE_REWIND);
}

static void activate(HWND hwnd, WPARAM key) {
    if (std::find(std::begin(moveKeys), std::end(moveKeys), key) != std::end(moveKeys)) {
        updateDirection(key, true);
        return;
    }
    switch (key) {
    case 'C': input.actions ^= ACTION_SAFETY; break;
    case VK_BACK: input.actions |= ACTION_UNDO; break;
    case VK_SPACE: input.actions |= ACTION_SPACE; break;
    case 'R': input.actions |= ACTION_RESET; break;
    case 'F': toggleFullscreen(hwnd); input.hover = 0; break;
    case 'V': input.vsyncOff ^= 1; break;
    case 'H': input.actions ^= ACTION_TOGGLE_HDR; break;
    case 'M': toggleSound(); break;
    case 'P': captureRequested = true; break;
    case VK_ESCAPE: PostQuitMessage(0); break;
    }
}

static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM key, LPARAM flags) {
    switch (msg) {
    case WM_KEYDOWN:
        if (flags & (1LL << 30)) return 0;
        if (key == VK_BACK) backspaceHeld = true;
        activate(hwnd, key);
        return 0;
    case WM_KEYUP:
        if (key == VK_BACK) backspaceHeld = false;
        updateDirection(key, false);
        return 0;
    case WM_LBUTTONDOWN:
        input.hover = controlAt(hwnd, flags);
        if (input.hover == FLAG_CN || input.hover == FLAG_US) {
            input.language = input.hover == FLAG_CN ? LANG_ZH : LANG_EN;
            if (!settingsPath.empty()) {
                std::error_code error;
                std::filesystem::create_directories(settingsPath.parent_path(), error);
                if (error || !WritePrivateProfileStringW(L"Interface", L"Language",
                        input.language == LANG_ZH ? L"zh-CN" : L"en", settingsPath.c_str()))
                    std::fprintf(stderr, "Cannot save language preference\n");
            }
        } else if (input.hover == DEFAULTS_HIT) {
            restoreSliders();
        } else if (input.hover) {
            WPARAM hotkey = footerKeys[input.hover - 1];
            if (input.hover <= 4) {
                SetCapture(hwnd);
                input.direction = uint(std::find(std::begin(moveKeys), std::end(moveKeys), hotkey) -
                                       std::begin(moveKeys)) % 4;
                mouseDirection = input.direction + 1;
            } else {
                if (hotkey == VK_BACK) {
                    SetCapture(hwnd);
                    mouseUndoHeld = GetCapture() == hwnd;
                }
                activate(hwnd, hotkey);
            }
        } else if (panelOpen && pauseView() != PAUSE_REWIND) adjustSlider(hwnd, flags, true);
        return 0;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tracking);
        input.hover = controlAt(hwnd, flags);
        if (draggedOffset) adjustSlider(hwnd, flags, false);
        return 0;
    }
    case WM_MOUSELEAVE:
        input.hover = 0;
        return 0;
    case WM_LBUTTONUP:
        if (mouseDirection || mouseUndoHeld) {
            mouseUndoHeld = false;
            mouseDirection = 0;
            if (GetCapture() == hwnd) ReleaseCapture();
        }
        if (draggedOffset) adjustSlider(hwnd, flags, false);
        finishDrag(hwnd);
        return 0;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        mouseUndoHeld = false;
        mouseDirection = 0;
        finishDrag(hwnd);
        break;
    case WM_MOVE:
    case WM_DISPLAYCHANGE:
        input.actions |= ACTION_CHECK_DISPLAY;
        break;
    case WM_KILLFOCUS:
        previewPending = false;
        finishDrag(hwnd);
        backspaceHeld = mouseUndoHeld = false;
        input.actions &= ~ACTION_UNDO;
        mouseDirection = input.hover = 0;
        heldCount = 0;
        input.heldDirection = 0;
        input.direction = NONE;
        input.actions |= ACTION_BLUR;
        return 0;
    case WM_CLOSE:
        PostQuitMessage(0); // Release the swap chain before destroying its window.
        return 0;
    }
    return DefWindowProcW(hwnd, msg, key, flags);
}

static HWND createWindow(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = instance;
    wc.lpfnWndProc = windowProc;
    wc.lpszClassName = L"PureGpuSnakeResLang";
    auto loadIcon = [&](int w, int h) {
        return static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_SNAKE), IMAGE_ICON,
                                             GetSystemMetrics(w), GetSystemMetrics(h), LR_SHARED));
    };
    wc.hIcon = loadIcon(SM_CXICON, SM_CYICON);
    wc.hIconSm = loadIcon(SM_CXSMICON, SM_CYSMICON);
    if (!wc.hIcon || !wc.hIconSm) throw std::runtime_error("Cannot load embedded snake icon");
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&wc)) throw std::runtime_error("Window registration failed");

    // Keep the logical grid fixed. DXGI scales the canvas down on small screens.
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    const auto scale = std::min({1.0, (area.right - area.left - 40.0) / CANVAS_W,
                                (area.bottom - area.top - 80.0) / CANVAS_H});
    RECT rect{0, 0, LONG(CANVAS_W * scale), LONG(CANVAS_H * scale)};
    AdjustWindowRect(&rect, windowStyle, FALSE);
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"Pure GPU Snake Res Lang", windowStyle,
                                  CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                                  rect.bottom - rect.top, nullptr, nullptr, instance, nullptr);
    if (!window) throw std::runtime_error("Could not create game window");
    // This window only accepts game controls. Keep letter keys out of IME composition.
    ImmAssociateContext(window, nullptr);
    return window;
}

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

struct TurnBuffer {
    std::deque<uint> pending;
    uint queued = 0;

    void observe(const Game& game) {
        queued = game.mode == PLAYING && !game.safety ? game.turnState & TURN_COUNT_MASK : 0;
    }

    void prepare(Frame& frame) {
        if (frame.actions & (ACTION_RESET | ACTION_BLUR | ACTION_SPACE | ACTION_UNDO | ACTION_SAFETY)) {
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

static void play(HWND window, Gpu& gpu, int show) {
    using namespace std::chrono;
    const auto start = steady_clock::now();
    const auto seed = static_cast<uint>(start.time_since_epoch().count());
    wchar_t local[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, local)))
        settingsPath = std::filesystem::path(local) / "PureGpuSnakeResLang" / "settings.ini";
    input.language = loadLanguage(GetUserDefaultUILanguage());
    loadDisplaySettings(input);
    loadPlaySettings(input);
    Audio audio;
    audio.setMuted(input.soundOff != 0);
    audio.setVolume(100 + input.volumeOffset);
    audio.setMusicVolume(DEFAULT_MUSIC_VOLUME + input.musicOffset);
    audio.startMusic();
    gpu.enableSoundEvents();
    Progress progress(settingsPath.empty() ? std::filesystem::path{} : settingsPath.parent_path() / "progress.mdb");
    TurnBuffer turns;
    std::vector<GameState> completed;
    auto saveProgress = [&](bool sync) {
        gpu.drainProgress(completed, sync);
        for (const auto& state : completed) progress.observe(state);
        if (!completed.empty()) {
            turns.observe(completed.back().header);
            panelOpen = completed.back().header.mode == PAUSED;
            if (!panelOpen && draggedOffset) finishDrag(window);
        }
        input.saveError = progress.error();
    };
    gpu.trackProgress();
    Frame initial = input;
    if (progress.load()) {
        panelOpen = progress.state().header.mode == PAUSED;
        gpu.restoreState(progress.state());
        initial.actions = ACTION_CHECK_DISPLAY;
    } else initial.actions = ACTION_INIT;
    initial.saveError = input.saveError = progress.error();
    initial.seed = seed;
    gpu.submit(initial);
    ShowWindow(window, show);

    FrameRate rate{steady_clock::now()};
    uint previous = 0;
    std::future<Screenshot> capture;
    bool captureHdr = false;
    auto hideStatus = start;
    for (;;) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                finishDrag(window);
                saveProgress(true);
                return;
            }
            DispatchMessageW(&message);
            // Preserve quick turns in message order, one per GPU submission.
            if (input.direction != NONE || (input.actions & ACTION_UNDO)) break;
        }
        if (IsIconic(window) && !input.actions && !capture.valid()) {
            saveProgress(true);
            WaitMessage();
            rate = FrameRate{steady_clock::now()};
            continue;
        }

        // Subtract two absolute timestamps so fractional milliseconds carry
        // across frames. The shader owns the fixed-tick accumulator.
        input.timeMs = static_cast<uint>(duration_cast<milliseconds>(steady_clock::now() - start).count());
        input.deltaMs = std::min(input.timeMs - previous, MAX_FRAME_MS);
        const uint level = SnakeLevel(progress.state().header.shedCount);
        input.flowPhase = AdvanceFlow(input.flowPhase, input.deltaMs, input.flowOffset, level);
        input.previewPhase = AdvanceFlow(input.previewPhase, input.deltaMs, input.flowOffset,
                                         PreviewLevel(input.previewOffset));
        previous = input.timeMs;
        if (steady_clock::now() >= hideStatus || captureRequested) input.captureStatus = 0;
        const auto request = captureRequested;
        captureRequested = false;
        // Present can process synchronous window messages. Clear consumed
        // events first so new input stays pending for the next frame.
        Frame frame = input;
        frame.fps = rate.fps;
        frame.pauseView = pauseView();
        if (mouseDirection) frame.heldDirection = mouseDirection;
        const bool rewind = undoDue(frame);
        if (rewind || backspaceHeld || mouseUndoHeld) {
            frame.direction = NONE;
            frame.heldDirection = 0;
        }
        if (rewind && ((frame.actions & ACTION_UNDO) || progress.state().header.undoCount)) {
            saveProgress(true);
            if (progress.undo()) gpu.restoreState(progress.state());
        }
        if (backspaceHeld || mouseUndoHeld || rewind) frame.actions |= ACTION_UNDO;
        turns.prepare(frame);
        input.direction = NONE;
        input.actions = 0;
        gpu.submit(frame);
        audio.setMuted(input.soundOff != 0);
        audio.setVolume(100 + input.volumeOffset);
        audio.setMusicVolume(DEFAULT_MUSIC_VOLUME + input.musicOffset);
        if (takeVolumePreview(input.timeMs)) audio.play(SOUND_APPLE);
        audio.play(gpu.takeSoundEvents());
        saveProgress(false);
        rate.presented(steady_clock::now());

        if (request && !capture.valid()) {
            captureHdr = gpu.hdrStatus() == HDR_ON;
            capture = std::async(std::launch::async, captureWindow, window, captureHdr);
        }
        if (capture.valid() && capture.wait_for(0ms) == std::future_status::ready) {
            const auto shot = capture.get();
            const bool copied = copyScreenshot(window, shot);
            input.captureStatus = copied && (!captureHdr || !shot.hdrPng.empty()) ? COPY_OK : COPY_FAILED;
            input.captureStatus |= shot.savedFile.empty() ? SAVE_FAILED : (captureHdr ? JXR_SAVED : PNG_SAVED);
            hideStatus = steady_clock::now() + 2s;
        }
    }
}

static void smokeSliders(HWND window) {
    RECT client{};
    if (!GetClientRect(window, &client)) throw std::runtime_error("Cannot query slider geometry");
    double sx = double(client.right) / CANVAS_W, sy = double(client.bottom) / CANVAS_H;
    if (input.fullscreenWidth) sx = sy = std::min(sx, sy);
    auto mouse = [&](UINT message, int dx, int trackY, int trackX = SLIDER_X) {
        int x = std::lround(client.right * 0.5 + (trackX + dx - CANVAS_W * 0.5) * sx);
        int y = std::lround(client.bottom * 0.5 + (trackY - CANVAS_H * 0.5) * sy);
        windowProc(window, message, message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y));
    };
    const auto checkDefaults = [](const Frame& frame) {
        const int expected[] = {100, 71, 100, 200, 20, 200, 100, 100, 17};
        for (size_t i = 0; i < sliders.size(); ++i)
            if (frame.*sliders[i].offset + sliders[i].origin != expected[i])
                throw std::runtime_error("Incorrect slider defaults");
    };
    checkDefaults(input);
    panelOpen = false;
    mouse(WM_LBUTTONDOWN, 0, SCENE_Y);
    if (draggedOffset) throw std::runtime_error("Hidden slider accepted input");
    panelOpen = true;
    auto saved = [](int scene, int glow) {
        Frame restored{};
        loadDisplaySettings(restored);
        return 100 + restored.brightnessOffset == scene && 100 + restored.glowOffset == glow;
    };
    const bool hadSettings = std::filesystem::exists(settingsPath);
    const int radiusThumb = thumbPosition(sliders[1], input.glowOffset);
    mouse(WM_LBUTTONDOWN, -SLIDER_HALF, 150);
    if (draggedOffset || input.brightnessOffset || input.glowOffset != -29)
        throw std::runtime_error("Slider accepted a click on the board");
    mouse(WM_LBUTTONDOWN, 0, SCENE_Y);
    mouse(WM_LBUTTONUP, 0, SCENE_Y);
    mouse(WM_LBUTTONDOWN, radiusThumb, GLOW_Y);
    mouse(WM_MOUSEMOVE, 50, GLOW_Y);
    mouse(WM_LBUTTONUP, radiusThumb, GLOW_Y);
    if (std::filesystem::exists(settingsPath) != hadSettings || !saved(100, 71))
        throw std::runtime_error("Unchanged sliders created settings");
    mouse(WM_LBUTTONDOWN, 0, SCENE_Y);
    mouse(WM_MOUSEMOVE, SLIDER_HALF + 20, GLOW_Y);
    if (pauseView() != PAUSE_BRIGHTNESS || 100 + input.brightnessOffset != BRIGHTNESS_MAX ||
        input.glowOffset != -29 || !saved(100, 71))
        throw std::runtime_error("Scene drag crossed tracks or saved too early");
    mouse(WM_LBUTTONUP, SLIDER_HALF + 20, GLOW_Y);
    mouse(WM_MOUSEMOVE, 0, SCENE_Y);
    if (pauseView() != PAUSE_NORMAL || draggedOffset || GetCapture() == window || !saved(BRIGHTNESS_MAX, 71))
        throw std::runtime_error("Scene slider release failed");
    mouse(WM_LBUTTONDOWN, 0, GLOW_Y);
    mouse(WM_LBUTTONUP, -SLIDER_HALF - 20, SCENE_Y);
    if (100 + input.brightnessOffset != BRIGHTNESS_MAX || 100 + input.glowOffset != GLOW_MIN ||
        !saved(BRIGHTNESS_MAX, GLOW_MIN)) throw std::runtime_error("Independent slider save failed");
    mouse(WM_LBUTTONDOWN, 0, SCENE_Y);
    ReleaseCapture();
    if (draggedOffset || !saved(100, GLOW_MIN))
        throw std::runtime_error("Scene slider capture loss failed");
    mouse(WM_LBUTTONDOWN, 0, GLOW_Y);
    mouse(WM_LBUTTONUP, 0, GLOW_Y);
    if (!saved(100, 71))
        throw std::runtime_error("Slider reset failed");

    auto playSaved = [](uint index) {
        Frame restored{};
        loadPlaySettings(restored);
        return sliders[index].origin + restored.*sliders[index].offset;
    };
    for (uint i = 2; i < sliders.size(); ++i) {
        const auto& slider = sliders[i];
        const int baseline = slider.defaultValue;
        const int defaultOffset = baseline - slider.origin;
        const int defaultThumb = thumbPosition(slider, defaultOffset);
        mouse(WM_LBUTTONDOWN, defaultThumb, slider.y, slider.x);
        mouse(WM_LBUTTONUP, defaultThumb, slider.y, slider.x);
        if (input.*slider.offset != defaultOffset || playSaved(i) != baseline)
            throw std::runtime_error("Default audio or speed setting changed on a thumb click");
        mouse(WM_LBUTTONDOWN, -slider.half, slider.y, slider.x);
        mouse(WM_MOUSEMOVE, -slider.half - 40, SCENE_Y, slider.x);
        if (!draggedOffset || input.*slider.offset != slider.minimum - slider.origin || playSaved(i) != baseline ||
            input.brightnessOffset || input.glowOffset != DEFAULT_RADIUS - 100)
            throw std::runtime_error("Volume or speed minimum, drag isolation or deferred save failed");
        mouse(WM_LBUTTONUP, -slider.half - 40, SCENE_Y, slider.x);
        if (playSaved(i) != slider.minimum || draggedOffset)
            throw std::runtime_error("Volume or speed minimum was not saved");
        mouse(WM_LBUTTONDOWN, slider.half + 8, slider.y, slider.x);
        mouse(WM_LBUTTONUP, slider.half + 40, slider.y, slider.x);
        if (input.*slider.offset != slider.maximum - slider.origin || playSaved(i) != slider.maximum)
            throw std::runtime_error("Volume or speed maximum was not clamped and saved");
        mouse(WM_LBUTTONDOWN, 0, slider.y, slider.x);
        ReleaseCapture();
        const int midpoint = slider.scale == SliderScale::Music ? 13 :
            slider.scale == SliderScale::Linear ? (slider.minimum + slider.maximum) / 2 : baseline;
        if (draggedOffset || playSaved(i) != midpoint)
            throw std::runtime_error("Volume or speed capture loss did not save");
        const int exact = i == 3 ? 137 : 37;
        saveSetting(slider.section, slider.key, exact);
        loadPlaySettings(input);
        const int thumb = thumbPosition(slider, input.*slider.offset);
        mouse(WM_LBUTTONDOWN, thumb + 3, slider.y, slider.x);
        mouse(WM_LBUTTONUP, thumb + 3, slider.y, slider.x);
        if (input.*slider.offset != exact - slider.origin || playSaved(i) != exact)
            throw std::runtime_error("Clicking a loaded volume or speed thumb changed the exact value");
        mouse(WM_LBUTTONDOWN, thumb + 3, slider.y, slider.x);
        mouse(WM_MOUSEMOVE, defaultThumb + 3, slider.y, slider.x);
        mouse(WM_LBUTTONUP, defaultThumb + 3, slider.y, slider.x);
        if (input.*slider.offset != defaultOffset || playSaved(i) != baseline)
            throw std::runtime_error("Cannot restore default volume or normal speed");
    }

    mouse(WM_LBUTTONDOWN, -SLIDER_HALF, MUSIC_Y);
    mouse(WM_MOUSEMOVE, -SLIDER_HALF, VOLUME_Y);
    mouse(WM_LBUTTONUP, -SLIDER_HALF, VOLUME_Y);
    if (input.musicOffset != -DEFAULT_MUSIC_VOLUME || input.volumeOffset || playSaved(4) || playSaved(2) != 100)
        throw std::runtime_error("Dragging music across effects changed the wrong volume");
    const int musicDefault = thumbPosition(sliders[4], 0);
    mouse(WM_LBUTTONDOWN, musicDefault, MUSIC_Y);
    mouse(WM_LBUTTONUP, musicDefault, MUSIC_Y);
    if (playSaved(4) != DEFAULT_MUSIC_VOLUME) throw std::runtime_error("Music volume did not restore");

    // Exercise the actual drag path at pixel resolution in both window modes.
    // Every quiet percentage must be reachable before the 80% track boundary.
    std::array<bool, 21> quietValues{};
    int previous = 0;
    mouse(WM_LBUTTONDOWN, -SLIDER_HALF, MUSIC_Y);
    for (int dx = -SLIDER_HALF; dx <= SLIDER_HALF; ++dx) {
        mouse(WM_MOUSEMOVE, dx, MUSIC_Y);
        const int value = DEFAULT_MUSIC_VOLUME + input.musicOffset;
        if (value < previous || input.volumeOffset || playSaved(4) != DEFAULT_MUSIC_VOLUME)
            throw std::runtime_error("Music fine adjustment reversed, changed effects or saved before release");
        const float position = float(dx + SLIDER_HALF) / (2 * SLIDER_HALF);
        if (value <= 20 && position <= .805f) quietValues[value] = true;
        if (dx == 0 && value != 13)
            throw std::runtime_error("Music midpoint must select 13 percent");
        if (dx == SLIDER_HALF * 3 / 5 && value != 20)
            throw std::runtime_error("Music fine range must occupy 80 percent of the track");
        previous = value;
    }
    mouse(WM_LBUTTONUP, SLIDER_HALF, MUSIC_Y);
    if (playSaved(4) != 100 || !std::all_of(quietValues.begin(), quietValues.end(), [](bool seen) { return seen; }))
        throw std::runtime_error("Music fine adjustment skipped a quiet percentage or lost the maximum");
    for (int percent = 0; percent <= 100; ++percent) {
        saveSetting(L"Audio", L"MusicPercent", percent);
        loadPlaySettings(input);
        const int thumb = thumbPosition(sliders[4], input.musicOffset);
        mouse(WM_LBUTTONDOWN, thumb, MUSIC_Y);
        mouse(WM_LBUTTONUP, thumb, MUSIC_Y);
        if (playSaved(4) != percent || input.musicOffset != percent - DEFAULT_MUSIC_VOLUME)
            throw std::runtime_error("Clicking a nonlinear music thumb changed its saved percentage");
    }
    mouse(WM_LBUTTONDOWN, musicDefault, MUSIC_Y);
    mouse(WM_LBUTTONUP, musicDefault, MUSIC_Y);
    for (const auto& slider : sliders) {
        const int mark = thumbPosition(slider, slider.defaultValue - slider.origin);
        mouse(WM_LBUTTONDOWN, -slider.half, slider.y);
        mouse(WM_MOUSEMOVE, mark - 4, slider.y);
        if (input.*slider.offset + slider.origin != slider.defaultValue)
            throw std::runtime_error("Slider did not snap to the default tick");
        mouse(WM_MOUSEMOVE, mark - 30, slider.y);
        if (input.*slider.offset + slider.origin >= slider.defaultValue)
            throw std::runtime_error("Slider failed to leave the snap zone");
        mouse(WM_LBUTTONUP, mark + 4, slider.y);
        if (input.*slider.offset + slider.origin != slider.defaultValue)
            throw std::runtime_error("Slider lost its default on release");
    }
    lastPreviewMs = 0;
    previewPending = false;
    mouse(WM_LBUTTONDOWN, 0, VOLUME_Y);
    if (!takeVolumePreview(500)) throw std::runtime_error("Missing volume sample");
    mouse(WM_MOUSEMOVE, -50, VOLUME_Y);
    if (takeVolumePreview(550) || !takeVolumePreview(720) || takeVolumePreview(950))
        throw std::runtime_error("Incorrect volume sample throttling");
    mouse(WM_MOUSEMOVE, -SLIDER_HALF, VOLUME_Y);
    if (takeVolumePreview(1000)) throw std::runtime_error("Zero volume sample");
    input.soundOff = 1;
    mouse(WM_LBUTTONUP, 0, VOLUME_Y);
    if (takeVolumePreview(1300)) throw std::runtime_error("Muted volume sample");
    input.soundOff = 0;
    for (const auto& slider : sliders) {
        input.*slider.offset = slider.minimum - slider.origin;
        saveSetting(slider.section, slider.key, slider.minimum);
    }
    const auto actions = input.actions;
    mouse(WM_MOUSEMOVE, 0, DEFAULTS_Y, DEFAULTS_X);
    if (input.hover != DEFAULTS_HIT) throw std::runtime_error("Defaults hover failed");
    mouse(WM_LBUTTONDOWN, 0, DEFAULTS_Y, DEFAULTS_X);
    mouse(WM_LBUTTONUP, 0, DEFAULTS_Y, DEFAULTS_X);
    if (!panelOpen || input.actions != actions) throw std::runtime_error("Restoring sliders triggered a game action");
    checkDefaults(input);
    Frame restored{};
    loadDisplaySettings(restored);
    loadPlaySettings(restored);
    checkDefaults(restored);
}

static void smokeFooter(HWND window) {
    RECT client{};
    GetClientRect(window, &client);
    double sx = double(client.right) / CANVAS_W, sy = double(client.bottom) / CANVAS_H;
    if (input.fullscreenWidth) sx = sy = std::min(sx, sy);
    auto mouse = [&](UINT message, int x, int y) {
        int cx = std::lround(client.right * .5 + (x - CANVAS_W * .5) * sx);
        int cy = std::lround(client.bottom * .5 + (y - CANVAS_H * .5) * sy);
        windowProc(window, message, 0, MAKELPARAM(cx, cy));
    };
    for (uint i = 0; i < FOOTER_COUNT; ++i) {
        for (uint dx : {8u, KEY_WIDTH[i] - 10}) {
            mouse(WM_MOUSEMOVE, KEY_X[i] + dx, KEY_Y[i] + 17);
            if (input.hover != i + 1) throw std::runtime_error("Footer hover or scaling failed");
        }
    }
    for (uint lang : {LANG_ZH, LANG_EN}) {
        const int x = lang == LANG_ZH ? CN_X : US_X;
        mouse(WM_MOUSEMOVE, x, FLAG_Y);
        if (input.hover != (lang == LANG_ZH ? FLAG_CN : FLAG_US))
            throw std::runtime_error("Language hover failed");
        mouse(WM_LBUTTONDOWN, x, FLAG_Y);
        mouse(WM_LBUTTONUP, x, FLAG_Y);
        if (input.language != lang || loadLanguage(lang == LANG_ZH ? 0x0409 : 0x0404) != lang)
            throw std::runtime_error("Language click or persistence failed");
    }
    mouse(WM_LBUTTONDOWN, 768, 277);
    mouse(WM_LBUTTONUP, 768, 277);
    if (!(input.actions & ACTION_SAFETY)) throw std::runtime_error("Safety label click failed");
    mouse(WM_LBUTTONDOWN, 690, 277);
    mouse(WM_LBUTTONUP, 690, 277);
    if (input.actions & ACTION_SAFETY) throw std::runtime_error("Safety keycap click failed");
    mouse(WM_LBUTTONDOWN, 932, 325);
    if (pauseView() != PAUSE_REWIND || !undoDue(input)) throw std::runtime_error("Undo label click failed");
    input.actions &= ~ACTION_UNDO;
    Frame fast{50, NONE};
    fast.speedOffset = 200;
    if (!undoDue(fast)) throw std::runtime_error("Held undo button failed at 3x");
    mouse(WM_LBUTTONUP, 690, 277);
    if (pauseView() != PAUSE_NORMAL || undoDue(fast)) throw std::runtime_error("Undo continued after releasing outside the button");
    mouse(WM_LBUTTONDOWN, 852, 208);
    mouse(WM_LBUTTONUP, 852, 208);
    if (!(input.actions & ACTION_SPACE)) throw std::runtime_error("Resume prompt click failed");
    input.actions &= ~ACTION_SPACE;
    panelOpen = false;
    mouse(WM_LBUTTONDOWN, 768, 277);
    if (input.hover || (input.actions & ACTION_SAFETY)) throw std::runtime_error("Hidden panel accepted click");
    mouse(WM_LBUTTONDOWN, 306, 754);
    if (mouseDirection != RIGHT + 1) throw std::runtime_error("Mouse direction failed");
    mouse(WM_LBUTTONUP, 306, 754);
    input.direction = NONE;
    windowProc(window, WM_MOUSELEAVE, 0, 0);
    if (input.hover || mouseDirection) throw std::runtime_error("Stuck mouse control");
}

static void smokeDisplay(HWND window, Gpu& gpu) {
    using namespace std::chrono;
    FrameRate rate{};
    const auto epoch = rate.start;
    for (int i = 1; i <= 36; ++i) rate.presented(epoch + microseconds(250000 * i / 36));
    if (rate.fps != 144) throw std::runtime_error("Incorrect frame rate");
    const auto start = rate.start;
    for (int i = 1; i <= 4; ++i) rate.presented(start + milliseconds(i * 100));
    if (rate.fps != 10) throw std::runtime_error("Incorrect frame rate after slow frames");
    if (!GetClassLongPtrW(window, GCLP_HICON) || !GetClassLongPtrW(window, GCLP_HICONSM))
        throw std::runtime_error("Missing window icon");
    // Exercise the actual callback without sending input to the desktop.
    auto press = [&](WPARAM key) {
        windowProc(window, WM_KEYDOWN, key, 0);
        windowProc(window, WM_KEYDOWN, key, 1LL << 30);
        const Frame frame = input;
        input.actions = 0;
        if (key == 'C' && !(frame.actions & ACTION_SAFETY))
            throw std::runtime_error("Safety key or repeat handling failed");
        if (key == 'H' && !(frame.actions & ACTION_TOGGLE_HDR))
            throw std::runtime_error("HDR key or repeat handling failed");
        gpu.submit(frame);
    };
    press('C');
    press('C');
    windowProc(window, WM_KEYDOWN, 'G', 0);
    if (input.actions || input.direction != NONE) throw std::runtime_error("Unexpected G binding");
    for (int percent : {10, 77, 100, 300}) {
        windowProc(window, WM_KEYDOWN, VK_BACK, 0);
        if (pauseView() != PAUSE_REWIND || !undoDue(input)) throw std::runtime_error("Backspace did not undo immediately");
        input.actions = 0;
        Frame held{17, NONE};
        held.speedOffset = percent - 100;
        uint repeats = 0;
        for (uint ms = 17; ms <= 3400; ms += 17) {
            windowProc(window, WM_KEYDOWN, VK_BACK, 1LL << 30);
            if (input.actions || (repeats += undoDue(held)) != ms * percent / MOVE_PERIOD_UNITS)
                throw std::runtime_error("Backspace repeat diverged from the movement clock");
        }
        windowProc(window, WM_KEYUP, VK_BACK, 0);
        held.speedOffset = 200;
        held.deltaMs = 50;
        if (pauseView() != PAUSE_NORMAL || undoDue(held)) throw std::runtime_error("Backspace release failed");
    }
    windowProc(window, WM_KEYDOWN, 'D', 0);
    windowProc(window, WM_KEYDOWN, VK_UP, 0);
    windowProc(window, WM_KEYUP, VK_UP, 0);
    if (input.heldDirection != RIGHT + 1) throw std::runtime_error("Held direction lost");
    windowProc(window, WM_KEYUP, 'D', 0);
    if (input.heldDirection) throw std::runtime_error("Held direction stuck");
    input.direction = NONE;
    if (HIMC context = ImmGetContext(window)) {
        ImmReleaseContext(window, context);
        throw std::runtime_error("Game window still accepts IME composition");
    }
    // Drive a safe path through the window callback and the movement shader.
    Snapshot controls;
    gpu.submit({0, NONE, ACTION_INIT}, &controls);
    gpu.submit({0, NONE, ACTION_SAFETY}, &controls);
    uint head = controls.state.header.head;
    auto tap = [&](WPARAM key, int offset) {
        windowProc(window, WM_KEYDOWN, key, 0);
        gpu.submit(input, &controls);
        head += offset;
        if (controls.state.header.head != head) throw std::runtime_error("WASD movement failed");
        input.direction = NONE;
        windowProc(window, WM_KEYUP, key, 0);
        gpu.submit(input, &controls);
        if (controls.state.header.moving || input.heldDirection) throw std::runtime_error("WASD release failed");
    };
    tap('W', -int(COLS));
    tap('D', 1);
    tap('S', COLS);
    tap('S', COLS);
    tap('A', -1);
    std::puts("WASD passed (window input, GPU movement, release, IME isolation).");
    // Queue more turns than the shader can hold before advancing the clock.
    GameState path{};
    head = 13 * COLS + 12;
    path.header.mode = PLAYING;
    path.header.head = head;
    path.header.direction = RIGHT;
    path.header.moving = 1;
    path.header.length = INITIAL_LENGTH;
    path.header.appleCount = 1;
    path.cells[0] = APPLE_CELL;
    for (uint i = 0; i < INITIAL_LENGTH; ++i) path.cells[head - i] = INITIAL_LENGTH - i;
    gpu.restoreState(path);
    TurnBuffer turns;
    auto submitTurn = [&](Frame frame) {
        turns.prepare(frame);
        gpu.submit(frame, &controls);
        turns.observe(controls.state.header);
    };
    for (uint i = 0; i < 20; ++i) {
        WPARAM key = i % 2 ? VK_RIGHT : 'W';
        windowProc(window, WM_KEYDOWN, key, 0);
        windowProc(window, WM_KEYUP, key, 0);
        submitTurn({0, input.direction});
        input.direction = NONE;
    }
    for (uint i = 0; i < 20; ++i) {
        Frame tick{50, NONE};
        tick.speedOffset = SPEED_MAX - 100;
        submitTurn(tick);
        head = i % 2 ? head + 1 : head - COLS;
        if (controls.state.header.head != head) throw std::runtime_error("Rapid key sequence lost a turn");
    }
    if (!turns.pending.empty() || turns.queued) throw std::runtime_error("Extra turns after rapid key sequence");
    std::puts("Rapid turns passed (20 taps before the first tick, keyboard callback and GPU queue).");

    path.header.safety = 1;
    head = path.header.head;
    gpu.restoreState(path);
    for (WPARAM key : std::array<WPARAM, 6>{'W', 'W', VK_RIGHT, VK_UP, 'D', 'D'}) {
        windowProc(window, WM_KEYDOWN, key, 0);
        Frame pressFrame{0, input.direction};
        input.direction = NONE;
        windowProc(window, WM_KEYUP, key, 0);
        submitTurn(pressFrame);
        head = key == 'W' || key == VK_UP ? head - COLS : head + 1;
        if (controls.state.header.head != head) throw std::runtime_error("Safety dropped a rapid tap");
    }
    submitTurn({50, NONE});
    if (controls.state.header.head != head || controls.state.header.moving)
        throw std::runtime_error("Safety kept moving after rapid taps");
    std::puts("Rapid safety taps passed (six steps with zero elapsed time, release to stop).");
    RECT before{}, after{};
    MONITORINFO monitor{sizeof(MONITORINFO)};
    if (!GetWindowRect(window, &before) ||
        !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor))
        throw std::runtime_error("Cannot query window geometry");
    const uint initialHdr = gpu.hdrStatus();
    windowProc(window, WM_KEYDOWN, 'P', 0);
    if (!captureRequested) throw std::runtime_error("Screenshot key failed");
    captureRequested = false;
    windowProc(window, WM_KEYDOWN, 'P', 1LL << 30);
    if (captureRequested) throw std::runtime_error("Repeated screenshot key");
    wchar_t temp[MAX_PATH]{};
    if (!GetTempFileNameW(std::filesystem::temp_directory_path().c_str(), L"pgu", 0, temp))
        throw std::runtime_error("Cannot create temporary settings file");
    settingsPath = temp;
    struct TempSettings { ~TempSettings() { DeleteFileW(settingsPath.c_str()); } } tempSettings;
    WritePrivateProfileStringW(L"Display", L"Brightness", L"75", temp);
    WritePrivateProfileStringW(L"Display", L"RimPercent", L"275", temp);
    if (loadLanguage(0x0804) != LANG_ZH || loadLanguage(0x0404) != LANG_ZH ||
        loadLanguage(0x0409) != LANG_EN || loadLanguage(0x0411) != LANG_EN)
        throw std::runtime_error("System language selection failed");
    Frame legacy{};
    loadDisplaySettings(legacy);
    if (legacy.brightnessOffset != -66 || legacy.glowOffset != -29)
        throw std::runtime_error("Legacy brightness migration failed");
    WritePrivateProfileStringW(L"Display", L"Brightness", L"219", temp);
    WritePrivateProfileStringW(L"Display", L"RimBrightness", L"20", temp);
    loadDisplaySettings(legacy);
    if (legacy.brightnessOffset || legacy.glowOffset != -29)
        throw std::runtime_error("Calibrated brightness migration failed");
    WritePrivateProfileStringW(L"Display", L"AppleGlowPercent", L"173", temp);
    loadDisplaySettings(legacy);
    if (legacy.glowOffset != 73) throw std::runtime_error("Apple glow setting failed to reload");
    if (!DeleteFileW(temp)) throw std::runtime_error("Cannot clear temporary settings file");
    loadDisplaySettings(input);
    loadPlaySettings(input);
    if (input.volumeOffset || input.speedOffset != 100 || input.musicOffset || input.soundOff || std::filesystem::exists(settingsPath))
        throw std::runtime_error("Expected default play settings without creating a file");
    WritePrivateProfileStringW(L"Audio", L"VolumePercent", L"-1", temp);
    WritePrivateProfileStringW(L"Game", L"SpeedPercent", L"301", temp);
    WritePrivateProfileStringW(L"Audio", L"MusicPercent", L"101", temp);
    WritePrivateProfileStringW(L"Display", L"PrismSpeedPercent", L"401", temp);
    WritePrivateProfileStringW(L"Display", L"SnakeGlowPercent", L"-1", temp);
    WritePrivateProfileStringW(L"Display", L"PreviewLevel", L"101", temp);
    WritePrivateProfileStringW(L"Display", L"AppleGlowBrightnessPercent", L"201", temp);
    Frame invalid{};
    loadPlaySettings(invalid);
    if (invalid.volumeOffset || invalid.speedOffset != 100 || invalid.musicOffset || invalid.flowOffset != 100 || invalid.auraOffset || invalid.previewOffset != 90 ||
        invalid.glowPowerOffset != -83)
        throw std::runtime_error("Invalid volume or speed setting was accepted");
    if (!DeleteFileW(temp)) throw std::runtime_error("Cannot clear invalid settings fixture");
    if (input.brightnessOffset || input.glowOffset != -29 || std::filesystem::exists(settingsPath))
        throw std::runtime_error("Expected display defaults without creating settings");
    smokeSliders(window);
    smokeFooter(window);
    press('H');
    const uint toggledHdr = gpu.hdrStatus();
    if (toggledHdr != (initialHdr == HDR_OFF ? HDR_ON : HDR_UNAVAILABLE))
        throw std::runtime_error("HDR activation or SDR fallback failed");
    std::puts(toggledHdr == HDR_ON ? "HDR enabled (scRGB)" : "HDR unavailable, verified SDR fallback");
    press('F');
    if (!input.fullscreenWidth || !GetWindowRect(window, &after) ||
        !EqualRect(&after, &monitor.rcMonitor) || (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION))
        throw std::runtime_error("Fullscreen toggle failed");
    press('V');
    if (!input.vsyncOff) throw std::runtime_error("Disabling VSync failed");
    if (gpu.hdrStatus() != toggledHdr) throw std::runtime_error("HDR changed in fullscreen");
    smokeSliders(window);
    smokeFooter(window);
    std::puts("Language selection passed (system, flags, settings, window and fullscreen).");
    std::puts("Footer controls passed (keyboard, clicks, hover, release, fullscreen).");
    std::puts("Nine sliders passed (window, fullscreen, bounds, mouse capture, legacy settings, independent music/effects, save and reload).");
    press('H');
    if (gpu.hdrStatus() != initialHdr) throw std::runtime_error("Restoring SDR failed");
    press('F');
    if (input.fullscreenWidth || !input.vsyncOff || !GetWindowRect(window, &after) ||
        !EqualRect(&after, &before) || !(GetWindowLongW(window, GWL_STYLE) & WS_CAPTION))
        throw std::runtime_error("Window restoration failed");
    press('V');
    if (input.vsyncOff) throw std::runtime_error("Enabling VSync failed");
    press('M');
    if (input.soundOff != 1 || GetPrivateProfileIntW(L"Audio", L"Muted", 0, settingsPath.c_str()) != 1)
        throw std::runtime_error("Mute key, repeat handling or persistence failed");
    press('M');
    if (input.soundOff || GetPrivateProfileIntW(L"Audio", L"Muted", 1, settingsPath.c_str()))
        throw std::runtime_error("Unmute key or persistence failed");
    std::puts("Sound controls passed (mute, unmute, key repeat, saved setting).");
    std::puts("Display smoke passed (fullscreen, window restoration, VSync, HDR, key repeat).");
}

} // namespace snake

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    bool smoke = false, capture = false, benchmark = false, glowBenchmark = false;
    int count = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 1; args && i < count; ++i) {
        std::wstring_view option(args[i]);
        if (option == L"--smoke") smoke = true;
        if (option == L"--benchmark") benchmark = true;
        if (option == L"--benchmark-glow") benchmark = glowBenchmark = true;
        if (option == L"--capture") capture = true;
    }
    LocalFree(args);

    if (smoke || benchmark) std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (!snake::verifyTestDesktop()) return 1;
    SetProcessDPIAware();
    try {
        HWND window = snake::createWindow(instance);
        {
            snake::Gpu gpu(window, smoke);
            if (benchmark) gpu.benchmark(glowBenchmark);
            else if (smoke) {
                snake::smokeAudio();
                snake::Frame defaults{0, snake::NONE};
                snake::loadDisplaySettings(defaults);
                snake::loadPlaySettings(defaults);
                snake::smokeTest(gpu, capture, defaults);
                snake::smokeDisplay(window, gpu);
                gpu.checkDiagnostics();
            } else {
                snake::play(window, gpu, show);
            }
        }
        DestroyWindow(window);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        if (!smoke && !benchmark) MessageBoxA(nullptr, error.what(), "Pure GPU Snake Res Lang", MB_ICONERROR);
        return 1;
    }
}
