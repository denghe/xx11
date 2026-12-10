"""Check saved default coordinates and hiding/restoring an empty keymap callout.

Uses only messages directed to the launched application's HWND. The editable
fixture and screenshots stay under --artifacts; the user's layout is read only.
Run on an unlocked Windows desktop after building examples_joypad.
"""

import argparse
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import subprocess
import time

from PIL import Image

from keymap_editor_smoke import ROOT, NativeWindow, capture, read_layout, wait_until


PANEL = (25, 39, 53)
TEXT_BUTTON = (-400, 374)
DRAG_BUTTON = (-550, 374)
Y_INPUT = (425, -260)
PARK = (-610, -390)


class Window(NativeWindow):
    def __init__(self, pid):
        super().__init__(pid)
        self.u.SendMessageTimeoutW.argtypes = [
            w.HWND, w.UINT, w.WPARAM, w.LPARAM, w.UINT, w.UINT,
            c.POINTER(c.c_size_t),
        ]
        self.u.SendMessageTimeoutW.restype = c.c_size_t

    def post(self, message, wp=0, lp=0):
        # Process each directed message before the next step. This also avoids
        # relying on the application's message queue draining within a sleep.
        result = c.c_size_t()
        if not self.u.SendMessageTimeoutW(
                self.hwnd, message, wp, lp, 0x0002, 2000, c.byref(result)):
            raise c.WinError(c.get_last_error())


def same_geometry(actual, expected):
    assert actual.keys() == expected.keys(), "Layout entries changed"
    for key, entry in expected.items():
        saved = actual[key]
        assert saved["text"] == entry["text"], f"Text changed for {key}"
        assert saved["has_line"] == entry["has_line"], f"Connector lost for {key}"
        for field in ("position", "anchor", "points"):
            left = saved[field]
            right = entry[field]
            if field == "points":
                left = [value for point in left for value in point]
                right = [value for point in right for value in point]
            assert all(abs(a - b) < 0.001 for a, b in zip(left, right)), (
                f"{key}.{field}: {left} != {right}")
        assert saved["font_size"] == entry["font_size"]


