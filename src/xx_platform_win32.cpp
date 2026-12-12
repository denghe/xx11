#include "xx_includes.h"
#include "xx_platform.h"

#ifndef _WIN32
#error xx_platform_win32.cpp requires Windows.
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>
#include <imm.h>
#include <mmsystem.h>
#include <shellapi.h>

// Constants are stable, but older MinGW SDKs hide them behind WINVER guards.
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02e0
#endif
#ifndef WM_MOUSEHWHEEL
#define WM_MOUSEHWHEEL 0x020e
#endif

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "imm32.lib")
#endif

namespace xx {
    // Reuse the engine's clock for the platform time origin.
    double NowSteadyEpochSeconds();

    namespace {
        std::atomic<double>& TimeOrigin() {
            static std::atomic<double> value{NowSteadyEpochSeconds()};
            return value;
        }

        constexpr wchar_t WindowClassName[] = L"xx2.Win32.Window.v1";
        constexpr UINT_PTR RefreshTimer = 0x585832;
        constexpr DWORD WindowStyle = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
        constexpr DWORD PopupStyle = WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;

        void EnablePixelCoordinates() {
            // Prefer PMv2, with runtime fallbacks for older Windows. Setting the
            // UI thread also handles a host that selected a process DPI mode first.
            static bool const processConfigured = [] {
                auto user = GetModuleHandleW(L"user32.dll");
                using SetContext = BOOL(WINAPI*)(HANDLE);
                auto setContext = reinterpret_cast<SetContext>(GetProcAddress(user, "SetProcessDpiAwarenessContext"));
                if (setContext && setContext(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) return true;
                auto shcore = LoadLibraryW(L"shcore.dll");
                if (shcore) {
                    using SetAwareness = HRESULT(WINAPI*)(int);
                    auto setAwareness = reinterpret_cast<SetAwareness>(GetProcAddress(shcore, "SetProcessDpiAwareness"));
                    auto result = setAwareness ? setAwareness(2) : E_NOTIMPL;
                    FreeLibrary(shcore);
                    if (SUCCEEDED(result)) return true;
                }
                using SetLegacyAwareness = BOOL(WINAPI*)();
                auto setLegacyAwareness = reinterpret_cast<SetLegacyAwareness>(GetProcAddress(user, "SetProcessDPIAware"));
                if (setLegacyAwareness) setLegacyAwareness();
                return true;
            }();
            (void)processConfigured;
            using SetThreadContext = HANDLE(WINAPI*)(HANDLE);
            auto setThreadContext = reinterpret_cast<SetThreadContext>(
                GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext"));
            if (setThreadContext) setThreadContext(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)));
        }

