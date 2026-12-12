"""Compare GPU snake rendering before/after an optimization, silently.

    python tests/phys/benchmark_outlines.py --before-exe build/phys/Release/examples_phys_before.exe
    python tests/phys/benchmark_outlines.py --before-exe build/phys/Release/examples_phys_before_markers.exe --output build/phys/marker-benchmark --title "Snake attachment marker benchmark"

Both executables use the GPU solver and the same stress scene: 1000 snakes,
100 body segments, speed 600, snake scale .15, attachment markers off/on.
All runs are sequential on invisible Win32 desktops; order alternates per pair.
"""

import argparse
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import statistics
import subprocess
import sys

from benchmark_compute import METRICS, ROOT, result_from_log


LABELS = {
    "cpu_solve_ms": "CPU solve/dispatch",
    "cpu_draw_ms": "CPU draw submission",
    "gpu_solve_ms": "GPU compute",
    "gpu_draw_ms": "GPU draw interval",
    "frame_ms": "Frame including Present",
}


def validate_result(result, frames, markers, log):
    expected = {
        "backend": "gpu", "tracks": 1000, "bodies": 100, "speed": 600.,
        "scale": .15, "markers": markers, "warmup_frames": 60,
        "measured_frames": frames, "timestamp_skipped": 0, "timestamp_disjoint": 0,
        "vsync": False,
    }
    if any(result.get(key) != value for key, value in expected.items()):
        raise RuntimeError(f"Unexpected benchmark configuration or incomplete timestamp queries in {log}")
    if not math.isclose(result.get("fixed_dt", 0), 1 / 60, rel_tol=1e-12):
        raise RuntimeError(f"Benchmark did not use fixed 1/60 s simulation steps in {log}")
    for metric in METRICS:
        summary = result[metric]
        expected_samples = frames - 1 if metric == "frame_ms" else frames
        if summary.get("samples") != expected_samples:
            raise RuntimeError(f"Expected {expected_samples} complete {metric} samples in {log}")
        if any(summary[key] < 0 for key in ("mean", "p50", "p95")):
            raise RuntimeError(f"Negative {metric} time in {log}")


def summarize(runs):
    rows = []
    for markers in (False, True):
        row = {"markers": markers}
        for variant in ("before", "after"):
            samples = [run for run in runs if run["markers"] == markers and run["variant"] == variant]
            if samples:
                row[variant] = {
                    metric: {
                        statistic: statistics.median(run[metric][statistic] for run in samples)
                        for statistic in ("mean", "p50", "p95")
                    }
                    for metric in METRICS
                }
        if "before" in row and "after" in row:
            row["comparison"] = {}
            for metric in METRICS:
                before, after = row["before"][metric]["p50"], row["after"][metric]["p50"]
                row["comparison"][metric] = {
                    "p50_speedup": before / after if after > 0 else None,
                    "p50_reduction_percent": (1 - after / before) * 100 if before > 0 else None,
                }
        if len(row) > 1:
            rows.append(row)
    return rows


