"""Exercise real Alt+Enter input and check frame progress across window modes."""

import argparse
import ctypes
from ctypes import wintypes
import json
from pathlib import Path
import re
import subprocess
import sys
import time


def run(args):
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    enum_proc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user32.EnumWindows.argtypes = [enum_proc, wintypes.LPARAM]
    user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user32.IsWindowVisible.argtypes = [wintypes.HWND]
    user32.GetForegroundWindow.restype = wintypes.HWND
    user32.SetForegroundWindow.argtypes = [wintypes.HWND]
    user32.GetClientRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
    user32.GetWindowLongW.argtypes = [wintypes.HWND, ctypes.c_int]
    user32.GetWindowLongW.restype = wintypes.LONG
    user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
    user32.SendMessageTimeoutW.argtypes = [
        wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM,
        wintypes.UINT, wintypes.UINT, ctypes.POINTER(ctypes.c_size_t),
    ]
    user32.SendMessageTimeoutW.restype = wintypes.LPARAM
    user32.keybd_event.argtypes = [wintypes.BYTE, wintypes.BYTE, wintypes.DWORD, ctypes.c_size_t]
    user32.SetThreadDpiAwarenessContext.argtypes = [ctypes.c_void_p]
    user32.SetThreadDpiAwarenessContext.restype = ctypes.c_void_p
    dpi_context = user32.SetThreadDpiAwarenessContext(ctypes.c_void_p(-4))
    previous_foreground = user32.GetForegroundWindow()
    prefix = args.output.resolve()
    prefix.parent.mkdir(parents=True, exist_ok=True)
    stdout_path = prefix.with_suffix(".stdout.log")
    stderr_path = prefix.with_suffix(".stderr.log")
    error_path = args.exe.resolve().parent / "xx_error.log"
    error_offset = error_path.stat().st_size if error_path.exists() else 0
    result = {"exe": str(args.exe.resolve()), "mode": args.mode, "stages": [], "success": False}
    process = None
    hwnd = None

    def stats():
        text = stdout_path.read_text(encoding="utf-8", errors="replace")
        return [(float(t), int(fps)) for t, fps in re.findall(r"^t=([0-9.]+)s fps=(\d+)", text, re.MULTILINE)]

    def sample(stage, before):
        time.sleep(args.dwell)
        frames = stats()
        rect = wintypes.RECT()
        user32.GetClientRect(hwnd, ctypes.byref(rect))
        reply = ctypes.c_size_t()
        responsive = bool(user32.SendMessageTimeoutW(hwnd, 0, 0, 0, 2, 1000, ctypes.byref(reply)))
        style = user32.GetWindowLongW(hwnd, -16) & 0xFFFFFFFF
        entry = {
            "stage": stage, "client_size": [rect.right, rect.bottom],
            "borderless": not bool(style & 0x00C00000), "responsive": responsive,
            "exit_code": process.poll(), "new_stats": frames[before:],
        }
        result["stages"].append(entry)
        print(json.dumps(entry), flush=True)
        if entry["exit_code"] is not None or not responsive or len(frames) <= before:
            raise RuntimeError(f"{stage}: process stopped responding or rendering")
        if stage != "windowed-initial":
            expected_borderless = stage.startswith("fullscreen-")
            if entry["borderless"] != expected_borderless:
                raise RuntimeError(f"{stage}: window style did not switch")
        if args.capture:
            subprocess.run([
                sys.executable, "-I", str(Path(__file__).with_name("capture_client.py")),
                "--pid", str(process.pid), "--output", str(prefix.parent / f"{prefix.name}-{stage}.png"),
            ], check=True, timeout=15, stdout=subprocess.DEVNULL)

    def alt_enter():
        user32.SetForegroundWindow(hwnd)
        time.sleep(0.2)
        if user32.GetForegroundWindow() != hwnd:
            raise RuntimeError("Target window could not receive keyboard focus")
        try:
            user32.keybd_event(0x12, 0, 0, 0)
            user32.keybd_event(0x0D, 0, 0, 0)
            time.sleep(0.05)
        finally:
            user32.keybd_event(0x0D, 0, 2, 0)
            user32.keybd_event(0x12, 0, 2, 0)

    try:
        with stdout_path.open("wb") as out, stderr_path.open("wb") as err:
            command = [str(args.exe.resolve()), f"--{args.mode}", "--seconds", str(30 + 4 * args.cycles * args.dwell)]
            if args.vsync:
                command.append("--vsync")
            process = subprocess.Popen(command, cwd=args.cwd.resolve(), stdout=out, stderr=err)
            result["pid"] = process.pid
            deadline = time.monotonic() + 15
            while time.monotonic() < deadline:
                windows = []

                @enum_proc
                def visit(window, _):
                    owner = wintypes.DWORD()
                    user32.GetWindowThreadProcessId(window, ctypes.byref(owner))
                    if owner.value == process.pid and user32.IsWindowVisible(window):
                        windows.append(window)
                    return True

                user32.EnumWindows(visit, 0)
                if windows and stats():
                    hwnd = windows[0]
                    break
                if process.poll() is not None:
                    raise RuntimeError(f"Program exited during startup: {process.returncode}")
                time.sleep(0.2)
            if hwnd is None:
                raise RuntimeError("No initialized window within 15 seconds")
            result["hwnd"] = hwnd
            sample("windowed-initial", len(stats()))
            for cycle in range(1, args.cycles + 1):
                for mode in ("fullscreen", "windowed"):
                    before = len(stats())
                    alt_enter()
                    sample(f"{mode}-{cycle}", before)
            result["success"] = True
    except Exception as error:
        result["error"] = str(error)
    finally:
        if process is not None:
            if process.poll() is None:
                if hwnd is not None:
                    user32.PostMessageW(hwnd, 0x0010, 0, 0)
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    result["cleanup_terminated"] = True
                    process.terminate()
                    process.wait(timeout=5)
            result["final_exit_code"] = process.returncode
            if process.returncode != 0 or result.get("cleanup_terminated"):
                result["success"] = False
        if error_path.exists():
            with error_path.open("rb") as errors:
                errors.seek(error_offset)
                new_errors = errors.read().decode("utf-8", errors="replace")
            prefix.with_suffix(".errors.log").write_text(new_errors, encoding="utf-8")
            result["non_trace_errors"] = [line for line in new_errors.splitlines() if "ERROR" in line and "TRACE" not in line]
            if result["non_trace_errors"]:
                result["success"] = False
        prefix.with_suffix(".json").write_text(json.dumps(result, indent=2), encoding="utf-8")
        if previous_foreground:
            user32.SetForegroundWindow(previous_foreground)
        if dpi_context:
            user32.SetThreadDpiAwarenessContext(dpi_context)
    print(json.dumps(result), flush=True)
    return 0 if result["success"] else 1


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--cwd", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--mode", choices=("auto", "sdr", "hdr"), default="auto")
    parser.add_argument("--cycles", type=int, default=3)
    parser.add_argument("--dwell", type=float, default=3)
    parser.add_argument("--vsync", action="store_true")
    parser.add_argument("--capture", action="store_true")
    arguments = parser.parse_args()
    if arguments.cycles < 1 or arguments.dwell < 2:
        parser.error("cycles must be positive and dwell must be at least 2 seconds")
    sys.exit(run(arguments))
