#include "gpu.h"
#include "capture.h"
#include "resource.h"
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <future>
#include <stdexcept>
#include <string_view>

namespace snake {

// Display settings persist across frames. Game input is consumed once.
static Frame input{0, NONE};
static bool captureRequested = false;
static constexpr DWORD windowStyle = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
static constexpr float defaultZoom = 16.0f;
static std::filesystem::path settingsPath;
static int* draggedOffset = nullptr;
static bool draggedSpeed = false;
static int grabOffset = 0;
static int initialOffset = 0;
static int initialThumb = 0;
static float initialSpeed = 1.0f;
static int speedInitialThumb = 0;
static int speedGrabOffset = 0;
static constexpr float defaultSpeed = 1.0f;

static void loadBrightness(Frame& frame) {
    auto read = [](const wchar_t* key, int fallback) {
        if (settingsPath.empty()) return fallback;
        const UINT value = GetPrivateProfileIntW(L"Display", key, fallback, settingsPath.c_str());
        return value >= BRIGHTNESS_MIN && value <= BRIGHTNESS_MAX ? int(value) : fallback;
    };
    // Older files stored absolute percentages, sometimes with one shared value.
    auto relative = [](int value, int base) {
        if (!value) return 100;
        return std::clamp((value * 100 + base / 2) / base, BRIGHTNESS_MIN, BRIGHTNESS_MAX);
    };
    const int scene = read(L"Brightness", 0);
    const int rim = read(L"RimBrightness", scene);
    frame.brightnessOffset = read(L"ScenePercent", relative(scene, BASE_SCENE_PERCENT)) - 100;
    frame.rimBrightnessOffset = read(L"RimPercent", relative(rim, BASE_RIM_PERCENT)) - 100;
}

static void finishDrag(HWND window) {
    if (!draggedOffset && !draggedSpeed) return;
    const bool brightnessChanged = draggedOffset && *draggedOffset != initialOffset;
    draggedOffset = nullptr;
    draggedSpeed = false;
    if (GetCapture() == window) ReleaseCapture();
    if (!brightnessChanged) return;
    std::error_code error;
    if (!settingsPath.empty()) std::filesystem::create_directories(settingsPath.parent_path(), error);
    if (settingsPath.empty() || error) {
        std::fprintf(stderr, "Cannot create settings directory\n");
        return;
    }
    auto save = [](const wchar_t* key, int offset) {
        const auto value = std::to_wstring(100 + offset);
        if (!WritePrivateProfileStringW(L"Display", key, value.c_str(), settingsPath.c_str()))
            std::fprintf(stderr, "Cannot save %ls setting\n", key);
    };
    save(L"RimPercent", input.rimBrightnessOffset);
    save(L"ScenePercent", input.brightnessOffset);
}

static void adjustBrightness(HWND window, LPARAM position, bool start) {
    RECT client{};
    if (!GetClientRect(window, &client) || !client.right || !client.bottom) return;
    // Invert DXGI window scaling or the centered fullscreen fit in DrawGame.
    double sx = double(client.right) / CANVAS_W, sy = double(client.bottom) / CANVAS_H;
    if (input.fullscreenWidth) sx = sy = std::min(sx, sy);
    const int x = std::lround((GET_X_LPARAM(position) - client.right * 0.5) / sx + CANVAS_W * 0.5 - SLIDER_X);
    if (start) {
        if (std::abs(x) > SLIDER_HALF + 10) return;
        const int y = std::lround((GET_Y_LPARAM(position) - client.bottom * 0.5) / sy + CANVAS_H * 0.5);
        int* offset;
        if (std::abs(y - SCENE_SLIDER_Y) <= 14) offset = &input.brightnessOffset;
        else if (std::abs(y - RIM_SLIDER_Y) <= 14) offset = &input.rimBrightnessOffset;
        else return;
        SetCapture(window);
        if (GetCapture() == window) draggedOffset = offset;
    }
    if (!draggedOffset) return;
    if (start) {
        initialOffset = *draggedOffset;
        initialThumb = std::lround(SLIDER_HALF * std::log10((100 + initialOffset) / 100.0));
        grabOffset = std::abs(x - initialThumb) <= 8 && x != 0 ? x - initialThumb : 0;
    }
    const int step = std::clamp(x - grabOffset, -SLIDER_HALF, SLIDER_HALF);
    // A loaded percentage may fall between two pixels on the track.
    *draggedOffset = step == initialThumb ? initialOffset :
                     std::lround(100 * std::pow(10.0, double(step) / SLIDER_HALF)) - 100;
}

static float speedFraction(float speed) {
    speed = std::clamp(speed, SPEED_MIN, SPEED_MAX);
    return speed >= 1 ? float(std::log10(speed) / std::log10(SPEED_MAX)) :
                        float(-std::log10(speed) / std::log10(SPEED_MIN));
}

static float speedFromThumb(int step) {
    const float t = float(step) / SPEED_HALF;
    return t >= 0 ? float(std::pow(10.0, double(t) * std::log10(SPEED_MAX))) :
                    float(std::pow(10.0, -double(t) * std::log10(SPEED_MIN)));
}

static void adjustSpeed(HWND window, LPARAM position, bool start) {
    RECT client{};
    if (!GetClientRect(window, &client) || !client.right || !client.bottom) return;
    double sx = double(client.right) / CANVAS_W, sy = double(client.bottom) / CANVAS_H;
    if (input.fullscreenWidth) sx = sy = std::min(sx, sy);
    const int x = std::lround((GET_X_LPARAM(position) - client.right * 0.5) / sx + CANVAS_W * 0.5 - SPEED_X);
    if (start) {
        const int y = std::lround((GET_Y_LPARAM(position) - client.bottom * 0.5) / sy + CANVAS_H * 0.5);
        if (std::abs(x) > SPEED_HALF + 10 || std::abs(y - SPEED_Y) > 14) return;
        SetCapture(window);
        if (GetCapture() == window) draggedSpeed = true;
    }
    if (!draggedSpeed) return;
    if (start) {
        initialSpeed = input.speed;
        speedInitialThumb = std::lround(SPEED_HALF * speedFraction(initialSpeed));
        speedGrabOffset = std::abs(x - speedInitialThumb) <= 8 && x != 0 ? x - speedInitialThumb : 0;
    }
    const int step = std::clamp(x - speedGrabOffset, -SPEED_HALF, SPEED_HALF);
    input.speed = step == speedInitialThumb ? initialSpeed : speedFromThumb(step);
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

static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM key, LPARAM flags) {
    switch (msg) {
    case WM_KEYDOWN:
        if (flags & (1LL << 30)) return 0; // Ignore keyboard auto-repeat.
        switch (key) {
        case VK_LEFT:  case 'A': input.direction = LEFT; break;
        case VK_RIGHT: case 'D': input.direction = RIGHT; break;
        case VK_UP:    case 'W': input.direction = UP; break;
        case VK_DOWN:  case 'S': input.direction = DOWN; break;
        case VK_SPACE: input.actions |= ACTION_SPACE; break;
        case 'R':      input.actions |= ACTION_RESET; break;
        case 'F':      toggleFullscreen(hwnd); break;
        case 'V':      input.vsyncOff ^= 1; break;
        case 'H':      input.actions ^= ACTION_TOGGLE_HDR; break;
        case 'G':      input.actions |= ACTION_TOGGLE_AUTO; break;
        case 'P':      captureRequested = true; break;
        case VK_ESCAPE: PostQuitMessage(0); break;
        }
        return 0;
    case WM_LBUTTONDOWN:
        adjustBrightness(hwnd, flags, true);
        adjustSpeed(hwnd, flags, true);
        return 0;
    case WM_MOUSEMOVE:
        if (draggedOffset) adjustBrightness(hwnd, flags, false);
        if (draggedSpeed) adjustSpeed(hwnd, flags, false);
        return 0;
    case WM_MOUSEWHEEL: {
        POINT cursor{GET_X_LPARAM(flags), GET_Y_LPARAM(flags)};
        if (!ScreenToClient(hwnd, &cursor)) return 0;
        RECT client{};
        if (!GetClientRect(hwnd, &client) || !client.right || !client.bottom) return 0;
        double sx = double(client.right) / CANVAS_W, sy = double(client.bottom) / CANVAS_H;
        if (input.fullscreenWidth) sx = sy = std::min(sx, sy);
        const double x = (cursor.x - client.right * 0.5) / sx + CANVAS_W * 0.5;
        const double y = (cursor.y - client.bottom * 0.5) / sy + CANVAS_H * 0.5;
        if (x < BOARD_X || x >= BOARD_X + BOARD_W || y < BOARD_Y || y >= BOARD_Y + BOARD_H) return 0;
        const float fit = std::min(float(BOARD_W) / COLS, float(BOARD_H) / ROWS);
        const float current = input.zoom > 0 ? input.zoom : defaultZoom;
        const float factor = std::pow(1.15f, GET_WHEEL_DELTA_WPARAM(key) / 120.0f);
        input.zoom = std::clamp(current * factor, fit, 48.0f);
        return 0;
    }
    case WM_LBUTTONUP:
        if (draggedOffset) adjustBrightness(hwnd, flags, false);
        if (draggedSpeed) adjustSpeed(hwnd, flags, false);
        finishDrag(hwnd);
        return 0;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        finishDrag(hwnd);
        break;
    case WM_MOVE:
    case WM_DISPLAYCHANGE:
        input.actions |= ACTION_CHECK_DISPLAY;
        break;
    case WM_KILLFOCUS:
        finishDrag(hwnd);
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
    wc.lpszClassName = L"PureGpuSnake";
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_SNAKE));
    wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_SNAKE), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&wc)) throw std::runtime_error("Window registration failed");

    // Keep the logical grid fixed. DXGI scales the canvas down on small screens.
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    const auto scale = std::min({1.0, (area.right - area.left - 40.0) / CANVAS_W,
                                (area.bottom - area.top - 80.0) / CANVAS_H});
    RECT rect{0, 0, LONG(CANVAS_W * scale), LONG(CANVAS_H * scale)};
    AdjustWindowRect(&rect, windowStyle, FALSE);
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"Pure GPU Snake", windowStyle,
                                  CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                                  rect.bottom - rect.top, nullptr, nullptr, instance, nullptr);
    if (!window) throw std::runtime_error("Could not create game window");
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

