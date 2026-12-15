#include "gpu.h"
#include <shellapi.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace snake {

// The window collects input edges only. The GPU decides when to turn, how
// fast to move and whether an action is legal in the current game mode.
static Frame input{0, NONE, 0, 0, 0};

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
        case VK_ESCAPE: PostQuitMessage(0); break;
        }
        return 0;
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
    const DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    const auto scale = std::min({1.0, (area.right - area.left - 40.0) / CANVAS_W,
                                (area.bottom - area.top - 80.0) / CANVAS_H});
    RECT rect{0, 0, LONG(CANVAS_W * scale), LONG(CANVAS_H * scale)};
    AdjustWindowRect(&rect, style, FALSE);
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"Pure GPU Snake", style,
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
    for (;;) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) return;
            DispatchMessageW(&message);
            // Preserve quick turns in message order, one per GPU submission.
            if (input.direction != NONE) break;
        }
        if (IsIconic(window) && !input.actions) {
            WaitMessage();
            continue;
        }

        // Subtract two absolute timestamps so fractional milliseconds carry
        // across frames. The shader owns the fixed-tick accumulator.
        input.timeMs = static_cast<uint>(duration_cast<milliseconds>(steady_clock::now() - start).count());
        input.deltaMs = std::min(input.timeMs - previous, 50u);
        previous = input.timeMs;
        // Present can process synchronous window messages. Clear consumed
        // events first so new input stays pending for the next frame.
        const Frame frame = input;
        input.direction = NONE;
        input.actions = 0;
        gpu.submit(frame);
    }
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
