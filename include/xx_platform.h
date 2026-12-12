#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include "xx_input_codes.h"

namespace xx {

    enum class SystemWindowMode { Windowed, Fullscreen, Borderless };

    struct SystemWindowSize {
        int width{};
        int height{};
    };

    struct SystemWindowDesc {
        int width{1280};
        int height{720};
        int minWidth{};
        int minHeight{};
        std::string_view title{"xx"}; // UTF-8; copied by Create.
        bool visible{true};
        bool disableIME{};
    };

    struct SystemWindowCallbacks {
        std::function<void(bool)> focus;
        // Physical client pixels. A minimized/zero-size window reports (0, 0).
        std::function<void(int, int)> resize;
        // GLFW-compatible numeric key, native scan code, PRESS/RELEASE, modifiers.
        // OS-generated key repeats are deliberately not delivered.
        std::function<void(int, int, int, int)> key;
        std::function<void(int, int, int)> mouseButton;
        // Physical client pixels, origin at top left; may be outside while captured.
        std::function<void(double, double)> mouseMove;
        // Historical GLFW/engine convention: positive x left, positive y up;
        // fractional ticks are preserved.
        std::function<void(double, double)> wheel;
        // Paint and modal move/size/menu refresh. Never recursively invoked.
        std::function<void()> refresh;
        std::function<void()> deviceChange;
        // Text editing receives repeats separately from the game key-state stream.
        std::function<void(int, int, int)> keyRepeat;
        // Committed Unicode scalar values, including IME results.
        std::function<void(char32_t)> character;
    };

    // HWND, UINT, WPARAM, LPARAM -> LRESULT, without including Windows headers.
    // Invoked before translation. Nonzero suppresses default processing only;
    // window bookkeeping and engine input still run (as with the old ImGui backend).
    // Attach only after the receiving backend is initialized; detach before shutdown.
    using NativeMessageHook = std::function<std::intptr_t(
        void*, unsigned, std::uintptr_t, std::intptr_t)>;

    // Owns one HWND. All operations/callbacks belong to the creating UI thread.
    // May Destroy/Create again, but must outlive any callback currently executing.
    // Callbacks may throw: exceptions are rethrown by Create/SetMode/PollEvents,
    // never unwound through the native Windows message dispatcher.
    class SystemWindow {
    public:
        SystemWindow();
        ~SystemWindow();
        SystemWindow(SystemWindow const&) = delete;
        SystemWindow& operator=(SystemWindow const&) = delete;
        SystemWindow(SystemWindow&&) = delete;
        SystemWindow& operator=(SystemWindow&&) = delete;

        bool Create(SystemWindowDesc const& desc, SystemWindowCallbacks callbacks = {});
        void Destroy() noexcept;
        // Drains the calling thread's queue, including WM_QUIT. Do not call from
        // a frame/refresh callback; nested pumping is intentionally ignored.
        void PollEvents();

        void* NativeHandle() const noexcept;
        SystemWindowSize ClientSize() const noexcept;
        bool Focused() const noexcept;
        bool Minimized() const noexcept;
        bool ShouldClose() const noexcept;
        void SetShouldClose(bool close = true) noexcept;
        bool SetClipboardText(std::string_view text);
        std::string GetClipboardText() const;

        void SetCallbacks(SystemWindowCallbacks callbacks);
        void SetNativeMessageHook(NativeMessageHook hook);
        void SetMinimumClientSize(int width, int height);
        void SetCursorVisible(bool visible);
        // Windowed: centered on primary work area; omitted size uses the last
        // windowed size. Fullscreen: primary display mode switch (0 uses desktop).
        // Borderless: primary monitor bounds, no display mode switch.
        // Only one SystemWindow may own an exclusive fullscreen display at a time.
        bool SetMode(SystemWindowMode mode, int width = 0, int height = 0);
        SystemWindowMode Mode() const noexcept;
        static SystemWindowSize PrimaryMonitorSize() noexcept;
        // Win32 error code from the most recent failed Create/SetMode (0 on success).
        unsigned long LastError() const noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };

    // One shared steady-clock origin, not a moving per-call/per-window epoch.
    // Reset at startup, before publishing timestamps or starting worker threads.
    double PlatformTime();
    void ResetPlatformTime();
    // Same thread-scoped IME policy as the original GameBase::DisableIME().
    void DisablePlatformIME() noexcept;

#if defined(_WIN32)
    // Entry helper for a windowed (GUI subsystem) build: splits the process command line
    // into UTF-8 argv (argv[0] is the executable path) and calls fn_. No console window
    // is created; inherited stdout / stderr handles keep working when they exist.
    // Declare WinMain / wWinMain in the application and forward to this.
    int WinMainUtf8(int (*fn_)(int, char**));
#endif

}