def write_report(path, document):
    adapters = sorted({run["adapter"] for run in document["runs"]})
    lines = [
        f"# {document.get('title', 'Snake track outline benchmark')}", "",
        f"UTC: {document['created_utc']}. GPU: {', '.join(adapters)}.", "",
        "Both variants use --snake-backend gpu: 1000 snakes, 100 body segments "
        "plus head/tail, speed 600, snake scale .15. Attachment markers are tested off/on. "
        f"Each run has 60 warmup frames and {document['frames']} measured frames; "
        f"{document['repetitions']} repetitions per variant, fixed dt=1/60 s, "
        "1280 × 800, SDR, VSync off. Executables run sequentially on invisible Win32 desktops, "
        "with before/after order alternating for each repetition.", "",
        "Each displayed mean/p50/p95 is the median of that statistic across repetitions, in milliseconds. "
        "CPU draw measures scene submission. GPU draw is an elapsed timestamp interval that includes "
        "command-submission gaps. Frame time includes Present and the remaining loop; its last frame "
        "is excluded because the following Present is outside measurement. Timestamp queries retire "
        "asynchronously, and measured frames perform no body-state readback. "
        "All retained runs have complete timestamp samples and zero skipped/disjoint queries.", "",
        "| Markers | Metric | Before mean | Before p50 | Before p95 | After mean | After p50 | After p95 | p50 reduction | p50 speedup |",
        "|:---:|:---|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for row in document["summary"]:
        if "comparison" not in row:
            continue
        for metric in METRICS:
            before, after = row["before"][metric], row["after"][metric]
            comparison = row["comparison"][metric]
            reduction, speedup = comparison["p50_reduction_percent"], comparison["p50_speedup"]
            reduction_text = f"{reduction:.2f}%" if reduction is not None else "n/a"
            speedup_text = f"{speedup:.2f}×" if speedup is not None else "n/a"
            lines.append(
                f"| {'on' if row['markers'] else 'off'} | {LABELS[metric]} "
                f"| {before['mean']:.6f} | {before['p50']:.6f} | {before['p95']:.6f} "
                f"| {after['mean']:.6f} | {after['p50']:.6f} | {after['p95']:.6f} "
                f"| {reduction_text} | {speedup_text} |"
            )
    lines += ["", "Executable paths and SHA-256 hashes, exact commands, per-run results and isolation "
              "log paths are recorded in results.json. Application and isolation logs are beside it.", ""]
    path.write_text("\n".join(lines), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--before-exe", type=Path, required=True, help="Preserved baseline EXE before the optimization")
    parser.add_argument("--exe", type=Path, default=ROOT / "build/phys/Release/examples_phys.exe")
    parser.add_argument("--output", type=Path, default=ROOT / "build/phys/outline-benchmark")
    parser.add_argument("--title", default="Snake track outline benchmark", help="Title for the generated report")
    parser.add_argument("--frames", type=int, default=180)
    parser.add_argument("--repetitions", type=int, default=3)
    parser.add_argument("--timeout", type=float, default=180)
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("This benchmark requires Windows")
    if args.frames < 2 or args.repetitions < 1 or not math.isfinite(args.timeout) or args.timeout <= 0:
        parser.error("--frames must be >= 2, --repetitions >= 1, and --timeout positive and finite")
    executables = {"before": args.before_exe.expanduser().resolve(), "after": args.exe.expanduser().resolve()}
    for executable in executables.values():
        if not executable.is_file():
            parser.error(f"EXE does not exist: {executable}")
    if executables["before"] == executables["after"]:
        parser.error("--before-exe and --exe must refer to separate preserved executables")
    output = args.output.expanduser().resolve()
    output.mkdir(parents=True, exist_ok=True)
    document = {
        "created_utc": datetime.now(timezone.utc).isoformat(),
        "platform": platform.platform(),
        "processor": platform.processor() or os.environ.get("PROCESSOR_IDENTIFIER", ""),
        "executables": {
            variant: {"path": str(executable), "sha256": hashlib.sha256(executable.read_bytes()).hexdigest()}
            for variant, executable in executables.items()
        },
        "frames": args.frames, "repetitions": args.repetitions, "runs": [], "summary": [],
        "title": args.title,
    }
    for markers in (False, True):
        for repetition in range(args.repetitions):
            order = ("before", "after") if repetition % 2 == 0 else ("after", "before")
            for variant in order:
                name = f"b100-v600-s0.15-markers{int(markers)}-{variant}-r{repetition + 1}"
                log, isolation_log = output / (name + ".log"), output / (name + ".isolation.log")
                command = [
                    sys.executable, str(ROOT / "tests/phys/run_silent.py"),
                    "--exe", str(executables[variant]), "--log", str(log), "--timeout", str(args.timeout), "--",
                    "--snake", "--sdr", "--tracks", "1000", "--bodies", "100", "--speed", "600",
                    "--snake-scale", ".15", "--markers", "on" if markers else "off",
                    "--snake-backend", "gpu", "--snake-benchmark", str(args.frames),
                ]
                print(f"Running {name}", flush=True)
                with isolation_log.open("w", encoding="utf-8") as stream:
                    subprocess.run(command, cwd=ROOT, check=True, timeout=args.timeout + 20,
                                   stdout=stream, stderr=subprocess.STDOUT, encoding="utf-8")
                result = result_from_log(log)
                validate_result(result, args.frames, markers, log)
                if document["runs"]:
                    previous = document["runs"][0]
                    if any(result[key] != previous[key] for key in ("adapter", "feature_level")):
                        raise RuntimeError(f"Adapter or feature level changed between runs in {log}")
                result.update(variant=variant, repetition=repetition + 1, log=str(log),
                              isolation_log=str(isolation_log), command=command)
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
        print(f"Snake outline benchmark failed: {error}", file=sys.stderr)
        sys.exit(1)
