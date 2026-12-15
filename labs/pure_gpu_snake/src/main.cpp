#include "gpu.h"
#include "capture.h"
#include <shellapi.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <future>
#include <stdexcept>
#include <string_view>

namespace snake {

// Display settings persist across frames. Game input is consumed once.
static Frame input{0, NONE};
static bool captureRequested = false;
static constexpr DWORD windowStyle = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;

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
        case VK_F2:    input.showLevels ^= 1; break;
        case 'P':      captureRequested = true; break;
        case VK_ESCAPE: PostQuitMessage(0); break;
        }
        return 0;
    case WM_MOVE:
    case WM_DISPLAYCHANGE:
        input.actions |= ACTION_CHECK_DISPLAY;
        break;
    case WM_KILLFOCUS:
        input.actions |= ACTION_BLUR;
        return 0;
    case WM_CLOSE:
        PostQuitMessage(0); // Release the swap chain before destroying its window.
        return 0;
    }
    return DefWindowProcW(hwnd, msg, key, flags);
}

static HWND createWindow(HINSTANCE instance) {
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpfnWndProc = windowProc;
    wc.lpszClassName = L"PureGpuSnake";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc)) throw std::runtime_error("Window registration failed");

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

static void play(HWND window, Gpu& gpu, int show) {
    using namespace std::chrono;
    const auto start = steady_clock::now();
    const auto seed = static_cast<uint>(start.time_since_epoch().count());
    gpu.submit({0, NONE, ACTION_INIT, seed, 0});
    ShowWindow(window, show);

    uint previous = 0;
    std::future<Screenshot> capture;
    bool captureHdr = false;
    auto hideStatus = start;
    for (;;) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) return;
            DispatchMessageW(&message);
            // Preserve quick turns in message order, one per GPU submission.
            if (input.direction != NONE) break;
        }
        if (IsIconic(window) && !input.actions && !capture.valid()) {
            WaitMessage();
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
        const Frame frame = input;
        input.direction = NONE;
        input.actions = 0;
        gpu.submit(frame);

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

static void smokeDisplay(HWND window, Gpu& gpu) {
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
    press(VK_F2);
    if (!input.showLevels) throw std::runtime_error("Showing white levels failed");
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
    press(VK_F2);
    if (input.showLevels) throw std::runtime_error("Hiding white levels failed");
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
