"""Exercise the native keymap editor and capture its saved result on Windows.

All input messages target the application window belonging to the launched PID.
No global mouse/keyboard events or clipboard changes are used. Screenshots need
an unlocked desktop; the application's own window is activated for each capture.
"""

import argparse
import ctypes as c
from ctypes import wintypes as w
import importlib.util
import json
from pathlib import Path
import subprocess
import time

from PIL import Image, ImageChops


ROOT = Path(__file__).resolve().parents[2]


def wait_until(predicate, description, timeout=10):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(0.05)
    raise AssertionError(f"Timed out waiting for {description}")


class NativeWindow:
    def __init__(self, pid):
        self.u = c.WinDLL("user32", use_last_error=True)
        self.u.EnumWindows.argtypes = [
            c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM), w.LPARAM,
        ]
        self.u.GetWindowThreadProcessId.argtypes = [w.HWND, c.POINTER(w.DWORD)]
        self.u.IsWindowVisible.argtypes = [w.HWND]
        self.u.GetClientRect.argtypes = [w.HWND, c.POINTER(w.RECT)]
        self.u.GetWindowLongW.argtypes = [w.HWND, c.c_int]
        self.u.GetWindowLongW.restype = w.LONG
        self.u.GetDpiForWindow.argtypes = [w.HWND]
        self.u.AdjustWindowRectExForDpi.argtypes = [
            c.POINTER(w.RECT), w.DWORD, w.BOOL, w.DWORD, w.UINT,
        ]
        self.u.SetWindowPos.argtypes = [
            w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT,
        ]
        self.u.SetForegroundWindow.argtypes = [w.HWND]
        self.u.ShowWindow.argtypes = [w.HWND, c.c_int]
        self.u.GetForegroundWindow.restype = w.HWND
        self.u.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
        self.u.MapVirtualKeyW.argtypes = [w.UINT, w.UINT]

        def discover():
            matches = []

            @self.u.EnumWindows.argtypes[0]
            def visit(hwnd, _):
                owner = w.DWORD()
                self.u.GetWindowThreadProcessId(hwnd, c.byref(owner))
                rect = w.RECT()
                if (owner.value == pid and self.u.IsWindowVisible(hwnd)
                        and self.u.GetClientRect(hwnd, c.byref(rect))
                        and rect.right > 0 and rect.bottom > 0):
                    matches.append((int(hwnd), rect.right * rect.bottom))
                return True

            self.u.EnumWindows(visit, 0)
            return max(matches, key=lambda item: item[1])[0] if matches else None

        self.hwnd = wait_until(discover, f"visible window for PID {pid}", 20)

    @property
    def size(self):
        rect = w.RECT()
        if not self.u.GetClientRect(self.hwnd, c.byref(rect)):
            raise c.WinError(c.get_last_error())
        return rect.right, rect.bottom

    def resize(self, width, height):
        rect = w.RECT(0, 0, width, height)
        style = self.u.GetWindowLongW(self.hwnd, -16) & 0xffffffff
        extended = self.u.GetWindowLongW(self.hwnd, -20) & 0xffffffff
        if not self.u.AdjustWindowRectExForDpi(
                c.byref(rect), style, False, extended,
                self.u.GetDpiForWindow(self.hwnd)):
            raise c.WinError(c.get_last_error())
        if not self.u.SetWindowPos(
                self.hwnd, None, 120, 25, rect.right - rect.left,
                rect.bottom - rect.top, 0x0004 | 0x0010):
            raise c.WinError(c.get_last_error())
        wait_until(lambda: self.size == (width, height), "client resize")
        time.sleep(0.35)

    def post(self, message, wp=0, lp=0):
        if not self.u.PostMessageW(self.hwnd, message, wp, lp):
            raise c.WinError(c.get_last_error())

    def activate(self):
        self.u.SetForegroundWindow(self.hwnd)
        if self.u.GetForegroundWindow() != self.hwnd:
            # Restore only our launched test window; this does not deliver
            # input to the application that currently owns foreground focus.
            self.u.ShowWindow(self.hwnd, 6)
            time.sleep(.08)
            self.u.ShowWindow(self.hwnd, 9)
            self.u.SetForegroundWindow(self.hwnd)
        wait_until(lambda: self.u.GetForegroundWindow() == self.hwnd, "test window activation", 2)

    def client(self, logical):
        width, height = self.size
        scale = min(width / 1280, height / 800)
        return round(width / 2 + logical[0] * scale), round(height / 2 - logical[1] * scale)

    def move(self, logical, down=False):
        x, y = self.client(logical)
        self.post(0x0200, 1 if down else 0, (x & 0xffff) | ((y & 0xffff) << 16))
        time.sleep(0.06)

    def click(self, logical):
        self.move(logical)
        x, y = self.client(logical)
        lp = (x & 0xffff) | ((y & 0xffff) << 16)
        self.post(0x0201, 1, lp)
        time.sleep(0.07)
        self.post(0x0202, 0, lp)
        time.sleep(0.12)

    def drag(self, start, delta):
        self.move(start)
        x, y = self.client(start)
        self.post(0x0201, 1, (x & 0xffff) | ((y & 0xffff) << 16))
        time.sleep(0.08)
        for step in range(1, 9):
            self.move((start[0] + delta[0] * step / 8,
                       start[1] + delta[1] * step / 8), down=True)
        end = (start[0] + delta[0], start[1] + delta[1])
        x, y = self.client(end)
        self.post(0x0202, 0, (x & 0xffff) | ((y & 0xffff) << 16))
        time.sleep(0.2)

    def key(self, vk):
        scan = self.u.MapVirtualKeyW(vk, 0)
        lp = 1 | ((scan & 0xff) << 16)
        if vk in (0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x2e):
            lp |= 0x01000000
        self.post(0x0100, vk, lp)
        time.sleep(0.025)
        self.post(0x0101, vk, lp | 0xc0000000)
        time.sleep(0.025)

    def hold_key(self, vk, seconds):
        scan = self.u.MapVirtualKeyW(vk, 0)
        lp = 1 | ((scan & 0xff) << 16)
        self.post(0x0100, vk, lp)
        time.sleep(seconds)
        self.post(0x0101, vk, lp | 0xc0000000)
        time.sleep(0.1)

    def replace_text(self, old_text, new_text):
        self.key(0x24)  # Home, then Delete, avoids global Ctrl+A state.
        for _ in old_text:
            self.key(0x2e)
        for char in new_text:
            self.post(0x0109, ord(char), 1)  # WM_UNICHAR exercises Unicode input.
            time.sleep(0.025)
        self.key(0x0d)
        time.sleep(0.25)

    def close(self):
        self.post(0x0010)


