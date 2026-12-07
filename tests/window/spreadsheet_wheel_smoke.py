"""Check native spreadsheet wheel input, including the first visible startup.

The first wheel event must run before any app activation or focus cycle: hiding
and showing the app would conceal a missing initial GameBase focus state.
Run on an unlocked Windows desktop; the test temporarily moves the mouse.
"""

import argparse
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import subprocess
import time


ROOT = Path(__file__).resolve().parents[2]


def run(args):
    u = c.WinDLL("user32", use_last_error=True)
    k = c.WinDLL("kernel32", use_last_error=True)
    enum_proc = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    u.EnumWindows.argtypes = [enum_proc, w.LPARAM]
    u.GetWindowThreadProcessId.argtypes = [w.HWND, c.POINTER(w.DWORD)]
    u.IsWindowVisible.argtypes = [w.HWND]
    u.GetForegroundWindow.restype = w.HWND
    u.SetForegroundWindow.argtypes = [w.HWND]
    u.ShowWindow.argtypes = [w.HWND, c.c_int]
    u.ClientToScreen.argtypes = [w.HWND, c.POINTER(w.POINT)]
    u.GetCursorPos.argtypes = [c.POINTER(w.POINT)]
    u.mouse_event.argtypes = [w.DWORD, w.DWORD, w.DWORD, w.DWORD, c.c_size_t]
    u.keybd_event.argtypes = [w.BYTE, w.BYTE, w.DWORD, c.c_size_t]
    u.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
    u.CreateWindowExW.argtypes = [
        w.DWORD, w.LPCWSTR, w.LPCWSTR, w.DWORD, c.c_int, c.c_int,
        c.c_int, c.c_int, w.HWND, w.HMENU, w.HINSTANCE, c.c_void_p,
    ]
    u.CreateWindowExW.restype = w.HWND
    u.DestroyWindow.argtypes = [w.HWND]
    u.OpenClipboard.argtypes = [w.HWND]
    u.GetClipboardData.argtypes = [w.UINT]
    u.GetClipboardData.restype = w.HANDLE
    u.SetClipboardData.argtypes = [w.UINT, w.HANDLE]
    u.SetClipboardData.restype = w.HANDLE
    k.GlobalLock.argtypes = [w.HANDLE]
    k.GlobalLock.restype = c.c_void_p
    k.GlobalUnlock.argtypes = [w.HANDLE]
    k.GlobalAlloc.argtypes = [w.UINT, c.c_size_t]
    k.GlobalAlloc.restype = w.HANDLE
    k.GlobalFree.argtypes = [w.HANDLE]
    u.SetThreadDpiAwarenessContext.argtypes = [c.c_void_p]
    u.SetThreadDpiAwarenessContext.restype = c.c_void_p

    def clipboard(text=None):
        deadline = time.monotonic() + 2
        while not u.OpenClipboard(None):
            if time.monotonic() >= deadline:
                raise RuntimeError("Clipboard is busy")
            time.sleep(0.02)
        try:
            if text is None:
                handle = u.GetClipboardData(13)  # CF_UNICODETEXT
                if not handle:
                    return ""
                pointer = k.GlobalLock(handle)
                if not pointer:
                    raise c.WinError(c.get_last_error())
                try:
                    return c.wstring_at(pointer)
                finally:
                    k.GlobalUnlock(handle)
            data = (text + "\0").encode("utf-16-le")
            handle = k.GlobalAlloc(0x42, len(data))
            pointer = k.GlobalLock(handle)
            if not pointer:
                if handle:
                    k.GlobalFree(handle)
                raise c.WinError(c.get_last_error())
            c.memmove(pointer, data, len(data))
            k.GlobalUnlock(handle)
            u.EmptyClipboard()
            if not u.SetClipboardData(13, handle):
                k.GlobalFree(handle)
                raise c.WinError(c.get_last_error())
        finally:
            u.CloseClipboard()

    dpi_context = u.SetThreadDpiAwarenessContext(c.c_void_p(-4))
    foreground = u.GetForegroundWindow()
    cursor = w.POINT()
    u.GetCursorPos(c.byref(cursor))
    previous_text = clipboard()
    process = None
    hwnd = None
    launcher = None
    args.artifacts.mkdir(parents=True, exist_ok=True)
    stdout_path = args.artifacts / "spreadsheet-wheel.stdout.log"
    stderr_path = args.artifacts / "spreadsheet-wheel.stderr.log"

    def require_foreground(window):
        if u.GetForegroundWindow() != window:
            raise RuntimeError("Test window lost foreground focus; use an unlocked, idle desktop")

    def move(x, y):
        point = w.POINT(x, y)
        if not u.ClientToScreen(hwnd, c.byref(point)):
            raise c.WinError(c.get_last_error())
        u.SetCursorPos(point.x, point.y)
        time.sleep(0.04)

    def click(x, y):
        require_foreground(hwnd)
        move(x, y)
        u.mouse_event(0x0002, 0, 0, 0, 0)
        time.sleep(0.02)
        u.mouse_event(0x0004, 0, 0, 0, 0)
        time.sleep(0.06)

    def wheel(delta, horizontal=False, count=1):
        move(400, 300)
        for _ in range(count):
            u.mouse_event(0x1000 if horizontal else 0x0800, 0, 0, delta & 0xffffffff, 0)
        time.sleep(0.08)

    def top_left(expected):
        click(100, 165)
        click(185, 60)  # Copy the selected cell using the app's toolbar.
        actual = clipboard()
        if actual != expected:
            raise AssertionError(f"Top-left cell: expected {expected!r}, got {actual!r}")

    def reset():
        click(310, 60)

    try:
        # Give the launcher foreground permission before creating the app. Never
        # activate or re-show the app before testing its initial focus state.
        launcher = u.CreateWindowExW(
            0, "STATIC", "Spreadsheet input test", 0x10CF0000,
            20, 20, 240, 100, None, None, None, None,
        )
        if not launcher:
            raise c.WinError(c.get_last_error())
        u.SetForegroundWindow(launcher)
        require_foreground(launcher)
        with stdout_path.open("wb") as out, stderr_path.open("wb") as err:
            process = subprocess.Popen(
                [str(args.exe.resolve()), "--spreadsheet", "--sdr", "--vsync", "--seconds", "45"],
                cwd=ROOT / "examples/window", stdout=out, stderr=err,
                creationflags=subprocess.CREATE_NO_WINDOW,
            )
            deadline = time.monotonic() + 15
            while time.monotonic() < deadline:
                windows = []

                @enum_proc
                def visit(window, _):
                    owner = w.DWORD()
                    u.GetWindowThreadProcessId(window, c.byref(owner))
                    if owner.value == process.pid and u.IsWindowVisible(window):
                        windows.append(window)
                    return True

                u.EnumWindows(visit, 0)
                if windows and "fps=" in stdout_path.read_text(encoding="utf-8", errors="replace"):
                    hwnd = windows[0]
                    break
                if process.poll() is not None:
                    raise RuntimeError(f"Application exited during startup: {process.returncode}")
                time.sleep(0.05)
            if not hwnd:
                raise RuntimeError("No initialized application window within 15 seconds")
            require_foreground(hwnd)
            wheel(-120)
            top_left("SO-00003")
            print("PASS: first visible startup scrolls three rows without a focus cycle", flush=True)

            reset()
            wheel(-120, count=12)
            top_left("SO-00036")
            print("PASS: fast wheel burst preserves twelve notches", flush=True)
            reset()
            wheel(-30)
            top_left("SO-00001")
            reset()
            wheel(-30, count=4)
            top_left("SO-00003")
            print("PASS: fractional wheel events preserve and accumulate distance", flush=True)

            reset()
            wheel(120, horizontal=True)
            top_left("Product")
            wheel(-120, horizontal=True)
            top_left("Order ID")
            reset()
            try:
                u.keybd_event(0xA0, 0x2A, 0, 0)
                time.sleep(0.06)
                wheel(-120)
            finally:
                u.keybd_event(0xA0, 0x2A, 2, 0)
            top_left("Owner")
            print("PASS: horizontal wheel and Shift+wheel", flush=True)

            reset()
            move(400, 300)
            u.ShowWindow(hwnd, 6)  # SW_MINIMIZE causes a real focus loss.
            time.sleep(0.08)
            if u.GetForegroundWindow() == hwnd:
                raise RuntimeError("Minimized application retained foreground focus")
            # A minimized window cannot receive physical pointer input. Deliver
            # a queued wheel event to check that its inactive guard rejects it.
            u.PostMessageW(hwnd, 0x020A, (-120 & 0xffff) << 16, 0)
            time.sleep(0.08)
            u.ShowWindow(hwnd, 9)  # SW_RESTORE restores and activates the app.
            time.sleep(0.08)
            require_foreground(hwnd)
            top_left("Order ID")
            wheel(-120)
            top_left("SO-00003")
            print("PASS: inactive input is ignored and wheel resumes after focus returns", flush=True)
            u.PostMessageW(hwnd, 0x0010, 0, 0)
            if process.wait(timeout=5) != 0:
                raise RuntimeError(f"Application exit code: {process.returncode}")
            print("PASS: clean exit", flush=True)
    finally:
        if process is not None and process.poll() is None:
            if hwnd:
                u.PostMessageW(hwnd, 0x0010, 0, 0)
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.terminate()
                process.wait(timeout=5)
        if launcher:
            u.DestroyWindow(launcher)
        clipboard(previous_text)
        u.SetCursorPos(cursor.x, cursor.y)
        if foreground:
            u.SetForegroundWindow(foreground)
        if dpi_context:
            u.SetThreadDpiAwarenessContext(dpi_context)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "examples/window/cmake-build-debug/examples_window.exe")
    parser.add_argument("--artifacts", type=Path, default=ROOT / ".codex-build-window/spreadsheet-wheel-smoke")
    run(parser.parse_args())
