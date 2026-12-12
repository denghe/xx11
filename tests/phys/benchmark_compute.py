"""Compare CPU and compute snake backends on invisible, isolated desktops.

    python tests/phys/benchmark_compute.py --frames 240 --repetitions 3
    python tests/phys/benchmark_compute.py --stress-only --frames 120 --repetitions 1

The EXE must support the benchmark CLI. Both backends simulate at fixed 1/60 s;
initialization, shader compilation and 60 warmup frames are excluded. Runs are
sequential to avoid having the compared processes compete for GPU resources.
"""

import argparse
from datetime import datetime, timezone
import json
import math
import os
from pathlib import Path
import platform
import statistics
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
PREFIX = "SNAKE_BENCHMARK "
METRICS = ("cpu_solve_ms", "cpu_draw_ms", "gpu_solve_ms", "gpu_draw_ms", "frame_ms")


def result_from_log(path):
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    found = [json.loads(line.split(PREFIX, 1)[1]) for line in lines if PREFIX in line]
    if len(found) != 1:
        raise RuntimeError(f"Expected one benchmark JSON record in {path}; found {len(found)}")
    result = found[0]
    if result.get("measured_frames", 0) < 2:
        raise RuntimeError(f"No measured frames in {path}")
    for name in METRICS:
        summary = result.get(name, {})
        if summary.get("samples", 0) < 1 or not all(
            isinstance(summary.get(key), (float, int)) and math.isfinite(summary[key])
            for key in ("mean", "p50", "p95")
        ):
            raise RuntimeError(f"Missing or invalid {name} samples in {path}")
    if result.get("vsync"):
        raise RuntimeError(f"Benchmark unexpectedly enabled vsync: {path}")
    return result


def summarize(runs):
    groups = {}
    for run in runs:
        key = (run["tracks"], run["bodies"], run["speed"], run["scale"], run["markers"])
        groups.setdefault(key, {}).setdefault(run["backend"], []).append(run)
    rows = []
    for (tracks, bodies, speed, scale, markers), backends in groups.items():
        row = dict(tracks=tracks, bodies=bodies, speed=speed, scale=scale, markers=markers)
        for backend, samples in backends.items():
            row[backend] = {
                metric: {
                    key: statistics.median(sample[metric][key] for sample in samples)
                    for key in ("mean", "p50", "p95")
                }
                for metric in METRICS
            }
        if "cpu" in row and "gpu" in row:
            for metric in ("cpu_solve_ms", "frame_ms"):
                denominator = row["gpu"][metric]["p50"]
                row[metric + "_speedup"] = row["cpu"][metric]["p50"] / denominator if denominator > 0 else None
        rows.append(row)
    return rows


