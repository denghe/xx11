#include "pch.h"
#include "window.h"
#include "progress.h"
#include "capture.h"
#include "audio.h"
#include "resource.h"

namespace snake {

// Slider settings persist across frames. Game input is consumed once.
Frame input{0, NONE};
static uint currentMode = READY;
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

bool captureRequested = false;
static constexpr DWORD windowStyle = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
std::filesystem::path settingsPath;
bool panelOpen = false;
int* draggedOffset = nullptr;
static int grabOffset = 0;
static int initialOffset = 0;
static int initialThumb = 0;
static bool thumbMoved = false;
static uint draggedSlider = 0;
bool previewPending = false;
uint lastPreviewMs = 0;
// Grass scale follows the stage; each new stage snaps the slider.
// The meadow size the stage and level currently ask for, in percent.
static int grassStage = 0;

bool takeVolumePreview(uint now) {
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

int thumbPosition(const Slider& slider, int offset) {
    const double value = slider.origin + offset;
    return std::lround(slider.half * (slider.scale == SliderScale::Music ? 2 * MusicSliderPosition(float(value)) - 1 :
        slider.scale == SliderScale::Logarithmic ? std::log10(value / 100.0) :
        CenteredPosition(float(value), float(slider.minimum), float(slider.defaultValue), float(slider.maximum))));
}

void saveSetting(const wchar_t* section, const wchar_t* key, int value) {
    if (settingsPath.empty()) return;
    std::error_code error;
    std::filesystem::create_directories(settingsPath.parent_path(), error);
    const auto text = std::to_wstring(value);
    if (error || !WritePrivateProfileStringW(section, key, text.c_str(), settingsPath.c_str()))
        std::fprintf(stderr, "Cannot save %ls/%ls setting\n", section, key);
}

uint loadLanguage(LANGID system) {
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

int readOffset(const Slider& slider) {
    const int value = settingsPath.empty() ? slider.defaultValue :
        int(GetPrivateProfileIntW(slider.section, slider.key, slider.defaultValue, settingsPath.c_str()));
    return (value >= slider.minimum && value <= slider.maximum ? value : slider.defaultValue) - slider.origin;
}

void loadDisplaySettings(Frame& frame) {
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
    // Preserve display settings from older profiles without exposing extra controls.
    int radius = settingsPath.empty() ? DEFAULT_RADIUS :
        int(GetPrivateProfileIntW(L"Display", L"AppleGlowPercent", DEFAULT_RADIUS, settingsPath.c_str()));
    frame.glowOffset = (radius >= GLOW_MIN && radius <= GLOW_MAX ? radius : DEFAULT_RADIUS) - 100;
}

void loadPlaySettings(Frame& frame) {
    for (uint i = 1; i < sliders.size(); ++i)
        frame.*sliders[i].offset = readOffset(sliders[i]);
    auto visual = [](const wchar_t* key, int minimum, int maximum, int fallback) {
        int value = settingsPath.empty() ? fallback :
            int(GetPrivateProfileIntW(L"Display", key, fallback, settingsPath.c_str()));
        return value < minimum || value > maximum ? fallback : value;
    };
    frame.flowOffset = visual(L"PrismSpeedPercent", 0, FLOW_MAX, DEFAULT_FLOW) - 100;
    frame.auraOffset = visual(L"SnakeGlowPercent", 0, EFFECT_MAX, 100) - 100;

    frame.glowPowerOffset = visual(L"AppleGlowBrightnessPercent", GLOW_MIN, GLOW_MAX, DEFAULT_GLOW_POWER) - 100;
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
        std::lround(CenteredValue(mapped / float(slider.half), float(slider.minimum),
            float(slider.defaultValue), float(slider.maximum)));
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
    'A', 'W', 'S', 'D', 0, 'E', 0, 'P', VK_ESCAPE, 0, 0, 0, 0
};
uint mouseDirection = 0;
static uint heldUndoKeys = 0;
static uint undoKeyMask(WPARAM key) {
    return key == 'E' ? 1u : key == 'Q' ? 2u : 0u;
}
bool mouseUndoHeld = false;
static bool padUndoHeld = false;
static bool devicesChanged = false, resetPads = false;

bool undoHeld() {
    return heldUndoKeys || mouseUndoHeld || padUndoHeld;
}

// These views affect rendering only. The simulation remains paused.
uint pauseView() {
    if (undoHeld()) return PAUSE_REWIND;
    bool exposure = draggedOffset == &input.brightnessOffset;
    return exposure ? PAUSE_BRIGHTNESS : PAUSE_NORMAL;
}

// Use the movement clock instead of the operating system's keyboard repeat rate.
bool undoDue(const Frame& frame) {
    static uint elapsed = 0;
    static bool firstRepeat = false;
    if (frame.actions & ACTION_UNDO) {
        elapsed = 0;
        firstRepeat = true;
        return true;
    }
    if (!undoHeld()) return false;
    // Rewind repeats follow the slider pace, not the stage pace.
    elapsed += MovementUnits(frame.deltaMs, frame.speedOffset, firstRepeat, 100);
    if (elapsed < MOVE_PERIOD_UNITS) return false;
    firstRepeat = false;
    elapsed -= MOVE_PERIOD_UNITS;
    return true;
}

bool confirmPending = false;
static bool tabPending = false;
uint dialogChoice = 0;

static void setDialog(HWND window, uint action) {
    finishDrag(window);
    input.dialogAction = action;
    dialogChoice = action ? CANCEL_HIT : 0;
    confirmPending = tabPending = false;
    heldCount = input.heldDirection = input.hover = mouseDirection = 0;
    input.direction = NONE;
    input.actions &= ACTION_CHECK_DISPLAY | ACTION_BLUR;
    heldUndoKeys = 0;
    mouseUndoHeld = padUndoHeld = false;
}

static void resolveDialog(HWND window, uint choice) {
    if (choice != ACCEPT_HIT && choice != CANCEL_HIT) return;
    uint action = input.dialogAction;
    setDialog(window, 0);
    if (choice == CANCEL_HIT) return;
    if (action == DEFAULTS_HIT) restoreSliders();
    else if (action == RESET_HIT) input.actions |= ACTION_RESET;
    else if (action == EXIT_HIT) PostMessageW(window, WM_CLOSE, 0, 0);
}

static uint controlAt(HWND window, LPARAM position) {
    RECT client{};
    if (!GetClientRect(window, &client) || !client.right || !client.bottom) return 0;
    double sx = double(client.right) / CANVAS_W, sy = double(client.bottom) / CANVAS_H;
    if (input.fullscreenWidth) sx = sy = std::min(sx, sy);
    int x = int((GET_X_LPARAM(position) - client.right * 0.5) / sx + CANVAS_W * 0.5);
    int y = int((GET_Y_LPARAM(position) - client.bottom * 0.5) / sy + CANVAS_H * 0.5);
    if (dialogChoice) return DialogHit(x, y);
    if (panelOpen) {
        if (y < int(BOARD_Y) || y >= int(FOOTER_Y) || pauseView() == PAUSE_REWIND) return 0;
        if (uint hit = PauseHeaderHit(x, y, input.padHints)) return hit;
    }
    if (input.padHints && y >= int(FOOTER_Y) && x < MENU_LEFT) return PadHit(x, y);
    if (uint hit = FooterHit(x, y, currentMode)) return hit;
    return y < int(BOARD_Y) ? FlagHit(x, y) : KeyHit(x, y, panelOpen);
}

static void activate(WPARAM key) {
    if (std::find(std::begin(moveKeys), std::end(moveKeys), key) != std::end(moveKeys)) {
        updateDirection(key, true);
        return;
    }
    switch (key) {
    case VK_ESCAPE: input.actions |= ACTION_ESCAPE; break;
    case VK_SPACE: input.actions |= ACTION_START; break;
    case 'P': captureRequested = true; break;
    }
}

static bool requiresConfirmation(uint hit) {
    return hit == DEFAULTS_HIT || hit == RESET_HIT || hit == EXIT_HIT;
}

void activateItem(HWND hwnd, uint hit) {
    switch (hit) {
    case UNDO_HIT: input.actions |= ACTION_UNDO; break;
    case PRIMARY_HIT: input.actions |= ACTION_SPACE; break;
    case 5: input.actions ^= ACTION_SAFETY; break;
    case 7: toggleSound(); break;
    case DEFAULTS_HIT:
    case RESET_HIT:
    case EXIT_HIT: setDialog(hwnd, hit); break;
    case FULLSCREEN_HIT:
    case 11: toggleFullscreen(hwnd); input.hover = 0; break;
    case 12: input.vsyncOff ^= 1; break;
    case 13: input.actions ^= ACTION_TOGGLE_HDR; break;
    default: activate(footerKeys[hit - 1]); break;
    }
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM key, LPARAM flags) {
    switch (msg) {
    case WM_SYSKEYDOWN:
        if (!(flags & (1LL << 30))) input.padHints = 0;
        break;
    case WM_KEYDOWN:
        if (flags & (1LL << 30)) return 0;
        input.padHints = 0;
        if (key == 'F') {
            activateItem(hwnd, FULLSCREEN_HIT);
            return 0;
        }
        if (dialogChoice) {
            if (key == VK_ESCAPE) setDialog(hwnd, 0);
            else if (key == VK_RETURN || key == VK_SPACE) resolveDialog(hwnd, dialogChoice);
            else if (key == VK_TAB) dialogChoice = dialogChoice == CANCEL_HIT ? ACCEPT_HIT : CANCEL_HIT;
            else if (key == VK_LEFT || key == 'A' || key == VK_UP || key == 'W') dialogChoice = CANCEL_HIT;
            else if (key == VK_RIGHT || key == 'D' || key == VK_DOWN || key == 'S') dialogChoice = ACCEPT_HIT;
            return 0;
        }
        if (uint mask = undoKeyMask(key)) {
            heldUndoKeys |= mask;
            input.actions |= ACTION_UNDO;
            return 0;
        }
        if (panelOpen && (key == VK_RETURN || key == VK_SPACE)) confirmPending = true;
        else if (panelOpen && key == VK_TAB) tabPending = !tabPending;
        else activate(key);
        return 0;
    case WM_KEYUP:
        heldUndoKeys &= ~undoKeyMask(key);
        updateDirection(key, false);
        return 0;
    case WM_LBUTTONDOWN:
        input.hover = controlAt(hwnd, flags);
        if (dialogChoice) {
            resolveDialog(hwnd, input.hover);
            return 0;
        }
        if (input.hover == CONFIRM_HIT) {
            confirmPending = true;
            return 0;
        }
        if (requiresConfirmation(input.hover)) {
            activateItem(hwnd, input.hover);
            return 0;
        }
        if (input.hover == FLAG_CN || input.hover == FLAG_US) {
            input.language = input.hover == FLAG_CN ? LANG_ZH : LANG_EN;
            if (!settingsPath.empty()) {
                std::error_code error;
                std::filesystem::create_directories(settingsPath.parent_path(), error);
                if (error || !WritePrivateProfileStringW(L"Interface", L"Language",
                        input.language == LANG_ZH ? L"zh-CN" : L"en", settingsPath.c_str()))
                    std::fprintf(stderr, "Cannot save language preference\n");
            }
        } else if (input.hover == FREEZE_HIT) {
            activate(VK_SPACE);
        } else if (input.hover == FULLSCREEN_HIT) {
            activateItem(hwnd, FULLSCREEN_HIT);
        } else if (input.hover) {
            WPARAM hotkey = footerKeys[input.hover - 1];
            if (input.hover <= 4) {
                SetCapture(hwnd);
                input.direction = uint(std::find(std::begin(moveKeys), std::end(moveKeys), hotkey) -
                                       std::begin(moveKeys)) % 4;
                mouseDirection = input.direction + 1;
            } else {
                if (hotkey == 'E') {
                    SetCapture(hwnd);
                    mouseUndoHeld = GetCapture() == hwnd;
                }
                activateItem(hwnd, input.hover);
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
    case WM_DEVICECHANGE:
        devicesChanged = true;
        return TRUE;
    case WM_KILLFOCUS:
        if (dialogChoice) setDialog(hwnd, 0);
        confirmPending = tabPending = false;
        resetPads = true;
        padUndoHeld = false;
        previewPending = false;
        finishDrag(hwnd);
        heldUndoKeys = 0;
        mouseUndoHeld = false;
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

struct PauseMenu {
    size_t index{};
    uint held = NONE, since{}, repeatAt{}, clock{};
    const Slider* dirty{};
    bool waitForRelease{};

    void commit() {
        if (!dirty) return;
        saveSetting(dirty->section, dirty->key, dirty->origin + input.*dirty->offset);
        dirty = nullptr;
    }

    void update(HWND window, PadInput& pad) {
        clock += input.deltaMs;
        if (pad.direction == NONE) waitForRelease = false;
        if (!panelOpen) {
            confirmPending = tabPending = false;
            commit();
            index = 0;
            held = NONE;
            if (waitForRelease && !pad.turn) pad.direction = NONE;
            return;
        }
        waitForRelease = pad.direction != NONE;
        if (dialogChoice) {
            commit();
            held = NONE;
            if (pad.pause || pad.start) setDialog(window, 0);
            else if (pad.undo) resolveDialog(window, dialogChoice);
            else if (pad.turn) dialogChoice = pad.direction == LEFT || pad.direction == UP ? CANCEL_HIT : ACCEPT_HIT;
            pad = {};
            return;
        }
        const bool keyPress = input.direction != NONE;
        const bool turn = input.padHints ? pad.turn : keyPress;
        const uint direction = input.padHints ? pad.direction : keyPress ? input.direction :
                               input.heldDirection ? input.heldDirection - 1 : NONE;
        if (direction != held || turn) {
            commit();
            held = turn ? direction : NONE;
            since = clock;
            repeatAt = 360;
        }
        uint elapsed = clock - since;
        bool tick = turn;
        if (held != NONE && elapsed >= repeatAt) {
            tick = true;
            repeatAt = elapsed + (held == UP || held == DOWN ? 135 : 65);
        }
        if ((pad.activity || keyPress || confirmPending || tabPending) && draggedOffset) finishDrag(window);
        if (pad.start || pad.undo || pad.pause || confirmPending) {
            confirmPending = false;
            commit();
            held = NONE;
            if (pad.start || pad.pause) {
                input.actions |= ACTION_SPACE;
            } else if (requiresConfirmation(menuItems[index])) {
                activateItem(window, menuItems[index]);
                pad = {};
            } else if (menuItems[index] <= FOOTER_COUNT) {
                activateItem(window, menuItems[index]);
            }
        } else if (tabPending || pad.leftShoulder != pad.rightShoulder ||
                   (turn && (held == LEFT || held == RIGHT) && menuItems[index] <= EXIT_HIT)) {
            commit();
            bool right = tabPending ? index < rightColumn :
                         pad.leftShoulder != pad.rightShoulder ? pad.rightShoulder : held == RIGHT;
            // A held direction must not start adjusting a slider after crossing columns.
            held = NONE;
            const auto row = index < rightColumn ? index : index - rightColumn;
            index = right ? rightColumn + std::min(row, rightRows - 1) : row;
        } else if (tick && (held == DOWN || held == UP)) {
            constexpr size_t count = std::size(menuItems);
            index = (index + (held == DOWN ? 1 : count - 1)) % count;
        } else if (tick && (held == LEFT || held == RIGHT)) {
            for (const auto& slider : sliders) {
                if (uint(slider.y) != menuItems[index]) continue;
                int& offset = input.*slider.offset;
                int step = elapsed < 800 ? 1 : std::max(1, (slider.maximum - slider.minimum) / 60);
                int value = slider.origin + offset;
                int next = std::clamp(value + (held == RIGHT ? step : -step), slider.minimum, slider.maximum);
                if (next != value) {
                    offset = next - slider.origin;
                    dirty = &slider;
                    if (slider.offset == &Frame::volumeOffset) previewPending = true;
                }
                break;
            }
        }
        pad.direction = NONE;
        tabPending = false;
        pad.turn = pad.pause = pad.start = false;
        pad.undo = pad.undoHeld = false;
    }
};
static PauseMenu pauseMenu;

void syncMode(HWND window, uint mode) {
    if (currentMode == mode) return;
    if (MenuOpen(mode) || ClockFrozen(mode) || MenuOpen(currentMode) || ClockFrozen(currentMode)) {
        input.hover = 0;
        heldCount = input.heldDirection = 0;
        pauseMenu.commit();
        input.dialogAction = dialogChoice = 0;
        pauseMenu.index = 0;
        pauseMenu.held = NONE;
    }
    currentMode = mode;
    panelOpen = MenuOpen(mode);
    if (!panelOpen && draggedOffset) finishDrag(window);
}

Frame gameFrame(HWND window, PadInput pad) {
    if (pad.activity) input.padHints = 1;
    else if (pad.disconnected) input.padHints = 0;
    pauseMenu.update(window, pad);
    if (pad.fullscreen) activateItem(window, FULLSCREEN_HIT);
    if (pad.select) captureRequested = true;
    padUndoHeld = pad.undoHeld && (pad.undo || padUndoHeld);
    Frame frame = input;
    if (panelOpen) {
        frame.menuFocus = dialogChoice ? dialogChoice : menuItems[pauseMenu.index];
        frame.direction = NONE;
        frame.heldDirection = 0;
    }
    if (pad.pause || pad.start) frame.actions |= ACTION_SPACE;
    else if (pad.freeze && !panelOpen && ShowFreeze(currentMode)) frame.actions |= ACTION_START;
    if (pad.undo) frame.actions |= ACTION_UNDO;
    if (pad.turn && frame.direction == NONE) frame.direction = pad.direction;
    if (!frame.heldDirection && pad.direction != NONE) frame.heldDirection = pad.direction + 1;
    if (mouseDirection && !panelOpen) frame.heldDirection = mouseDirection;
    frame.pauseView = pauseView();
    return frame;
}

static void play(HWND window, Gpu& gpu, Gamepads& pads, Audio& audio, int show) {
    using namespace std::chrono;
    const auto start = steady_clock::now();
    const auto seed = static_cast<uint>(start.time_since_epoch().count());
    wchar_t local[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, local)) && local[0]) {
        settingsPath = std::filesystem::path(local) / "PureGpuSnakeResLang" / "settings.ini";
    } else {
        DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
        if (!length) length = GetEnvironmentVariableW(L"USERPROFILE", local, MAX_PATH);
        if (length) settingsPath = std::filesystem::path(local) / "PureGpuSnakeResLang" / "settings.ini";
    }
    if (settingsPath.empty()) {
        wchar_t module[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(nullptr, module, MAX_PATH);
        if (length) settingsPath = std::filesystem::path(module).parent_path() / "PureGpuSnakeResLang" / "settings.ini";
    }
    input.language = loadLanguage(GetUserDefaultUILanguage());
    loadDisplaySettings(input);
    loadPlaySettings(input);
    audio.initialize();
    audio.setMuted(input.soundOff != 0);
    audio.setVolume(100 + input.volumeOffset);
    audio.setMusicVolume(DEFAULT_MUSIC_VOLUME + input.musicOffset);
    gpu.enableSoundEvents();
    Progress progress(settingsPath.empty() ? std::filesystem::path{} : settingsPath.parent_path() / "progress.mdb");
    TurnBuffer turns;
    std::vector<GameState> completed;
    auto saveProgress = [&](bool sync) {
        gpu.drainProgress(completed, sync);
        for (const auto& state : completed) progress.observe(state);
        if (!completed.empty()) {
            turns.observe(completed.back().header);
            syncMode(window, completed.back().header.mode);
        }
        input.saveError = progress.error();
    };
    gpu.trackProgress();
    Frame initial = input;
    if (progress.load()) {
        syncMode(window, progress.state().header.mode);
        gpu.restoreState(progress.state());
        initial.actions = ACTION_CHECK_DISPLAY;
    } else initial.actions = ACTION_INIT;
    audio.startPlaylist();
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
                pauseMenu.commit();
                saveProgress(true);
                return;
            }
            DispatchMessageW(&message);
            // Preserve quick turns in message order, one per GPU submission.
            if (input.direction != NONE || (input.actions & (ACTION_UNDO | ACTION_START | ACTION_ESCAPE)) || tabPending || confirmPending) break;
        }
        auto pad = pads.poll(!resetPads && GetFocus() == window && !IsIconic(window), devicesChanged);
        if (resetPads || IsIconic(window)) pauseMenu.commit();
        devicesChanged = resetPads = false;
        if (IsIconic(window) && !input.actions && !capture.valid()) {
            saveProgress(true);
            WaitMessage();
            rate = FrameRate{steady_clock::now()};
            continue;
        }

        // Subtract two absolute timestamps so fractional milliseconds carry
        // across frames. The shader owns the fixed-tick accumulator.
        const uint now = static_cast<uint>(duration_cast<milliseconds>(steady_clock::now() - start).count());
        // The endless stage speeds the spectrum up as the level rises.
        const uint stage = std::max(1u, progress.state().header.stage);
        const uint level = SnakeLevel(progress.state().header.shedCount);
        advanceClock(input, now - previous, currentMode, FlowSteps(stage, level), pad.freeze && !pad.pause && !pad.start);
        previous = now;
        // The meadow is fixed: 20,000 plants, sized by the stage and the endless level.
        const int grassTarget = GrassScaleForStage(stage, level);
        if (grassTarget != grassStage) {
            grassStage = grassTarget;
            input.grassScaleOffset = grassTarget - DEFAULT_GRASS_SCALE;
        }
        Frame frame = gameFrame(window, pad);
        // The stage and level set the pace; the slider stays the player's baseline.
        frame.pacePercent = uint(StageSpeedPercent(stage, level));
        if (steady_clock::now() >= hideStatus || captureRequested) frame.captureStatus = input.captureStatus = 0;
        const auto request = captureRequested;
        captureRequested = false;
        // Present can process synchronous window messages. Clear consumed
        // events first so new input stays pending for the next frame.
        frame.fps = rate.fps;
        const bool rewind = undoDue(frame);
        const bool repeatRewind = !(frame.actions & ACTION_UNDO);
        bool rewound = false;
        if (rewind || undoHeld()) {
            frame.direction = NONE;
            frame.heldDirection = 0;
        }
        if (rewind && ((frame.actions & ACTION_UNDO) || progress.state().header.undoCount)) {
            saveProgress(true);
            rewound = rewindGame(progress, gpu);
            if (rewound) {
                syncMode(window, FROZEN);
                frame.pauseView = pauseView();
                frame.menuFocus = frame.dialogAction = 0;
            }
        }
        if (undoHeld() || rewind) frame.actions |= ACTION_UNDO;
        turns.prepare(frame);
        input.direction = NONE;
        input.actions = 0;
        gpu.submit(frame);
        audio.setMuted(input.soundOff != 0);
        audio.setVolume(100 + input.volumeOffset);
        audio.setMusicVolume(DEFAULT_MUSIC_VOLUME + input.musicOffset);
        if (rewound) audio.playRewind(repeatRewind);
        if (takeVolumePreview(input.timeMs)) audio.play(SOUND_APPLE);
        audio.play(gpu.takeSoundEvents());
        // Resolve mode changes before routing the next controller event.
        saveProgress((frame.actions & (ACTION_SPACE | ACTION_ESCAPE | ACTION_START | ACTION_RESET | ACTION_BLUR | ACTION_UNDO)) != 0);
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
        std::optional<snake::Audio> audio;
        if (!smoke && !benchmark) audio.emplace();
        HWND window = snake::createWindow(instance);
        {
            snake::Gamepads pads(window);
            if (smoke) pads.smoke();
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
                snake::play(window, gpu, pads, *audio, show);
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