static void play(HWND window, Gpu& gpu, int show) {
    using namespace std::chrono;
    const auto start = steady_clock::now();
    const auto seed = static_cast<uint>(start.time_since_epoch().count());
    wchar_t local[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, local)))
        settingsPath = std::filesystem::path(local) / "PureGpuSnake" / "settings.ini";
    loadBrightness(input);
    if (input.zoom <= 0) input.zoom = defaultZoom;
    if (input.speed <= 0) input.speed = defaultSpeed;
    Frame initial = input;
    initial.actions = ACTION_INIT;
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
                return;
            }
            DispatchMessageW(&message);
            // Preserve quick turns in message order, one per GPU submission.
            if (input.direction != NONE) break;
        }
        if (IsIconic(window) && !input.actions && !capture.valid()) {
            WaitMessage();
            rate = FrameRate{steady_clock::now()};
            continue;
        }

        // Subtract two absolute timestamps so fractional milliseconds carry
        // across frames. The shader owns the fixed-tick accumulator.
        input.timeMs = static_cast<uint>(duration_cast<milliseconds>(steady_clock::now() - start).count());
        input.deltaMs = std::min(input.timeMs - previous, 50u);
        previous = input.timeMs;
        if (steady_clock::now() >= hideStatus || captureRequested) input.captureStatus = 0;
        const auto request = captureRequested;
        captureRequested = false;
        // Present can process synchronous window messages. Clear consumed
        // events first so new input stays pending for the next frame.
        Frame frame = input;
        frame.fps = rate.fps;
        input.direction = NONE;
        input.actions = 0;
        gpu.submit(frame);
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
    auto mouse = [&](UINT message, int dx, int trackY) {
        int x = std::lround(client.right * 0.5 + (SLIDER_X + dx - CANVAS_W * 0.5) * sx);
        int y = std::lround(client.bottom * 0.5 + (trackY - CANVAS_H * 0.5) * sy);
        windowProc(window, message, message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y));
    };
    auto saved = [](int scene, int rim) {
        Frame restored{};
        loadBrightness(restored);
        return 100 + restored.brightnessOffset == scene && 100 + restored.rimBrightnessOffset == rim;
    };
    const bool hadSettings = std::filesystem::exists(settingsPath);
    mouse(WM_LBUTTONDOWN, -SLIDER_HALF, 150);
    if (draggedOffset || input.brightnessOffset || input.rimBrightnessOffset)
        throw std::runtime_error("Slider accepted a click on the board");
    mouse(WM_LBUTTONDOWN, 0, SCENE_SLIDER_Y);
    mouse(WM_LBUTTONUP, 0, SCENE_SLIDER_Y);
    mouse(WM_LBUTTONDOWN, 0, RIM_SLIDER_Y);
    mouse(WM_MOUSEMOVE, 50, RIM_SLIDER_Y);
    mouse(WM_LBUTTONUP, 0, RIM_SLIDER_Y);
    if (std::filesystem::exists(settingsPath) != hadSettings || !saved(100, 100))
        throw std::runtime_error("Unchanged sliders created settings");
    mouse(WM_LBUTTONDOWN, 0, SCENE_SLIDER_Y);
    mouse(WM_MOUSEMOVE, -SLIDER_HALF - 50, RIM_SLIDER_Y);
    if (!draggedOffset || 100 + input.brightnessOffset != BRIGHTNESS_MIN ||
        input.rimBrightnessOffset || !saved(100, 100))
        throw std::runtime_error("Scene drag crossed tracks or saved too early");
    mouse(WM_LBUTTONUP, -SLIDER_HALF - 50, RIM_SLIDER_Y);
    mouse(WM_MOUSEMOVE, 0, SCENE_SLIDER_Y);
    if (draggedOffset || GetCapture() == window || !saved(BRIGHTNESS_MIN, 100))
        throw std::runtime_error("Scene slider release failed");
    mouse(WM_LBUTTONDOWN, 0, RIM_SLIDER_Y);
    mouse(WM_LBUTTONUP, SLIDER_HALF + 50, SCENE_SLIDER_Y);
    if (100 + input.brightnessOffset != BRIGHTNESS_MIN || 100 + input.rimBrightnessOffset != BRIGHTNESS_MAX ||
        !saved(BRIGHTNESS_MIN, BRIGHTNESS_MAX)) throw std::runtime_error("Independent slider save failed");
    mouse(WM_LBUTTONDOWN, 0, SCENE_SLIDER_Y);
    ReleaseCapture();
    if (draggedOffset || !saved(100, BRIGHTNESS_MAX))
        throw std::runtime_error("Scene slider capture loss failed");
    mouse(WM_LBUTTONDOWN, 0, RIM_SLIDER_Y);
    mouse(WM_LBUTTONUP, 0, RIM_SLIDER_Y);
    if (!saved(100, 100))
        throw std::runtime_error("Slider reset failed");
}

