#include "gpu.h"

#include <cstdio>
#include <exception>

// A hidden swap chain exercises the same submit path as the resource build.
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    if (!snake::verifyTestDesktop()) return 1;
    SetProcessDPIAware();
    HWND window = CreateWindowExW(0, L"STATIC", L"Snake baseline", WS_OVERLAPPEDWINDOW,
                                  CW_USEDEFAULT, CW_USEDEFAULT, 1280, 800, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    int result = 0;
    try {
        snake::Gpu gpu(window, false);
        gpu.benchmark();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        result = 1;
    }
    DestroyWindow(window);
    return result;
}
