"""Capture one visible Win32 client area in physical pixels, with geometry metadata."""

import argparse
import ctypes
from ctypes import wintypes
import json
from pathlib import Path
import time

from PIL import ImageGrab


def capture(pid, output, activate=True, position=None, client_size=None):
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    dwmapi = ctypes.WinDLL("dwmapi", use_last_error=True)
    user32.SetThreadDpiAwarenessContext.argtypes = [ctypes.c_void_p]
    user32.SetThreadDpiAwarenessContext.restype = ctypes.c_void_p
    previous = user32.SetThreadDpiAwarenessContext(ctypes.c_void_p(-4))
    if not previous:
        raise ctypes.WinError(ctypes.get_last_error())

    enum_proc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user32.EnumWindows.argtypes = [enum_proc, wintypes.LPARAM]
    user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user32.IsWindowVisible.argtypes = [wintypes.HWND]
    user32.GetClientRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
    user32.GetWindowRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
    user32.ClientToScreen.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.POINT)]
    user32.ShowWindow.argtypes = [wintypes.HWND, ctypes.c_int]
    user32.IsIconic.argtypes = [wintypes.HWND]
    user32.SetForegroundWindow.argtypes = [wintypes.HWND]
    user32.GetDpiForWindow.argtypes = [wintypes.HWND]
    user32.GetForegroundWindow.restype = wintypes.HWND
    windows = []

    @enum_proc
    def visit(hwnd, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd):
            rect = wintypes.RECT()
            if user32.GetClientRect(hwnd, ctypes.byref(rect)) and rect.right > 0 and rect.bottom > 0:
                windows.append((int(hwnd), rect.right * rect.bottom))
        return True

    try:
        if not user32.EnumWindows(visit, 0):
            raise ctypes.WinError(ctypes.get_last_error())
        if not windows:
            raise RuntimeError(f"No visible client window for PID {pid}")
        hwnd = max(windows, key=lambda item: item[1])[0]
        if position is not None or client_size is not None:
            user32.GetWindowLongW.argtypes = [wintypes.HWND, ctypes.c_int]
            user32.GetWindowLongW.restype = wintypes.LONG
            user32.AdjustWindowRectExForDpi.argtypes = [ctypes.POINTER(wintypes.RECT), wintypes.DWORD, wintypes.BOOL, wintypes.DWORD, wintypes.UINT]
            user32.SetWindowPos.argtypes = [wintypes.HWND, wintypes.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wintypes.UINT]
            flags = 0x0004 | 0x0010  # SWP_NOZORDER | SWP_NOACTIVATE
            x, y = position if position is not None else (0, 0)
            if position is None:
                flags |= 0x0002  # SWP_NOMOVE
            width = height = 0
            if client_size is None:
                flags |= 0x0001  # SWP_NOSIZE
            else:
                if min(client_size) <= 0:
                    raise ValueError("Client dimensions must be positive")
                adjusted = wintypes.RECT(0, 0, *client_size)
                style = user32.GetWindowLongW(hwnd, -16) & 0xFFFFFFFF
                ex_style = user32.GetWindowLongW(hwnd, -20) & 0xFFFFFFFF
                if not user32.AdjustWindowRectExForDpi(ctypes.byref(adjusted), style, False, ex_style, user32.GetDpiForWindow(hwnd)):
                    raise ctypes.WinError(ctypes.get_last_error())
                width = adjusted.right - adjusted.left
                height = adjusted.bottom - adjusted.top
            if not user32.SetWindowPos(hwnd, None, x, y, width, height, flags):
                raise ctypes.WinError(ctypes.get_last_error())
            time.sleep(0.3)
        if activate:
            if user32.IsIconic(hwnd):
                user32.ShowWindow(hwnd, 9)
            user32.SetForegroundWindow(hwnd)
            time.sleep(0.3)
        dwmapi.DwmFlush()
        foreground = user32.GetForegroundWindow()
        if activate and foreground != hwnd:
            raise RuntimeError(f"Target HWND {hwnd} is not foreground (current {foreground}); capture cancelled")
        client = wintypes.RECT()
        outer = wintypes.RECT()
        origin = wintypes.POINT(0, 0)
        for ok in (
            user32.GetClientRect(hwnd, ctypes.byref(client)),
            user32.GetWindowRect(hwnd, ctypes.byref(outer)),
            user32.ClientToScreen(hwnd, ctypes.byref(origin)),
        ):
            if not ok:
                raise ctypes.WinError(ctypes.get_last_error())
        width = client.right - client.left
        height = client.bottom - client.top
        bbox = (origin.x, origin.y, origin.x + width, origin.y + height)
        image = ImageGrab.grab(bbox=bbox, all_screens=True)
        if image.size != (width, height):
            raise RuntimeError(f"Capture size {image.size} != client size {(width, height)}")
        output = Path(output)
        output.parent.mkdir(parents=True, exist_ok=True)
        image.save(output)
        metadata = {
            "pid": pid,
            "hwnd": hwnd,
            "dpi": user32.GetDpiForWindow(hwnd),
            "client_size": [width, height],
            "client_screen_bbox": list(bbox),
            "window_screen_bbox": [outer.left, outer.top, outer.right, outer.bottom],
            "foreground_hwnd": foreground,
            "method": "DPI-aware GetClientRect + ClientToScreen + desktop capture",
            "note": "Visible desktop pixels; other windows can occlude this capture.",
            "image_extrema": image.getextrema(),
        }
        output.with_suffix(".json").write_text(json.dumps(metadata, indent=2), encoding="utf-8")
        print(json.dumps(metadata))
    finally:
        user32.SetThreadDpiAwarenessContext(previous)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pid", required=True, type=int)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--no-activate", action="store_true")
    parser.add_argument("--position", nargs=2, type=int, metavar=("X", "Y"))
    parser.add_argument("--client-size", nargs=2, type=int, metavar=("WIDTH", "HEIGHT"))
    args = parser.parse_args()
    capture(args.pid, args.output, not args.no_activate, args.position, args.client_size)