static void smokeDisplay(HWND window, Gpu& gpu) {
    using namespace std::chrono;
    input.speed = defaultSpeed;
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
        if (key == 'H' && !(frame.actions & ACTION_TOGGLE_HDR))
            throw std::runtime_error("HDR key or repeat handling failed");
        gpu.submit(frame);
    };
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
    Frame legacy{};
    loadBrightness(legacy);
    if (legacy.brightnessOffset != -66 || legacy.rimBrightnessOffset != 275)
        throw std::runtime_error("Legacy brightness migration failed");
    WritePrivateProfileStringW(L"Display", L"Brightness", L"219", temp);
    WritePrivateProfileStringW(L"Display", L"RimBrightness", L"20", temp);
    loadBrightness(legacy);
    if (legacy.brightnessOffset || legacy.rimBrightnessOffset)
        throw std::runtime_error("Calibrated brightness migration failed");
    if (!DeleteFileW(temp)) throw std::runtime_error("Cannot clear temporary settings file");
    loadBrightness(input);
    if (input.brightnessOffset || input.rimBrightnessOffset || std::filesystem::exists(settingsPath))
        throw std::runtime_error("Expected 100% on both sliders without creating settings");
    smokeSliders(window);
    input.speed = defaultSpeed;
    RECT speedClient{};
    if (!GetClientRect(window, &speedClient)) throw std::runtime_error("Cannot query speed client area");
    double speedSx = double(speedClient.right) / CANVAS_W, speedSy = double(speedClient.bottom) / CANVAS_H;
    if (input.fullscreenWidth) speedSx = speedSy = std::min(speedSx, speedSy);
    auto clickSpeed = [&](int dx) {
        int x = std::lround(speedClient.right * 0.5 + (SPEED_X + dx - CANVAS_W * 0.5) * speedSx);
        int y = std::lround(speedClient.bottom * 0.5 + (SPEED_Y - CANVAS_H * 0.5) * speedSy);
        windowProc(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        windowProc(window, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
    };
    clickSpeed(80);
    if (!(input.speed > 1.0f) || input.speed > SPEED_MAX)
        throw std::runtime_error("Speed slider did not increase speed");
    clickSpeed(-SPEED_HALF);
    if (input.speed < 0.19f || input.speed > 0.21f)
        throw std::runtime_error("Speed slider did not reach 0.2x");
    clickSpeed(SPEED_HALF);
    if (std::abs(input.speed - SPEED_MAX) > 1.0f)
        throw std::runtime_error("Speed slider did not reach 10000x");
    input.speed = defaultSpeed;
    const float zoomBefore = input.zoom;
    RECT zoomClient{};
    if (!GetClientRect(window, &zoomClient)) throw std::runtime_error("Cannot query wheel client area");
    POINT zoomPoint{zoomClient.right / 2, zoomClient.bottom / 2};
    if (!ClientToScreen(window, &zoomPoint)) throw std::runtime_error("Cannot map wheel position");
    windowProc(window, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(zoomPoint.x, zoomPoint.y));
    if (!(input.zoom > zoomBefore)) throw std::runtime_error("Mouse wheel did not zoom the board");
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
    std::puts("Both sliders passed (window, fullscreen, mouse capture, legacy settings, save and reload).");
    press('H');
    if (gpu.hdrStatus() != initialHdr) throw std::runtime_error("Restoring SDR failed");
    press('F');
    if (input.fullscreenWidth || !input.vsyncOff || !GetWindowRect(window, &after) ||
        !EqualRect(&after, &before) || !(GetWindowLongW(window, GWL_STYLE) & WS_CAPTION))
        throw std::runtime_error("Window restoration failed");
    press('V');
    if (input.vsyncOff) throw std::runtime_error("Enabling VSync failed");
    std::puts("Display smoke passed (fullscreen, window restoration, VSync, HDR, key repeat).");
}

} // namespace snake

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    bool smoke = false, capture = false;
    int count = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 1; args && i < count; ++i) {
        std::wstring_view option(args[i]);
        if (option == L"--smoke") smoke = true;
        if (option == L"--capture") capture = true;
    }
    LocalFree(args);

    if (smoke) std::setvbuf(stdout, nullptr, _IONBF, 0);
    SetProcessDPIAware();
    try {
        HWND window = snake::createWindow(instance);
        {
            snake::Gpu gpu(window, smoke);
            if (smoke) {
                snake::smokeTest(gpu, capture);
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
        if (!smoke) MessageBoxA(nullptr, error.what(), "Pure GPU Snake", MB_ICONERROR);
        return 1;
    }
}
