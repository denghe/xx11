"""Compare deterministic fbx_math_regression RGBA captures (standard library only)."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct
import zlib


def write_png(path: Path, width: int, height: int, rgba: bytes) -> None:
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    rows = b"".join(b"\0" + rgba[y * width * 4 : (y + 1) * width * 4] for y in range(height))
    path.write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(rows))
        + chunk(b"IEND", b"")
    )


def compare(args: argparse.Namespace) -> int:
    baseline = json.loads((args.baseline / "manifest.json").read_text())
    candidate = json.loads((args.candidate / "manifest.json").read_text())
    if baseline["schema"] != 1 or candidate["schema"] != 1:
        raise ValueError("Unsupported manifest schema")
    if baseline["format"] != candidate["format"]:
        raise ValueError("Capture formats differ")
    expected = {case["name"]: case for case in baseline["cases"]}
    actual = {case["name"]: case for case in candidate["cases"]}
    if expected.keys() != actual.keys():
        raise ValueError("Capture case names differ")
    if baseline["checks"] != candidate["checks"] or not all(candidate["checks"].values()):
        raise ValueError("Input compatibility checks differ or failed")
    args.output.mkdir(parents=True, exist_ok=True)
    results = []
    for name, case in expected.items():
        other = actual[name]
        for key in ("width", "height", "api", "frame", "time"):
            if case[key] != other[key]:
                raise ValueError(f"{name}: capture setting {key} differs")
        width, height = case["width"], case["height"]
        a = (args.baseline / f"{name}.rgba").read_bytes()
        b = (args.candidate / f"{name}.rgba").read_bytes()
        if len(a) != width * height * 4 or len(b) != len(a):
            raise ValueError(f"{name}: invalid raw image size")
        channel_delta = bytes(abs(x - y) for x, y in zip(a, b))
        changed_pixels = sum(any(channel_delta[i:i + 4]) for i in range(0, len(a), 4))
        changed_over_one = sum(max(channel_delta[i:i + 4]) > 1 for i in range(0, len(a), 4))
        mask_delta = sum((a[i] != 0) != (b[i] != 0) for i in range(3, len(a), 4))
        max_delta = max(channel_delta, default=0)
        mean_delta = sum(channel_delta) / len(channel_delta)
        fraction = changed_pixels / (width * height)
        failures = []
        if max_delta > args.max_channel_delta:
            failures.append("maximum channel delta")
        if mean_delta > args.max_mean_delta:
            failures.append("mean channel delta")
        if fraction > args.max_changed_fraction:
            failures.append("changed pixel fraction")
        if mask_delta > args.max_mask_pixels:
            failures.append("alpha coverage")
        result = {
            "name": name,
            "passed": not failures,
            "exact": a == b,
            "changed_pixels": changed_pixels,
            "changed_fraction": fraction,
            "pixels_over_one_lsb": changed_over_one,
            "maximum_channel_delta": max_delta,
            "mean_channel_delta": mean_delta,
            "alpha_mask_changed_pixels": mask_delta,
            "baseline_sha256": hashlib.sha256(a).hexdigest(),
            "candidate_sha256": hashlib.sha256(b).hexdigest(),
            "failures": failures,
        }
        results.append(result)
        write_png(args.output / f"{name}-baseline.png", width, height, a)
        write_png(args.output / f"{name}-candidate.png", width, height, b)
        diff = bytearray(channel_delta)
        for i in range(0, len(diff), 4):
            for c in range(3):
                diff[i + c] = min(255, diff[i + c] * 16)
            diff[i + 3] = 255
        write_png(args.output / f"{name}-diff-x16.png", width, height, diff)
        print(f"{'PASS' if not failures else 'FAIL'} {name}: "
              f"changed={changed_pixels}, max={max_delta}, mean={mean_delta:.8f}, alphaMask={mask_delta}")
    passed = all(r["passed"] for r in results)
    report = {
        "passed": passed,
        "baseline": str(args.baseline.resolve()),
        "candidate": str(args.candidate.resolve()),
        "thresholds": {
            "max_channel_delta": args.max_channel_delta,
            "max_mean_delta": args.max_mean_delta,
            "max_changed_fraction": args.max_changed_fraction,
            "max_mask_pixels": args.max_mask_pixels,
        },
        "input_checks": candidate["checks"],
        "exact_cases": sum(r["exact"] for r in results),
        "total_cases": len(results),
        "cases": results,
    }
    (args.output / "comparison.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"{sum(r['passed'] for r in results)}/{len(results)} cases passed; "
          f"{report['exact_cases']} byte-identical; report: {args.output / 'comparison.json'}")
    return 0 if passed else 1


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--max-channel-delta", type=int, default=4)
    parser.add_argument("--max-mean-delta", type=float, default=0.02)
    parser.add_argument("--max-changed-fraction", type=float, default=0.001)
    parser.add_argument("--max-mask-pixels", type=int, default=2)
    raise SystemExit(compare(parser.parse_args()))