def write_report(path, document):
    rows = document["summary"]
    adapters = sorted({run["adapter"] for run in document["runs"]})
    lines = [
        "# Snake compute benchmark", "",
        f"UTC: {document['created_utc']}. GPU: {', '.join(adapters)}.", "",
        f"{document['frames']} measured frames after 60 warmup frames, "
        f"{document['repetitions']} repetitions per backend, fixed simulation dt = 1/60 s. "
        "1280 × 800, SDR, vsync off, one process at a time on an invisible Win32 desktop.", "",
        "Values below are medians across runs of each run's frame median, in milliseconds. "
        "CPU solve includes head preparation, uploads and dispatch submission; CPU draw includes "
        "scene draw submission. GPU solve is timestamped immediately around compute. "
        "GPU draw includes GPU elapsed time and any command-submission gaps between solve and "
        "scene completion. Frame time includes Present and the rest of the loop, with the final "
        "frame excluded because its following Present is outside measurement. Timestamp queries "
        "are retired asynchronously; only the final drain waits. No body-state readback occurs in measured frames.", "",
        "| Bodies | Speed | Scale | Markers | CPU solve | GPU CPU solve | GPU compute | CPU draw submit | GPU draw submit | CPU frame | GPU frame | Frame speedup |",
        "|---:|---:|---:|:---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for row in rows:
        cpu, gpu = row.get("cpu"), row.get("gpu")
        if not cpu or not gpu:
            continue
        p50 = lambda backend, key: backend[key]["p50"]
        speedup = row["frame_ms_speedup"]
        lines.append(
            f"| {row['bodies']} | {row['speed']:g} | {row['scale']:g} | {'on' if row['markers'] else 'off'} "
            f"| {p50(cpu, 'cpu_solve_ms'):.3f} | {p50(gpu, 'cpu_solve_ms'):.3f} | {p50(gpu, 'gpu_solve_ms'):.3f} "
            f"| {p50(cpu, 'cpu_draw_ms'):.3f} | {p50(gpu, 'cpu_draw_ms'):.3f} "
            f"| {p50(cpu, 'frame_ms'):.3f} | {p50(gpu, 'frame_ms'):.3f} | {speedup:.2f}× |"
        )
    lines += ["", "Full means, p50 and p95 values, query counts, exact commands, executable paths and isolation logs "
              "are recorded in the adjacent JSON file and log directory.", ""]
    path.write_text("\n".join(lines), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", type=Path, default=ROOT / "build/phys/Release/examples_phys.exe")
    parser.add_argument("--baseline-exe", type=Path, help="Optional EXE with the same benchmark CLI for the CPU runs")
    parser.add_argument("--output", type=Path, default=ROOT / "build/phys/compute-benchmark")
    parser.add_argument("--frames", type=int, default=240)
    parser.add_argument("--repetitions", type=int, default=3)
    parser.add_argument("--timeout", type=float, default=180)
    parser.add_argument("--stress-only", action="store_true", help="Only 100 bodies, speed 600, scale .15, markers off/on")
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("This benchmark requires Windows")
    if args.frames < 2 or args.repetitions < 1 or not math.isfinite(args.timeout) or args.timeout <= 0:
        parser.error("--frames must be >= 2, --repetitions >= 1, and --timeout positive and finite")
    executable = args.exe.expanduser().resolve()
    baseline = (args.baseline_exe or args.exe).expanduser().resolve()
    for path in (executable, baseline):
        if not path.is_file():
            parser.error(f"EXE does not exist: {path}")
    output = args.output.expanduser().resolve()
    output.mkdir(parents=True, exist_ok=True)
    cases = [(100, 600., .15, False), (100, 600., .15, True)] if args.stress_only else [
        (bodies, speed, scale, False)
        for bodies in (5, 25, 100)
        for speed, scale in ((160., .55), (600., .55), (600., .15))
    ] + [(100, 600., .15, True)]
    document = {
        "created_utc": datetime.now(timezone.utc).isoformat(),
        "platform": platform.platform(),
        "processor": platform.processor() or os.environ.get("PROCESSOR_IDENTIFIER", ""),
        "exe": str(executable), "baseline_exe": str(baseline),
        "frames": args.frames, "repetitions": args.repetitions, "runs": [], "summary": [],
    }
    for bodies, speed, scale, markers in cases:
        for repetition in range(args.repetitions):
            # Alternate order to distribute thermal / clock drift between backends.
            for backend in (("cpu", "gpu") if repetition % 2 == 0 else ("gpu", "cpu")):
                name = f"b{bodies}-v{speed:g}-s{scale:g}-markers{int(markers)}-{backend}-r{repetition + 1}"
                log = output / (name + ".log")
                command = [
                    sys.executable, str(ROOT / "tests/phys/run_silent.py"),
                    "--exe", str(baseline if backend == "cpu" else executable),
                    "--log", str(log), "--timeout", str(args.timeout), "--",
                    "--snake", "--sdr", "--tracks", "1000", "--bodies", str(bodies),
                    "--speed", str(speed), "--snake-scale", str(scale), "--markers", "on" if markers else "off",
                    "--snake-backend", backend, "--snake-benchmark", str(args.frames),
                ]
                print(f"Running {name}", flush=True)
                subprocess.run(command, cwd=ROOT, check=True, timeout=args.timeout + 20)
                result = result_from_log(log)
                if result["backend"] != backend:
                    raise RuntimeError(f"Requested {backend}, got {result['backend']} in {log}")
                expected = {"tracks": 1000, "bodies": bodies, "speed": speed,
                            "scale": scale, "markers": markers, "measured_frames": args.frames}
                if any(result.get(key) != value for key, value in expected.items()):
                    raise RuntimeError(f"Benchmark configuration does not match requested case in {log}")
                if not math.isclose(result.get("fixed_dt", 0), 1 / 60, rel_tol=1e-12):
                    raise RuntimeError(f"Benchmark did not use fixed 1/60 s simulation steps in {log}")
                result.update(repetition=repetition + 1, log=str(log), command=command)
                document["runs"].append(result)
                document["summary"] = summarize(document["runs"])
                (output / "results.json").write_text(json.dumps(document, indent=2), encoding="utf-8")
                write_report(output / "results.md", document)
    print(f"Results: {output / 'results.md'}", flush=True)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        print(f"Snake benchmark failed: {error}", file=sys.stderr)
        sys.exit(1)