def run(args):
    args.artifacts.mkdir(parents=True, exist_ok=True)
    source_path = ROOT / "examples/joypad/keymap_layout.txt"
    source_bytes = source_path.read_bytes()
    expected = read_layout(source_path)
    u = c.WinDLL("user32", use_last_error=True)
    u.SetThreadDpiAwarenessContext.argtypes = [c.c_void_p]
    u.SetThreadDpiAwarenessContext.restype = c.c_void_p
    u.GetForegroundWindow.restype = w.HWND
    u.SetForegroundWindow.argtypes = [w.HWND]
    previous_dpi = u.SetThreadDpiAwarenessContext(c.c_void_p(-4))
    previous_foreground = u.GetForegroundWindow()
    sessions = []

    def launch(scene, path, name):
        out_path = args.artifacts / f"{name}.stdout.log"
        out = out_path.open("wb")
        err = (args.artifacts / f"{name}.stderr.log").open("wb")
        process = subprocess.Popen(
            [str(args.exe.resolve()), "--sdr", "--vsync", "--seconds", "60",
             "--scene", scene, "--keymap-layout", str(path.resolve())],
            cwd=ROOT / "examples/joypad", stdout=out, stderr=err,
            creationflags=subprocess.CREATE_NO_WINDOW,
        )
        sessions.append((process, out, err, None))
        window = Window(process.pid)
        sessions[-1] = (process, out, err, window)

        def initialized():
            assert process.poll() is None, "Application exited during startup"
            return "fps=" in out_path.read_text(encoding="utf-8", errors="replace")

        wait_until(initialized, "first rendered frame", 20)
        window.resize(1280, 800)
        window.activate()
        return process, window

    def close(process, window):
        window.close()
        assert process.wait(timeout=5) == 0

    def screenshot(process, window, name):
        window.move(PARK)
        path = args.artifacts / f"{name}.png"
        capture(process.pid, path)
        return Image.open(path).convert("RGB")

    def callout_pixels(image, window):
        # The fixture's whole connector, control points and label occupy an
        # otherwise empty region below the controller's right side.
        x0, y0 = window.client((240, -240))
        x1, y1 = window.client((490, -280))
        return image.crop((x0, y0, x1, y1)).tobytes()

    def assert_line(image, window, visible):
        x0, y0 = window.client((275, -256))
        x1, y1 = window.client((335, -264))
        pixels = image.crop((x0, y0, x1, y1)).tobytes()
        changed = sum(pixels[index:index + 3] != bytes(PANEL)
                      for index in range(0, len(pixels), 3))
        assert (changed > 10) if visible else (changed == 0), (
            f"Expected connector {'visible' if visible else 'hidden'}, changed pixels={changed}")

    try:
        default_path = args.artifacts / "default-layout.txt"
        default_path.unlink(missing_ok=True)
        process, window = launch("keymap_editor", default_path, "default")
        window.click((365, 374))  # Save the defaults without loading a layout.
        wait_until(default_path.is_file, "saved default layout")
        same_geometry(read_layout(default_path), expected)
        close(process, window)
        print("PASS: compiled default coordinates match keymap_layout.txt", flush=True)

        fixture_path = args.artifacts / "visibility-layout.txt"
        rows = source_bytes.decode("utf-8").splitlines()
        for index, row in enumerate(rows):
            fields = row.split("\t")
            if fields[0] == "y":
                fields[1:13] = map(str, [480, -260, 1, .5, 22, 1,
                                        250, -260, 360, -260, 460, -260])
                fields[13] = "Y"
                rows[index] = "\t".join(fields)
        fixture_path.write_text("\n".join(rows) + "\n", encoding="utf-8")
        fixture = read_layout(fixture_path)
        process, window = launch("keymap_editor", fixture_path, "editor")
        assert_line(screenshot(process, window, "visible"), window, True)
        window.click(TEXT_BUTTON)
        window.click(Y_INPUT)
        window.replace_text("Y", "")
        wait_until(lambda: read_layout(fixture_path)["y"]["text"] == "", "empty text save")
        assert_line(screenshot(process, window, "empty-input"), window, False)

        window.click(Y_INPUT)
        window.replace_text("", "Y")
        wait_until(lambda: read_layout(fixture_path)["y"]["text"] == "Y", "restored text save")
        assert_line(screenshot(process, window, "restored-input"), window, True)
        same_geometry(read_layout(fixture_path), fixture)

        window.click(Y_INPUT)
        window.replace_text("Y", "   ")
        wait_until(lambda: read_layout(fixture_path)["y"]["text"] == "   ", "blank text save")
        assert_line(screenshot(process, window, "blank-input"), window, False)
        window.click(Y_INPUT)
        window.replace_text("   ", "")
        wait_until(lambda: read_layout(fixture_path)["y"]["text"] == "", "empty text resave")
        window.click(DRAG_BUTTON)
        hidden = screenshot(process, window, "hidden-controls")
        pixels = callout_pixels(hidden, window)
        assert pixels == bytes(PANEL) * (len(pixels) // 3), (
            "Empty callout left a line, label or control point visible")
        saved = fixture_path.read_bytes()
        for point in ((250, -260), (360, -260), (475, -260)):
            window.drag(point, (9, 9))
        time.sleep(.6)
        assert fixture_path.read_bytes() == saved, "Hidden callout remained draggable"
        close(process, window)
        print("PASS: empty/blank text hides the connector and controls; refill restores its geometry", flush=True)

        process, window = launch("keymap", fixture_path, "reload")
        hidden = screenshot(process, window, "hidden-reloaded")
        pixels = callout_pixels(hidden, window)
        assert pixels == bytes(PANEL) * (len(pixels) // 3), (
            "Empty callout became visible after restart")
        window.click((500, 374))  # Edit layout.
        window.click(TEXT_BUTTON)
        window.click(Y_INPUT)
        window.replace_text("", "Y")
        wait_until(lambda: read_layout(fixture_path)["y"]["text"] == "Y", "refill after restart")
        window.click(DRAG_BUTTON)
        assert_line(screenshot(process, window, "restored-after-restart"), window, True)
        same_geometry(read_layout(fixture_path), fixture)
        close(process, window)
        print("PASS: hidden state survives restart and the empty input remains editable", flush=True)
    finally:
        for process, out, err, window in sessions:
            if process.poll() is None:
                if window:
                    window.close()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.terminate()
                    process.wait(timeout=5)
            out.close()
            err.close()
        if previous_foreground:
            u.SetForegroundWindow(previous_foreground)
        if previous_dpi:
            u.SetThreadDpiAwarenessContext(previous_dpi)
        assert source_path.read_bytes() == source_bytes, "The user's layout was modified"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path,
                        default=ROOT / "cmake-build-debug/examples/joypad/examples_joypad.exe")
    parser.add_argument("--artifacts", type=Path,
                        default=ROOT / "cmake-build-debug/keymap-visibility-smoke")
    run(parser.parse_args())
