"""Capture the snake smoke test on a private desktop and export PNG previews."""

import argparse
import hashlib
import io
from pathlib import Path
import subprocess
import sys

from PIL import Image


ROOT = Path(__file__).resolve().parents[3]
BUILD = ROOT / "build/snake-joy-spine"
PANEL = (252, 164, 1028, 722)


def export_png(image, directory, name):
    buffer = io.BytesIO()
    image.save(buffer, format="PNG")
    data = buffer.getvalue()
    digest = hashlib.sha256(data).hexdigest()[:16]
    path = directory / f"{name}-{digest}.png"
    try:
        with path.open("xb") as output:
            output.write(data)
    except FileExistsError:
        if path.read_bytes() != data:
            raise RuntimeError(f"Refusing to overwrite a different preview: {path}")
    print(path.relative_to(ROOT) if path.is_relative_to(ROOT) else path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=BUILD / "Release/labs_pure_gpu_snake_res_lang_joy_spine.exe")
    parser.add_argument("--output", type=Path, default=BUILD / "previews")
    args = parser.parse_args()
    exe = args.exe.resolve(strict=True)
    directory = args.output.resolve()
    directory.mkdir(parents=True, exist_ok=True)
    previous = {p: p.stat().st_mtime_ns for p in exe.parent.glob("*.ppm")}
    subprocess.run([
        sys.executable, str(ROOT / "tests/phys/run_silent.py"), "--exe", str(exe),
        "--log", str(directory / "smoke.log"), "--timeout", "100", "--", "--smoke", "--capture",
    ], check=True)
    # Ignore stale frames from earlier runs, including optional scenes.
    frames = sorted(p for p in exe.parent.glob("*.ppm") if p.stat().st_mtime_ns != previous.get(p))
    if not frames:
        raise RuntimeError("The smoke test produced no new frames")
    for frame in frames:
        with Image.open(frame) as image:
            export_png(image, directory, frame.stem)
            if frame.stem.startswith(("paused", "menu-", "sound-", "defaults-", "sliders-", "grass-")) and \
                    not frame.stem.startswith("grass-max-board"):
                export_png(image.crop(PANEL), directory, frame.stem + "-panel")


if __name__ == "__main__":
    main()