        MONITORINFOEXW PrimaryMonitor() {
            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);
            GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), reinterpret_cast<MONITORINFO*>(&info));
            return info;
        }

        UINT WindowDpi(HWND hwnd) {
            using GetDpi = UINT(WINAPI*)(HWND);
            auto getDpi = reinterpret_cast<GetDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
            if (getDpi && hwnd) return getDpi(hwnd);
            using GetSystemDpi = UINT(WINAPI*)();
            auto getSystemDpi = reinterpret_cast<GetSystemDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForSystem"));
            if (getSystemDpi) return getSystemDpi();
            auto dc = GetDC(nullptr);
            auto dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
            if (dc) ReleaseDC(nullptr, dc);
            return dpi > 0 ? static_cast<UINT>(dpi) : 96;
        }

        RECT OuterRect(int width, int height, DWORD style, DWORD exStyle, UINT dpi) {
            RECT rect{0, 0, width, height};
            using AdjustForDpi = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
            auto adjust = reinterpret_cast<AdjustForDpi>(
                GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi"));
            if (!adjust || !adjust(&rect, style, FALSE, exStyle, dpi))
                AdjustWindowRectEx(&rect, style, FALSE, exStyle);
            return rect;
        }

        bool ValidSize(int width, int height) {
            constexpr auto limit = (std::numeric_limits<int>::max)() / 4;
            return width > 0 && height > 0 && width < limit && height < limit;
        }

        int Modifiers() {
            int mods{};
            if (GetKeyState(VK_SHIFT) & 0x8000) mods |= GLFW_MOD_SHIFT;
            if (GetKeyState(VK_CONTROL) & 0x8000) mods |= GLFW_MOD_CONTROL;
            if (GetKeyState(VK_MENU) & 0x8000) mods |= GLFW_MOD_ALT;
            if ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) mods |= GLFW_MOD_SUPER;
            // Match GLFW's default, where lock-key modifiers are not enabled.
            return mods;
        }

        // Physical PC scan codes, mapped to the historical US-layout input IDs.
        // This table is xx2's implementation; it does not link or call GLFW.
        std::array<int, 512> const& KeyTable() {
            static auto const table = [] {
                std::array<int, 512> keys{};
                keys.fill(GLFW_KEY_UNKNOWN);
                keys[0x01] = GLFW_KEY_ESCAPE;
                for (int i = 0; i < 9; ++i) keys[0x02 + i] = GLFW_KEY_1 + i;
                keys[0x0b] = GLFW_KEY_0;
                keys[0x0c] = GLFW_KEY_MINUS; keys[0x0d] = GLFW_KEY_EQUAL;
                keys[0x0e] = GLFW_KEY_BACKSPACE; keys[0x0f] = GLFW_KEY_TAB;
                char const top[] = "QWERTYUIOP";
                for (int i = 0; i < 10; ++i) keys[0x10 + i] = top[i];
                keys[0x1a] = GLFW_KEY_LEFT_BRACKET; keys[0x1b] = GLFW_KEY_RIGHT_BRACKET;
                keys[0x1c] = GLFW_KEY_ENTER; keys[0x1d] = GLFW_KEY_LEFT_CONTROL;
                char const middle[] = "ASDFGHJKL";
                for (int i = 0; i < 9; ++i) keys[0x1e + i] = middle[i];
                keys[0x27] = GLFW_KEY_SEMICOLON; keys[0x28] = GLFW_KEY_APOSTROPHE;
                keys[0x29] = GLFW_KEY_GRAVE_ACCENT; keys[0x2a] = GLFW_KEY_LEFT_SHIFT;
                keys[0x2b] = GLFW_KEY_BACKSLASH;
                char const bottom[] = "ZXCVBNM";
                for (int i = 0; i < 7; ++i) keys[0x2c + i] = bottom[i];
                keys[0x33] = GLFW_KEY_COMMA; keys[0x34] = GLFW_KEY_PERIOD;
                keys[0x35] = GLFW_KEY_SLASH; keys[0x36] = GLFW_KEY_RIGHT_SHIFT;
                keys[0x37] = GLFW_KEY_KP_MULTIPLY; keys[0x38] = GLFW_KEY_LEFT_ALT;
                keys[0x39] = GLFW_KEY_SPACE; keys[0x3a] = GLFW_KEY_CAPS_LOCK;
                for (int i = 0; i < 10; ++i) keys[0x3b + i] = GLFW_KEY_F1 + i;
                keys[0x45] = GLFW_KEY_NUM_LOCK; keys[0x46] = GLFW_KEY_SCROLL_LOCK;
                keys[0x47] = GLFW_KEY_KP_7; keys[0x48] = GLFW_KEY_KP_8; keys[0x49] = GLFW_KEY_KP_9;
                keys[0x4a] = GLFW_KEY_KP_SUBTRACT;
                keys[0x4b] = GLFW_KEY_KP_4; keys[0x4c] = GLFW_KEY_KP_5; keys[0x4d] = GLFW_KEY_KP_6;
                keys[0x4e] = GLFW_KEY_KP_ADD;
                keys[0x4f] = GLFW_KEY_KP_1; keys[0x50] = GLFW_KEY_KP_2; keys[0x51] = GLFW_KEY_KP_3;
                keys[0x52] = GLFW_KEY_KP_0; keys[0x53] = GLFW_KEY_KP_DECIMAL;
                keys[0x56] = GLFW_KEY_WORLD_2;
                keys[0x57] = GLFW_KEY_F11; keys[0x58] = GLFW_KEY_F12;
                keys[0x59] = GLFW_KEY_KP_EQUAL;
                for (int i = 0; i < 11; ++i) keys[0x64 + i] = GLFW_KEY_F13 + i;
                keys[0x76] = GLFW_KEY_F24;
                keys[0x11c] = GLFW_KEY_KP_ENTER; keys[0x11d] = GLFW_KEY_RIGHT_CONTROL;
                keys[0x135] = GLFW_KEY_KP_DIVIDE; keys[0x137] = GLFW_KEY_PRINT_SCREEN;
                keys[0x138] = GLFW_KEY_RIGHT_ALT; keys[0x145] = GLFW_KEY_NUM_LOCK;
                keys[0x147] = GLFW_KEY_HOME; keys[0x148] = GLFW_KEY_UP; keys[0x149] = GLFW_KEY_PAGE_UP;
                keys[0x14b] = GLFW_KEY_LEFT; keys[0x14d] = GLFW_KEY_RIGHT;
                keys[0x14f] = GLFW_KEY_END; keys[0x150] = GLFW_KEY_DOWN; keys[0x151] = GLFW_KEY_PAGE_DOWN;
                keys[0x152] = GLFW_KEY_INSERT; keys[0x153] = GLFW_KEY_DELETE;
                keys[0x15b] = GLFW_KEY_LEFT_SUPER; keys[0x15c] = GLFW_KEY_RIGHT_SUPER;
                keys[0x15d] = GLFW_KEY_MENU;
                return keys;
            }();
            return table;
        }

        bool SetStyle(HWND hwnd, int index, LONG_PTR value) {
            SetLastError(0);
            return SetWindowLongPtrW(hwnd, index, value) != 0 || GetLastError() == 0;
        }

        struct ClipboardScope {
            bool opened;
            explicit ClipboardScope(HWND hwnd) : opened(OpenClipboard(hwnd) != FALSE) {}
            ~ClipboardScope() { if (opened) CloseClipboard(); }
        };

        struct GlobalMemoryLock {
            HGLOBAL memory;
            void* data;
            explicit GlobalMemoryLock(HGLOBAL memory_) : memory(memory_), data(GlobalLock(memory)) {}
            ~GlobalMemoryLock() { if (data) GlobalUnlock(memory); }
        };
    }

    struct SystemWindow::Impl {
        HWND hwnd{};
        SystemWindowCallbacks callbacks;
        NativeMessageHook hook;
        std::exception_ptr exception;
        std::array<bool, GLFW_KEY_LAST + 1> keys{};
        std::array<int, GLFW_KEY_LAST + 1> scans{};
        std::array<bool, GLFW_MOUSE_BUTTON_LAST + 1> buttons{};
        char16_t highSurrogate{};
        bool composing{};
        SystemWindowSize size{};
        SystemWindowSize windowedSize{};
        int minWidth{}, minHeight{};
        SystemWindowMode mode{SystemWindowMode::Windowed};
        bool close{}, focused{}, minimized{}, cursorVisible{true};
        bool creating{}, destroying{}, changing{}, pumping{}, refreshing{};
        unsigned callbackDepth{}, modalDepth{};
        DWORD error{};
        DEVMODEW desktopMode{}, fullscreenMode{};
        std::wstring displayName;
        bool displayChanged{};
        static Impl* fullscreenOwner;

        void SaveException() noexcept {
            if (!exception) exception = std::current_exception();
            close = true;
        }
        void RethrowException() {
            if (auto value = std::exchange(exception, {})) std::rethrow_exception(value);
        }
        template<typename F, typename... Args>
        void Notify(F const& function, Args... args) noexcept {
            if (creating || destroying || exception || !function) return;
            ++callbackDepth;
            try {
                // Callbacks may replace the callback set or destroy the HWND.
                auto copy = function;
                copy(args...);
            } catch (...) { SaveException(); }
            --callbackDepth;
        }
        void Resize(bool iconified, bool force = false) {
            RECT rect{};
            auto next = SystemWindowSize{};
            if (!iconified && hwnd && GetClientRect(hwnd, &rect)) {
                next = {rect.right - rect.left, rect.bottom - rect.top};
            }
            minimized = iconified || next.width == 0 || next.height == 0;
            if (minimized) next = {};
            bool changed = next.width != size.width || next.height != size.height;
            size = next;
            if (!minimized && mode == SystemWindowMode::Windowed && !changing && !IsZoomed(hwnd))
                windowedSize = size;
            if (!changing && (changed || force)) Notify(callbacks.resize, size.width, size.height);
        }
        void Refresh() {
            // Only render inside the outer message pump. This excludes synchronous
            // paint sent by frame/DX calls and suppresses nested modal refresh.
            if (!pumping || refreshing || callbackDepth || changing || minimized || close) return;
            refreshing = true;
            Notify(callbacks.refresh);
            refreshing = false;
        }
        void Key(int key, int scan, int action, int mods) {
            if (key < 0 || key > GLFW_KEY_LAST) return;
            auto down = action == GLFW_PRESS;
            if (keys[key] == down) return;
            keys[key] = down;
            scans[key] = scan;
            Notify(callbacks.key, key, scan, action, mods);
        }
        void ReleaseButtons() {
            auto previous = buttons;
            buttons.fill(false);
            if (GetCapture() == hwnd) ReleaseCapture();
            for (int i = 0; i <= GLFW_MOUSE_BUTTON_LAST; ++i)
                if (previous[i]) Notify(callbacks.mouseButton, i, GLFW_RELEASE, 0);
        }
        void ReleaseInput() {
            highSurrogate = {};
            composing = false;
            auto previous = keys;
            keys.fill(false);
            for (int i = 0; i <= GLFW_KEY_LAST; ++i)
                if (previous[i]) Notify(callbacks.key, i, scans[i], GLFW_RELEASE, 0);
            ReleaseButtons();
        }

        void Character(char16_t c) {
            if (c >= 0xd800 && c <= 0xdbff) {
                highSurrogate = c;
                return;
            }
            auto high = std::exchange(highSurrogate, char16_t{});
            if (c >= 0xdc00 && c <= 0xdfff) {
                if (high) Notify(callbacks.character, char32_t(0x10000 + ((high - 0xd800) << 10) + (c - 0xdc00)));
                return;
            }
            Notify(callbacks.character, char32_t(c));
        }
        void RestoreDisplay(bool releaseOwner) noexcept {
            if (displayChanged) {
                ChangeDisplaySettingsExW(displayName.c_str(), &desktopMode, nullptr, 0, nullptr);
                displayChanged = false;
            }
            if (releaseOwner && fullscreenOwner == this) fullscreenOwner = nullptr;
        }
        bool ApplyDisplay(DEVMODEW& requested) {
            auto result = ChangeDisplaySettingsExW(displayName.c_str(), &requested, nullptr, CDS_FULLSCREEN, nullptr);
            if (result != DISP_CHANGE_SUCCESSFUL) {
                error = ERROR_NOT_SUPPORTED;
                return false;
            }
            displayChanged = true;
            fullscreenOwner = this;
            return true;
        }

        static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) noexcept {
            auto self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (msg == WM_NCCREATE) {
                self = static_cast<Impl*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
                self->hwnd = hwnd;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            }
            if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
            LRESULT result{};
            try { result = self->Message(hwnd, msg, wp, lp); }
            catch (...) { self->SaveException(); }
            if (msg == WM_NCDESTROY) {
                self->RestoreDisplay(true);
                self->hwnd = nullptr;
                self->close = true;
                self->size = {};
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return result;
        }

        LRESULT Message(HWND handle, UINT msg, WPARAM wp, LPARAM lp) {
            LRESULT hookResult{};
            if (hook && !destroying && !exception) {
                try {
                    auto copy = hook;
                    ++callbackDepth;
                    try { hookResult = copy(handle, msg, wp, lp); }
                    catch (...) { SaveException(); }
                    --callbackDepth;
                } catch (...) { SaveException(); }
            }
            switch (msg) {
            case WM_CLOSE:
                close = true; // Renderer shutdown owns final HWND destruction.
                return 0;
            case WM_DESTROY:
                close = true;
                ReleaseInput();
                return 0;
            case WM_SETFOCUS:
                focused = true;
                if (mode == SystemWindowMode::Fullscreen && !changing && fullscreenOwner == this) {
                    changing = true;
                    if (ApplyDisplay(fullscreenMode)) {
                        auto monitor = PrimaryMonitor();
                        SetWindowPos(handle, HWND_TOP, monitor.rcMonitor.left, monitor.rcMonitor.top,
                            static_cast<int>(fullscreenMode.dmPelsWidth), static_cast<int>(fullscreenMode.dmPelsHeight),
                            SWP_NOACTIVATE | SWP_FRAMECHANGED);
                    } else close = true;
                    changing = false;
                    Resize(IsIconic(handle) != FALSE, true);
                }
                Notify(callbacks.focus, true);
                return 0;
            case WM_KILLFOCUS:
                focused = false;
                Notify(callbacks.focus, false);
                ReleaseInput();
                if (hwnd && mode == SystemWindowMode::Fullscreen && !changing) {
                    changing = true;
                    RestoreDisplay(false);
                    ShowWindow(handle, SW_MINIMIZE);
                    changing = false;
                    Resize(true, true);
                }
                return 0;
            case WM_SIZE:
                Resize(wp == SIZE_MINIMIZED);
                return 0;
            case WM_GETMINMAXINFO:
                if (mode == SystemWindowMode::Windowed) {
                    auto info = reinterpret_cast<MINMAXINFO*>(lp);
                    auto rect = OuterRect(minWidth, minHeight,
                        static_cast<DWORD>(GetWindowLongPtrW(handle, GWL_STYLE)),
                        static_cast<DWORD>(GetWindowLongPtrW(handle, GWL_EXSTYLE)), WindowDpi(handle));
                    if (minWidth > 0) info->ptMinTrackSize.x = rect.right - rect.left;
                    if (minHeight > 0) info->ptMinTrackSize.y = rect.bottom - rect.top;
                }
                return 0;
            case WM_DPICHANGED: {
                if (mode == SystemWindowMode::Windowed) {
                    auto rect = reinterpret_cast<RECT*>(lp);
                    SetWindowPos(handle, nullptr, rect->left, rect->top,
                        rect->right - rect->left, rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
                }
                Resize(IsIconic(handle) != FALSE);
                return 0;
            }
            case WM_SETCURSOR:
                if (LOWORD(lp) == HTCLIENT) {
                    if (hookResult) return hookResult;
                    SetCursor(cursorVisible ? LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)) : nullptr);
                    return TRUE;
                }
                break;
            case WM_MOUSEMOVE:
                Notify(callbacks.mouseMove, static_cast<double>(GET_X_LPARAM(lp)), static_cast<double>(GET_Y_LPARAM(lp)));
                return 0;
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
            case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
            case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK:
            case WM_XBUTTONDOWN: case WM_XBUTTONUP: case WM_XBUTTONDBLCLK: {
                int button;
                if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK)
                    button = GLFW_MOUSE_BUTTON_LEFT;
                else if (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP || msg == WM_RBUTTONDBLCLK)
                    button = GLFW_MOUSE_BUTTON_RIGHT;
                else if (msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP || msg == WM_MBUTTONDBLCLK)
                    button = GLFW_MOUSE_BUTTON_MIDDLE;
                else button = GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? GLFW_MOUSE_BUTTON_4 : GLFW_MOUSE_BUTTON_5;
                bool down = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDOWN
                    || msg == WM_RBUTTONDBLCLK || msg == WM_MBUTTONDOWN || msg == WM_MBUTTONDBLCLK
                    || msg == WM_XBUTTONDOWN || msg == WM_XBUTTONDBLCLK;
                if (down) SetCapture(handle);
                if (buttons[button] != down) {
                    buttons[button] = down;
                    Notify(callbacks.mouseButton, button, down ? GLFW_PRESS : GLFW_RELEASE, Modifiers());
                }
                if (!down && GetCapture() == handle
                    && std::none_of(buttons.begin(), buttons.end(), [](bool value) { return value; })) ReleaseCapture();
                return (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP || msg == WM_XBUTTONDBLCLK) ? TRUE : 0;
            }
            case WM_CAPTURECHANGED:
                if (reinterpret_cast<HWND>(lp) != handle) ReleaseButtons();
                return 0;
            case WM_CANCELMODE:
                ReleaseInput();
                break;
            case WM_MOUSEWHEEL:
                Notify(callbacks.wheel, 0.0, static_cast<double>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA);
                return 0;
            case WM_MOUSEHWHEEL:
                Notify(callbacks.wheel, -static_cast<double>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA, 0.0);
                return 0;
            case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: {
                bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
                if (wp == VK_PROCESSKEY) return 0; // IME owns the corresponding key.
                // Windows injects a left-Control message before AltGr. Do not
                // turn AltGr into a persistent/phantom engine Control press.
                if (wp == VK_CONTROL && !(lp & 0x01000000)) {
                    MSG next{};
                    if (PeekMessageW(&next, nullptr, 0, 0, PM_NOREMOVE)
                        && (next.message == WM_KEYDOWN || next.message == WM_SYSKEYDOWN
                            || next.message == WM_KEYUP || next.message == WM_SYSKEYUP)
                        && next.wParam == VK_MENU && (next.lParam & 0x01000000)
                        && next.time == static_cast<DWORD>(GetMessageTime())) return 0;
                }
                auto scan = static_cast<int>((static_cast<std::uintptr_t>(lp) >> 16) & 0x1ff);
                if ((scan & 0xff) == 0) scan = static_cast<int>(MapVirtualKeyW(static_cast<UINT>(wp), MAPVK_VK_TO_VSC));
                int key = scan < static_cast<int>(KeyTable().size()) ? KeyTable()[scan] : GLFW_KEY_UNKNOWN;
                if (wp == VK_PAUSE) key = GLFW_KEY_PAUSE;
                if (wp == VK_SNAPSHOT) key = GLFW_KEY_PRINT_SCREEN;
                if (wp == VK_NUMLOCK) key = GLFW_KEY_NUM_LOCK;
                int mods = Modifiers();
                if (lp & 0x20000000) mods |= GLFW_MOD_ALT;
                bool modifier = key == GLFW_KEY_LEFT_SHIFT || key == GLFW_KEY_RIGHT_SHIFT
                    || key == GLFW_KEY_LEFT_CONTROL || key == GLFW_KEY_RIGHT_CONTROL
                    || key == GLFW_KEY_LEFT_ALT || key == GLFW_KEY_RIGHT_ALT
                    || key == GLFW_KEY_LEFT_SUPER || key == GLFW_KEY_RIGHT_SUPER;
                if (down && composing && !modifier) return 0;
                if (down) {
                    if (!(lp & 0x40000000)) Key(key, scan, GLFW_PRESS, mods);
                    else if (key >= 0 && key <= GLFW_KEY_LAST && keys[key]) Notify(callbacks.keyRepeat, key, scan, mods);
                } else {
                    // Print Screen commonly supplies only a native key-up.
                    if (key == GLFW_KEY_PRINT_SCREEN && !keys[key]) Key(key, scan, GLFW_PRESS, mods);
                    Key(key, scan, GLFW_RELEASE, mods);
                }
                // In particular, Alt+Enter is delivered above, but never passed
                // to the OS menu/beep path. Alt+F4 still requests normal close.
                if (down && wp == VK_F4 && (mods & GLFW_MOD_ALT) && !hookResult)
                    return DefWindowProcW(handle, msg, wp, lp);
                return 0;
            }
            case WM_IME_STARTCOMPOSITION:
                composing = true;
                highSurrogate = {};
                break;
            case WM_IME_ENDCOMPOSITION:
                composing = false;
                break;
            case WM_CHAR:
                Character(static_cast<char16_t>(wp));
                return 0;
            case WM_UNICHAR:
                if (wp == UNICODE_NOCHAR) return TRUE;
                highSurrogate = {};
                if (wp <= 0x10ffff && !(wp >= 0xd800 && wp <= 0xdfff))
                    Notify(callbacks.character, static_cast<char32_t>(wp));
                return 0;
            case WM_SYSCHAR:
                return 0;
            case WM_SYSCOMMAND:
                if ((wp & 0xfff0) == SC_KEYMENU) return 0;
                if (mode != SystemWindowMode::Windowed && ((wp & 0xfff0) == SC_SCREENSAVE || (wp & 0xfff0) == SC_MONITORPOWER)) return 0;
                break;
            case WM_PAINT: {
                PAINTSTRUCT paint{};
                BeginPaint(handle, &paint);
                EndPaint(handle, &paint);
                Refresh();
                return 0;
            }
            case WM_ERASEBKGND:
                return TRUE;
            case WM_ENTERSIZEMOVE: case WM_ENTERMENULOOP:
                ++modalDepth;
                SetTimer(handle, RefreshTimer, 16, nullptr);
                return 0;
            case WM_EXITSIZEMOVE: case WM_EXITMENULOOP:
                if (modalDepth) --modalDepth;
                if (!modalDepth) KillTimer(handle, RefreshTimer);
                Resize(IsIconic(handle) != FALSE);
                Refresh();
                return 0;
            case WM_TIMER:
                if (wp == RefreshTimer) { Refresh(); return 0; }
                break;
            case WM_DEVICECHANGE:
                Notify(callbacks.deviceChange);
                break;
            }
            return hookResult ? hookResult : DefWindowProcW(handle, msg, wp, lp);
        }
    };

    SystemWindow::Impl* SystemWindow::Impl::fullscreenOwner{};

    SystemWindow::SystemWindow() : impl(std::make_unique<Impl>()) {}
    SystemWindow::~SystemWindow() { Destroy(); }

    bool SystemWindow::Create(SystemWindowDesc const& desc, SystemWindowCallbacks callbacks) {
        auto& state = *impl;
        state.error = 0;
        if (state.hwnd || state.callbackDepth || state.pumping) { state.error = ERROR_BUSY; return false; }
        if (!ValidSize(desc.width, desc.height) || desc.minWidth < 0 || desc.minHeight < 0
            || desc.minWidth >= (std::numeric_limits<int>::max)() / 4
            || desc.minHeight >= (std::numeric_limits<int>::max)() / 4
            || desc.title.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
            state.error = ERROR_INVALID_PARAMETER;
            return false;
        }
        EnablePixelCoordinates();
        if (desc.disableIME) DisablePlatformIME();
        auto count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, desc.title.data(), static_cast<int>(desc.title.size()), nullptr, 0);
        if (count == 0 && !desc.title.empty()) { state.error = GetLastError(); return false; }
        std::wstring title(static_cast<std::size_t>(count), L'\0');
        if (count) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, desc.title.data(), static_cast<int>(desc.title.size()), title.data(), count);
        static ATOM const registered = [] {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
            wc.lpfnWndProc = Impl::WndProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
            wc.lpszClassName = WindowClassName;
            return RegisterClassExW(&wc);
        }();
        if (!registered) { state.error = ERROR_CANNOT_FIND_WND_CLASS; return false; }
        state.callbacks = std::move(callbacks);
        state.exception = {};
        state.close = state.focused = state.minimized = false;
        state.mode = SystemWindowMode::Windowed;
        state.keys.fill(false);
        state.buttons.fill(false);
        state.highSurrogate = {};
        state.composing = false;
        state.modalDepth = 0;
        state.minWidth = desc.minWidth;
        state.minHeight = desc.minHeight;
        state.windowedSize = {(std::max)(desc.width, desc.minWidth), (std::max)(desc.height, desc.minHeight)};
        auto rect = OuterRect(state.windowedSize.width, state.windowedSize.height, WindowStyle, WS_EX_APPWINDOW, WindowDpi(nullptr));
        auto monitor = PrimaryMonitor();
        int width = rect.right - rect.left, height = rect.bottom - rect.top;
        int x = monitor.rcWork.left + (std::max)(0L, (monitor.rcWork.right - monitor.rcWork.left - width) / 2);
        int y = monitor.rcWork.top + (std::max)(0L, (monitor.rcWork.bottom - monitor.rcWork.top - height) / 2);
        state.creating = true;
        auto hwnd = CreateWindowExW(WS_EX_APPWINDOW, WindowClassName, title.c_str(), WindowStyle,
            x, y, width, height, nullptr, nullptr, GetModuleHandleW(nullptr), &state);
        auto createError = hwnd ? 0 : GetLastError();
        if (hwnd && desc.visible) ShowWindow(hwnd, SW_SHOW);
        if (hwnd) {
            state.focused = GetFocus() == hwnd;
            state.Resize(IsIconic(hwnd) != FALSE);
        }
        state.creating = false;
        if (!hwnd) { state.error = createError ? createError : ERROR_CANNOT_MAKE; state.RethrowException(); return false; }
        state.RethrowException();
        return true;
    }

    void SystemWindow::Destroy() noexcept {
        auto& state = *impl;
        if (state.destroying) return;
        state.destroying = true;
        state.hook = {};
        state.callbacks = {};
        state.RestoreDisplay(true);
        if (state.hwnd) {
            KillTimer(state.hwnd, RefreshTimer);
            if (GetCapture() == state.hwnd) ReleaseCapture();
            DestroyWindow(state.hwnd);
        }
        state.keys.fill(false);
        state.buttons.fill(false);
        state.focused = false;
        state.close = true;
        state.size = {};
        state.destroying = false;
    }

    void SystemWindow::PollEvents() {
        auto& state = *impl;
        if (state.pumping || state.callbackDepth) return;
        state.pumping = true;
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                state.close = true;
                // Preserve the thread-wide quit for another SystemWindow/host pump.
                PostQuitMessage(static_cast<int>(msg.wParam));
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (state.exception) break;
        }
        if (state.focused) {
            // Windows can omit a Shift key-up when both Shift keys are held.
            for (auto pair : {std::pair{GLFW_KEY_LEFT_SHIFT, VK_LSHIFT}, std::pair{GLFW_KEY_RIGHT_SHIFT, VK_RSHIFT}})
                if (state.keys[pair.first] && !(GetKeyState(pair.second) & 0x8000))
                    state.Key(pair.first, state.scans[pair.first], GLFW_RELEASE, Modifiers());
        }
        state.pumping = false;
        state.RethrowException();
    }

    void* SystemWindow::NativeHandle() const noexcept { return impl->hwnd; }
    SystemWindowSize SystemWindow::ClientSize() const noexcept { return impl->size; }
    bool SystemWindow::Focused() const noexcept { return impl->focused; }
    bool SystemWindow::Minimized() const noexcept { return impl->minimized; }
    bool SystemWindow::ShouldClose() const noexcept { return impl->close; }
    void SystemWindow::SetShouldClose(bool value) noexcept { impl->close = value; }

    bool SystemWindow::SetClipboardText(std::string_view text) {
        if (!impl->hwnd || text.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return false;
        auto count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
        if (!count && !text.empty()) return false;
        auto memory = GlobalAlloc(GMEM_MOVEABLE, (static_cast<std::size_t>(count) + 1) * sizeof(wchar_t));
        if (!memory) return false;
        {
            GlobalMemoryLock lock(memory);
            if (!lock.data) {
                GlobalFree(memory);
                return false;
            }
            auto dest = static_cast<wchar_t*>(lock.data);
            if (count) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), dest, count);
            dest[count] = L'\0';
        }
        ClipboardScope clipboard(impl->hwnd);
        if (!clipboard.opened || !EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, memory)) {
            GlobalFree(memory);
            return false;
        }
        return true; // The clipboard owns memory after SetClipboardData succeeds.
    }

    std::string SystemWindow::GetClipboardText() const {
        if (!impl->hwnd) return {};
        ClipboardScope clipboard(impl->hwnd);
        if (!clipboard.opened) return {};
        auto memory = GetClipboardData(CF_UNICODETEXT);
        if (!memory) return {};
        GlobalMemoryLock lock(memory);
        if (!lock.data) return {};
        auto data = static_cast<wchar_t const*>(lock.data);
        auto limit = GlobalSize(memory) / sizeof(wchar_t);
        std::size_t length{};
        while (length < limit && data[length]) ++length;
        if (length == limit || length > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return {};
        auto count = WideCharToMultiByte(CP_UTF8, 0, data, static_cast<int>(length), nullptr, 0, nullptr, nullptr);
        std::string text(static_cast<std::size_t>(count), '\0');
        if (count) WideCharToMultiByte(CP_UTF8, 0, data, static_cast<int>(length), text.data(), count, nullptr, nullptr);
        return text;
    }
    void SystemWindow::SetCallbacks(SystemWindowCallbacks callbacks) { impl->callbacks = std::move(callbacks); }
    void SystemWindow::SetNativeMessageHook(NativeMessageHook hook) { impl->hook = std::move(hook); }
    void SystemWindow::SetMinimumClientSize(int width, int height) {
        constexpr auto limit = (std::numeric_limits<int>::max)() / 4 - 1;
        impl->minWidth = std::clamp(width, 0, limit);
        impl->minHeight = std::clamp(height, 0, limit);
    }
    void SystemWindow::SetCursorVisible(bool visible) {
        impl->cursorVisible = visible;
        if (!impl->hwnd) return;
        POINT point{};
        if (GetCursorPos(&point) && WindowFromPoint(point) == impl->hwnd) {
            ScreenToClient(impl->hwnd, &point);
            RECT rect{};
            GetClientRect(impl->hwnd, &rect);
            if (PtInRect(&rect, point)) SetCursor(visible ? LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)) : nullptr);
        }
    }

    bool SystemWindow::SetMode(SystemWindowMode mode, int width, int height) {
        auto& state = *impl;
        state.error = 0;
        if (!state.hwnd) { state.error = ERROR_INVALID_WINDOW_HANDLE; return false; }
        if (state.changing || state.destroying) { state.error = ERROR_BUSY; return false; }
        if (mode != SystemWindowMode::Windowed && mode != SystemWindowMode::Fullscreen && mode != SystemWindowMode::Borderless) {
            state.error = ERROR_INVALID_PARAMETER; return false;
        }
        if (mode == SystemWindowMode::Fullscreen && Impl::fullscreenOwner && Impl::fullscreenOwner != &state) {
            state.error = ERROR_BUSY; return false;
        }
        auto oldMode = state.mode;
        auto oldStyle = GetWindowLongPtrW(state.hwnd, GWL_STYLE);
        auto oldExStyle = GetWindowLongPtrW(state.hwnd, GWL_EXSTYLE);
        RECT oldRect{};
        GetWindowRect(state.hwnd, &oldRect);
        auto oldFullscreen = state.fullscreenMode;
        auto oldDesktop = state.desktopMode;
        auto oldDisplay = state.displayName;
        auto wasDisplayChanged = state.displayChanged;
        auto monitor = PrimaryMonitor();
        DEVMODEW requested{};
        if (mode == SystemWindowMode::Fullscreen) {
            requested.dmSize = sizeof(requested);
            if (oldMode == SystemWindowMode::Fullscreen) requested = state.desktopMode;
            else if (!EnumDisplaySettingsExW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &requested, 0)) {
                state.error = GetLastError(); if (!state.error) state.error = ERROR_NOT_SUPPORTED; return false;
            }
            if (width <= 0 || height <= 0) { width = static_cast<int>(requested.dmPelsWidth); height = static_cast<int>(requested.dmPelsHeight); }
        } else if (mode == SystemWindowMode::Windowed) {
            if (width <= 0 || height <= 0) { width = state.windowedSize.width; height = state.windowedSize.height; }
            width = (std::max)(width, state.minWidth); height = (std::max)(height, state.minHeight);
        } else { width = monitor.rcMonitor.right - monitor.rcMonitor.left; height = monitor.rcMonitor.bottom - monitor.rcMonitor.top; }
        if (!ValidSize(width, height)) { state.error = ERROR_INVALID_PARAMETER; return false; }
        state.changing = true;
        if (mode == SystemWindowMode::Fullscreen) {
            if (oldMode != SystemWindowMode::Fullscreen) {
                state.desktopMode = requested;
                state.displayName = monitor.szDevice;
            }
            requested.dmPelsWidth = static_cast<DWORD>(width);
            requested.dmPelsHeight = static_cast<DWORD>(height);
            requested.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
            if (!state.ApplyDisplay(requested)) { state.changing = false; state.RethrowException(); return false; }
            state.fullscreenMode = requested;
            monitor = PrimaryMonitor();
        } else {
            state.RestoreDisplay(true);
            monitor = PrimaryMonitor();
            if (mode == SystemWindowMode::Borderless) {
                width = static_cast<int>(monitor.rcMonitor.right - monitor.rcMonitor.left);
                height = static_cast<int>(monitor.rcMonitor.bottom - monitor.rcMonitor.top);
            }
        }
        state.mode = mode;
        if (IsIconic(state.hwnd) || IsZoomed(state.hwnd)) ShowWindow(state.hwnd, SW_RESTORE);
        DWORD style = mode == SystemWindowMode::Windowed ? WindowStyle : PopupStyle;
        DWORD exStyle = WS_EX_APPWINDOW;
        auto rect = OuterRect(width, height, style, exStyle, WindowDpi(state.hwnd));
        int outerWidth = mode == SystemWindowMode::Windowed ? rect.right - rect.left : width;
        int outerHeight = mode == SystemWindowMode::Windowed ? rect.bottom - rect.top : height;
        int x = monitor.rcMonitor.left, y = monitor.rcMonitor.top;
        if (mode == SystemWindowMode::Windowed) {
            x = monitor.rcWork.left + (std::max)(0L, (monitor.rcWork.right - monitor.rcWork.left - outerWidth) / 2);
            y = monitor.rcWork.top + (std::max)(0L, (monitor.rcWork.bottom - monitor.rcWork.top - outerHeight) / 2);
        }
        bool success = SetStyle(state.hwnd, GWL_STYLE, style | (oldStyle & WS_VISIBLE))
            && SetStyle(state.hwnd, GWL_EXSTYLE, exStyle)
            && SetWindowPos(state.hwnd, mode == SystemWindowMode::Windowed ? HWND_NOTOPMOST : HWND_TOP,
                x, y, outerWidth, outerHeight, SWP_FRAMECHANGED | SWP_NOACTIVATE);
        if (!success) {
            auto failure = GetLastError();
            state.RestoreDisplay(true);
            state.desktopMode = oldDesktop;
            state.fullscreenMode = oldFullscreen;
            state.displayName = std::move(oldDisplay);
            state.mode = oldMode;
            if (oldMode == SystemWindowMode::Fullscreen) {
                Impl::fullscreenOwner = &state;
                if (wasDisplayChanged) state.ApplyDisplay(state.fullscreenMode);
            }
            SetStyle(state.hwnd, GWL_STYLE, oldStyle);
            SetStyle(state.hwnd, GWL_EXSTYLE, oldExStyle);
            SetWindowPos(state.hwnd, nullptr, oldRect.left, oldRect.top, oldRect.right - oldRect.left,
                oldRect.bottom - oldRect.top, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
            state.error = failure ? failure : ERROR_INVALID_FUNCTION;
        }
        state.changing = false;
        if (state.hwnd) state.Resize(IsIconic(state.hwnd) != FALSE, true);
        state.RethrowException();
        return success;
    }

    SystemWindowMode SystemWindow::Mode() const noexcept { return impl->mode; }
    SystemWindowSize SystemWindow::PrimaryMonitorSize() noexcept {
        auto info = PrimaryMonitor();
        return {static_cast<int>(info.rcMonitor.right - info.rcMonitor.left),
            static_cast<int>(info.rcMonitor.bottom - info.rcMonitor.top)};
    }
    unsigned long SystemWindow::LastError() const noexcept { return impl->error; }
    double PlatformTime() {
        auto origin = TimeOrigin().load(std::memory_order_relaxed);
        return NowSteadyEpochSeconds() - origin;
    }
    void ResetPlatformTime() { TimeOrigin().store(NowSteadyEpochSeconds(), std::memory_order_relaxed); }
    void DisablePlatformIME() noexcept { ImmDisableIME(0); }

    int WinMainUtf8(int (*fn_)(int, char**)) {
        int argc{};
        auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::vector<std::string> args;
        if (argv) {
            args.reserve(argc);
            for (int i = 0; i < argc; ++i) {
                auto w = argv[i];
                auto len = wcslen(w);
                auto count = WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(len), nullptr, 0, nullptr, nullptr);
                std::string s(count, '\0');
                if (count) WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(len), s.data(), count, nullptr, nullptr);
                args.push_back(std::move(s));
            }
            LocalFree(argv);
        }
        std::vector<char*> ptrs;
        ptrs.reserve(args.size() + 1);
        for (auto& a : args) ptrs.push_back(a.data());
        ptrs.push_back(nullptr);
        return fn_(static_cast<int>(args.size()), ptrs.data());
    }
}
