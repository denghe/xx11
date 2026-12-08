"""Compare fixed-camera P6 captures from legacy and migrated --smoke runs."""

from __future__ import annotations

import argparse
import csv
from pathlib import Path


def read_ppm(path: Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    offset = 0
    tokens: list[bytes] = []
    while len(tokens) < 4:
        while offset < len(data) and data[offset] in b" \t\r\n":
            offset += 1
        if offset < len(data) and data[offset] == ord("#"):
            offset = data.index(b"\n", offset) + 1
            continue
        start = offset
        while offset < len(data) and data[offset] not in b" \t\r\n":
            offset += 1
        if start == offset:
            raise ValueError(f"{path}: incomplete PPM header")
        tokens.append(data[start:offset])
    if tokens[0] != b"P6" or tokens[3] != b"255":
        raise ValueError(f"{path}: expected 8-bit binary RGB PPM")
    if data[offset : offset + 2] == b"\r\n":
        offset += 2
    else:
        offset += 1
    width, height = int(tokens[1]), int(tokens[2])
    pixels = data[offset:]
    if width <= 0 or height <= 0 or len(pixels) != width * height * 3:
        raise ValueError(f"{path}: invalid image dimensions or RGB data length")
    return width, height, pixels


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--max-mae", type=float, default=0.05,
                        help="Maximum mean absolute channel error on the 0..255 scale")
    parser.add_argument("--max-changed-fraction", type=float, default=0.01)
    args = parser.parse_args()
    baseline_paths = sorted(args.baseline.glob("*.ppm"))
    if not baseline_paths:
        parser.error("baseline directory has no PPM captures")
    rows = []
    failed = False
    for before_path in baseline_paths:
        after_path = args.candidate / before_path.name
        if not after_path.is_file():
            raise ValueError(f"Missing candidate capture: {after_path}")
        width, height, before = read_ppm(before_path)
        after_width, after_height, after = read_ppm(after_path)
        if (width, height) != (after_width, after_height):
            raise ValueError(f"{before_path.name}: capture dimensions differ")
        differences = [abs(a - b) for a, b in zip(before, after)]
        changed = sum(any(differences[i:i + 3]) for i in range(0, len(differences), 3))
        mae = sum(differences) / len(differences)
        fraction = changed / (width * height)
        passed = mae <= args.max_mae and fraction <= args.max_changed_fraction
        failed |= not passed
        row = {
            "image": before_path.name,
            "width": width,
            "height": height,
            "changed_pixels": changed,
            "changed_fraction": f"{fraction:.9f}",
            "mean_absolute_channel_error": f"{mae:.9f}",
            "maximum_channel_error": max(differences),
            "passed": passed,
        }
        rows.append(row)
        print(f"{before_path.name}: changed={changed}/{width * height} "
              f"mae={mae:.6f} max={max(differences)} passed={passed}")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("w", newline="", encoding="utf-8") as output:
        writer = csv.DictWriter(output, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