def capture(pid, output):
    spec = importlib.util.spec_from_file_location(
        "capture_client", ROOT / "tests/window/capture_client.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    module.capture(pid, output, activate=True)


def near(actual, expected, label):
    if any(abs(a - e) > 1.1 for a, e in zip(actual, expected)):
        raise AssertionError(f"{label}: expected {expected}, got {actual}")


def read_layout(path):
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except FileNotFoundError:
        return None
    if not lines or lines[0] not in ("KEYMAP_LAYOUT_V3", "KEYMAP_LAYOUT_V4"):
        raise AssertionError("Expected a version 3 or 4 keymap layout")
    result = {}
    for line in lines[1:]:
        if not line:
            continue
        fields = line.split("\t")
        if lines[0] == "KEYMAP_LAYOUT_V4" and fields[0] == "STYLE":
            continue
        if len(fields) != 14:
            raise AssertionError(f"Invalid saved entry: {line!r}")
        numbers = [float(value) for value in fields[1:13]]
        escaped = fields[13]
        text = ""
        i = 0
        while i < len(escaped):
            ch = escaped[i]
            i += 1
            if ch == "\\" and i < len(escaped):
                ch = {"n": "\n", "r": "\r", "t": "\t", "\\": "\\"}.get(
                    escaped[i], escaped[i])
                i += 1
            text += ch
        result[fields[0]] = {
            "position": numbers[:2], "anchor": numbers[2:4],
            "font_size": numbers[4], "has_line": bool(numbers[5]),
            "points": [numbers[index:index + 2] for index in (6, 8, 10)],
            "text": text,
        }
    return result


def read_style(path):
    lines = path.read_text(encoding="utf-8").splitlines()
    if lines[0] == "KEYMAP_LAYOUT_V3":
        return {"width": 5.0, "color": [113, 222, 196, 255]}
    if lines[0] != "KEYMAP_LAYOUT_V4":
        raise AssertionError("Expected a version 4 keymap layout")
    styles = [line.split("\t") for line in lines[1:] if line.startswith("STYLE\t")]
    if len(styles) != 1 or len(styles[0]) != 6:
        raise AssertionError(f"Expected one complete line style, got {styles!r}")
    fields = styles[0]
    width = float(fields[1])
    color = [int(value) for value in fields[2:]]
    assert 1 <= width <= 12, f"Invalid saved line width: {width}"
    assert all(0 <= value <= 255 for value in color), f"Invalid saved color: {color}"
    return {"width": width, "color": color}


def run(args):
    args.artifacts.mkdir(parents=True, exist_ok=True)
    exe = args.exe.resolve()
    u = c.WinDLL("user32", use_last_error=True)
    u.SetThreadDpiAwarenessContext.argtypes = [c.c_void_p]
    u.SetThreadDpiAwarenessContext.restype = c.c_void_p
    u.GetForegroundWindow.restype = w.HWND
    u.SetForegroundWindow.argtypes = [w.HWND]
    dpi = u.SetThreadDpiAwarenessContext(c.c_void_p(-4))
    previous_foreground = u.GetForegroundWindow()
    sessions = []

    def launch(scene, layout, name):
        out_path = args.artifacts / f"{name}.stdout.log"
        out = out_path.open("wb")
        err = (args.artifacts / f"{name}.stderr.log").open("wb")
        process = subprocess.Popen(
            [str(exe), "--sdr", "--vsync", "--seconds", "60", "--scene", scene,
             "--keymap-layout", str(layout.resolve())],
            cwd=ROOT / "examples/joypad", stdout=out, stderr=err,
            creationflags=subprocess.CREATE_NO_WINDOW,
        )
        sessions.append((process, out, err, None))
        window = NativeWindow(process.pid)
        sessions[-1] = (process, out, err, window)

        def initialized():
            if process.poll() is not None:
                raise RuntimeError(f"Application exited during startup: {process.returncode}")
            return "fps=" in out_path.read_text(encoding="utf-8", errors="replace")

        wait_until(initialized, "first rendered frame", 20)
        window.resize(1280, 800)
        window.activate()
        time.sleep(0.15)
        return process, window

    def close(process, window):
        window.close()
        if process.wait(timeout=5) != 0:
            raise AssertionError(f"Application exit code: {process.returncode}")

    try:
        default_layout = args.artifacts / "default-layout.txt"
        default_layout.unlink(missing_ok=True)
        process, window = launch("keymap", default_layout, "default")
        window.move((-610, -390))
        capture(process.pid, args.artifacts / "keymap-default-1280.png")
        assert Image.open(args.artifacts / "keymap-default-1280.png").size == (1280, 800)
        if args.minimum:
            window.resize(*args.minimum)
            capture(process.pid, args.artifacts / "keymap-minimum.png")
            assert Image.open(args.artifacts / "keymap-minimum.png").size == tuple(args.minimum)
            window.resize(1280, 800)
        window.click(args.preview_button)  # Normal scene's "编辑布局".
        window.move((-610, -390))
        capture(process.pid, args.artifacts / "keymap-editor-from-display.png")
        window.hold_key(0x1b, .2)  # Return must not turn a held Escape into quit.
        if process.poll() is not None:
            raise AssertionError("Returning from editor with Escape exited the app")
        window.move((-610, -390))
        capture(process.pid, args.artifacts / "keymap-after-editor-escape.png")
        close(process, window)
        print("PASS: default/minimum rendering and display-to-editor scene switch", flush=True)

        # Loading a partial file retains all unspecified defaults. The LT callout is
        # a deterministic starting point for the first drag/autosave operation.
        layout_path = args.artifacts / "edited-layout.txt"
        fixture = ["lt", "-565", "308", "0", "0.5", "32", "1"]
        fixture += ["0"] * 6 + ["设置"]
        layout_path.write_text("KEYMAP_LAYOUT_V3\n" + "\t".join(fixture) + "\n", encoding="utf-8")
        process, window = launch("keymap_editor", layout_path, "editor")
        window.move((-610, -390))
        capture(process.pid, args.artifacts / "keymap-editor-initial.png")
        window.move((-535, 308))
        capture(process.pid, args.artifacts / "keymap-editor-hover-hand.png")
        window.drag((-535, 308), (25, -10))
        saved = wait_until(
            lambda: (state if (state := read_layout(layout_path))
                     and len(state) > 1 else None), "first autosaved drag")
        near(saved["lt"]["position"], (-540, 298), "LT callout drag")
        assert all(entry["font_size"] >= 22 for entry in saved.values())
        assert all(len(entry["points"]) == 3 for entry in saved.values())
        assert read_style(layout_path) == {"width": 5.0, "color": [113, 222, 196, 255]}
        print("PASS: LT callout drag autosaves all nodes and minimum font sizes", flush=True)

        # A face-button callout has a distinct controller attachment point.
        entry = saved["y"]
        old_position = entry["position"][:]
        old_endpoint = entry["points"][2][:]
        text_delta = (-12, 12)
        inside = (old_position[0] + (5 if entry["anchor"][0] < 0.5 else -5),
                  old_position[1])
        window.drag(inside, text_delta)
        saved = read_layout(layout_path)
        near(saved["y"]["position"], [a + b for a, b in zip(old_position, text_delta)],
             "callout text drag")
        endpoint = saved["y"]["points"][2]
        near((endpoint[0],), (old_endpoint[0] + text_delta[0],), "endpoint follows text edge")
        assert abs(endpoint[1] - saved["y"]["position"][1]) < 25, "Endpoint must meet the text row"
        print("PASS: text drag keeps the connector attached", flush=True)

        for index in range(3):
            before = read_layout(layout_path)
            point = before["y"]["points"][index][:]
            delta = (9, -9)
            window.drag(point, delta)
            after = read_layout(layout_path)
            if index < 2:
                near(after["y"]["points"][index], [a + b for a, b in zip(point, delta)],
                     f"connector control {index}")
                near(after["y"]["position"], before["y"]["position"], "control keeps text fixed")
            else:
                near(after["y"]["position"], [a + b for a, b in zip(before["y"]["position"], delta)],
                     "endpoint control moves attached text")
                assert abs(after["y"]["points"][2][1] - after["y"]["position"][1]) < 25
        print("PASS: all three connector controls drag, including the start and endpoint", flush=True)

        # Line width applies to every connector and survives the V3 -> V4 save.
        window.click((-228, 374))
        wait_until(lambda: abs(read_style(layout_path)["width"] - 1) < .1,
                   "minimum line width autosave")
        window.click((-58, 374))
        wait_until(lambda: abs(read_style(layout_path)["width"] - 12) < .1,
                   "maximum line width autosave")
        window.click((-92, 374))
        wait_until(lambda: abs(read_style(layout_path)["width"] - 9.8) < .15,
                   "custom line width autosave")
        window.move((-610, -390))
        capture(process.pid, args.artifacts / "keymap-editor-line-width.png")
        style_before = read_style(layout_path)
        entries_before = read_layout(layout_path)
        saved_before = layout_path.read_bytes()

        window.click((90, 374))
        window.move((-610, -390))
        capture(process.pid, args.artifacts / "keymap-editor-color-popup.png")
        popup_initial = Image.open(args.artifacts / "keymap-editor-color-popup.png").convert("RGB")
        # The marker is a hollow outline. Its central 3x3 pixels show the
        # selected SV color and must match the preview at either end of X.
        for name, point in (("low", (-216, 85)), ("middle", (-46, 85)),
                            ("high", (124, 85))):
            window.click(point)
            window.move((-610, -390))
            screenshot = args.artifacts / f"keymap-color-saturation-{name}.png"
            capture(process.pid, screenshot)
            picked = Image.open(screenshot).convert("RGB")

            def sample(logical):
                x, y = window.client(logical)
                pixels = [picked.getpixel((x + dx, y + dy))
                          for dx in (-1, 0, 1) for dy in (-1, 0, 1)]
                return tuple(sorted(pixel[channel] for pixel in pixels)[4]
                             for channel in range(3))

            actual, preview_color = sample(point), sample((204, 40))
            assert max(abs(a - b) for a, b in zip(actual, preview_color)) <= 10, (
                f"SV color at {name} saturation {point} differs from preview: "
                f"{actual} versus {preview_color}")
        # Dragging a description behind the modal must leave its route and text
        # unchanged. Colors remain a draft until the confirmation button.
        window.drag((-515, 298), (15, -8))
        window.click((172, -87))  # Hue: magenta end of the full hue ramp.
        window.click((50, 110))   # Saturation/value square.
        window.move((-610, -390))
        capture(process.pid, args.artifacts / "keymap-editor-color-preview.png")
        popup_preview = Image.open(args.artifacts / "keymap-editor-color-preview.png").convert("RGB")
        line_area = (960, 170, 1240, 390)  # Connectors to the right of the modal.
        assert ImageChops.difference(popup_initial.crop(line_area),
                                    popup_preview.crop(line_area)).getbbox(), "Picker must preview line colors"
        time.sleep(.65)
        assert layout_path.read_bytes() == saved_before, "Draft colors and modal clicks must not autosave"
        window.click((120, -177))  # Cancel.
        time.sleep(.65)
        assert read_layout(layout_path) == entries_before, "Modal input moved a description"
        assert read_style(layout_path) == style_before, "Cancel changed the saved line style"
        assert layout_path.read_bytes() == saved_before, "Cancel must preserve the saved layout"
        window.move((-610, -390))
        capture(process.pid, args.artifacts / "keymap-editor-color-cancelled.png")
        before_dialog = Image.open(args.artifacts / "keymap-editor-line-width.png").convert("RGB")
        after_cancel = Image.open(args.artifacts / "keymap-editor-color-cancelled.png").convert("RGB")
        panel_area = (20, 60, 1260, 740)
        difference = ImageChops.difference(before_dialog.crop(panel_area), after_cancel.crop(panel_area))
        if difference.getbbox():
            difference.save(args.artifacts / "color-cancel-difference.png")
            raise AssertionError("Cancelled dialog left a draft color or picker label in the display")

        # Escape dismisses just the color dialog; another popup must still open
        # in the editor afterward. Holding Escape must not quit the application.
        window.click((90, 374))
        window.hold_key(0x1b, .2)
        assert process.poll() is None, "Escape from color picker exited the app"
        assert layout_path.read_bytes() == saved_before, "Escape saved a draft color"
        window.click((90, 374))
        if args.minimum:
            window.resize(*args.minimum)
            window.move((-610, -390))
            capture(process.pid, args.artifacts / "keymap-color-popup-minimum.png")
            assert Image.open(args.artifacts / "keymap-color-popup-minimum.png").size == tuple(args.minimum)
            window.resize(1280, 800)
        window.click((172, -87))
        window.click((50, 110))
        window.click((0, -113))  # Alpha ramp: a partially transparent line.
        window.click((220, -177))  # Confirm.
        wait_until(lambda: read_style(layout_path)["color"] != style_before["color"],
                   "confirmed line color autosave")
        saved_style = read_style(layout_path)
        near((saved_style["width"],), (style_before["width"],), "color keeps line width")
        assert saved_style["color"][0] > saved_style["color"][1], "Expected the picked magenta hue"
        assert 0 < saved_style["color"][3] < 255, "Picked line alpha was not saved"
        assert read_layout(layout_path) == entries_before, "Color editing changed a description"
        print("PASS: line width limits, color/alpha preview, modal input, Cancel cleanup, Escape and confirmed autosave", flush=True)

        window.click(args.edit_button)
        callout = read_layout(layout_path)["lt"]
        window.click((callout["position"][0] + 25, callout["position"][1]))
        window.replace_text(callout["text"], "键位编辑测试")
        wait_until(lambda: read_layout(layout_path)["lt"]["text"] == "键位编辑测试",
                   "Unicode text autosave")
        window.move((-610, -390))
        capture(process.pid, args.artifacts / "keymap-editor-text.png")
        window.click(args.drag_button)
        window.move((-610, -390))
        capture(process.pid, args.artifacts / "keymap-editor-edited.png")
        window.click(args.preview_button)
        window.move((-610, -390))
        capture(process.pid, args.artifacts / "keymap-preview.png")
        preview = Image.open(args.artifacts / "keymap-preview.png").convert("RGB")
        saved_bytes = layout_path.read_bytes()
        close(process, window)
        print("PASS: Unicode TextInput edit persists and preview opens", flush=True)

        process, window = launch("keymap", layout_path, "reload")
        window.move((-610, -390))
        capture(process.pid, args.artifacts / "keymap-reloaded.png")
        reloaded = Image.open(args.artifacts / "keymap-reloaded.png").convert("RGB")
        # Toolbar/status wording may differ between entry paths; the actual
        # shared keymap content occupies the panel between the toolbar bands.
        area = (20, 60, 1260, 740)
        difference = ImageChops.difference(preview.crop(area), reloaded.crop(area))
        if difference.getbbox():
            difference.save(args.artifacts / "reload-difference.png")
            raise AssertionError("Saved display differs after application restart")
        assert saved_bytes == layout_path.read_bytes(), "Display must not rewrite its layout"
        assert read_style(layout_path) == saved_style, "Line style changed after restart"
        close(process, window)
        print("PASS: restarted display exactly reproduces the saved preview", flush=True)
        (args.artifacts / "result.json").write_text(
            json.dumps({"passed": True, "entries": len(read_layout(layout_path)),
                        "minimum_size": args.minimum, "line_style": saved_style}, indent=2), encoding="utf-8")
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
        if dpi:
            u.SetThreadDpiAwarenessContext(dpi)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path,
                        default=ROOT / "cmake-build-debug/examples/joypad/examples_joypad.exe")
    parser.add_argument("--artifacts", type=Path,
                        default=ROOT / "cmake-build-debug/keymap-editor-smoke")
    parser.add_argument("--minimum", nargs=2, type=int, metavar=("WIDTH", "HEIGHT"))
    parser.add_argument("--drag-button", nargs=2, type=float, default=(-550, 374), metavar=("X", "Y"),
                        help="Button center in centered, Y-up design coordinates")
    parser.add_argument("--edit-button", nargs=2, type=float, default=(-400, 374), metavar=("X", "Y"))
    parser.add_argument("--preview-button", nargs=2, type=float, default=(500, 374), metavar=("X", "Y"))
    args = parser.parse_args()
    run(args)
