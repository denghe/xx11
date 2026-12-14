"""Build and optionally run the D3D11 upload ring benchmark on an invisible desktop.

    python tests/window/build_d3d11_upload_ring_benchmark.py --build-dir cmake-build-release --run -- build/d3d11-upload-ring/results-500000.csv 500000
"""

import argparse
from pathlib import Path
import re
import subprocess
import sys

from build_ui_window_benchmark import backend_define, developer_environment, engine_command


ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / "build/d3d11-upload-ring"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "cmake-build-release")
    parser.add_argument("--run", action="store_true")
    parser.add_argument("benchmark_args", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("This benchmark builder requires Windows and MSVC")
    build = args.build_dir.expanduser().resolve()
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    if not re.search(r"^CMAKE_BUILD_TYPE:STRING=Release$", cache, re.M):
        parser.error("--build-dir must be a Ninja Release build")
    if not (build / "build.ninja").is_file():
        parser.error("--build-dir must contain build.ninja")

    command = engine_command(build)
    compiler_match = re.match(r'^"([^"]+)"|^(\S+)', command)
    if not compiler_match:
        raise RuntimeError("Cannot find the MSVC compiler in compile_commands.json")
    compiler = Path(compiler_match.group(1) or compiler_match.group(2))
    environment = developer_environment(compiler)
    subprocess.run(["cmake", "--build", str(build), "--target", "xx"],
                   cwd=ROOT, env=environment, check=True)

    command = engine_command(build)
    includes = [quoted or plain for quoted, plain in
                re.findall(r'[-/]I(?:"([^"]+)"|([^\s]+))', command)]
    OUTPUT.mkdir(parents=True, exist_ok=True)
    obj = OUTPUT / "d3d11_upload_ring_benchmark.obj"
    compile_args = [
        str(compiler), "/nologo", "/TP", "/std:c++latest", "/EHsc", "/MD", "/O2",
        "/DNDEBUG", "/bigobj", "/utf-8", "/fp:fast", "/Zc:preprocessor",
        "/DUNICODE", "/D_UNICODE", "/DWIN32", "/D_WINDOWS", backend_define(command),
        "/DENKITS_TASK_PRIORITIES_NUM=3", "/D_SECURE_SCL=0", "/D_HAS_ITERATOR_DEBUGGING=0",
        *["/I" + path for path in includes], "/c",
        str(ROOT / "tests/window/d3d11_upload_ring_benchmark.cpp"), "/Fo" + str(obj),
    ]
    subprocess.run(compile_args, cwd=build, env=environment, check=True)

    ninja = (build / "build.ninja").read_text(encoding="utf-8")
    block = re.search(
        r'^build examples\\window\\examples_window\.exe:([^\n]+)\n((?:  [^\n]*\n)+)',
        ninja, re.M)
    if not block:
        raise RuntimeError("Cannot find the examples_window link rule")
    libraries_match = re.search(r'^  LINK_LIBRARIES = (.+)$', block.group(2), re.M)
    if not libraries_match:
        raise RuntimeError("Cannot find the engine dependency libraries")
    libraries = [quoted or plain for quoted, plain in
                 re.findall(r'"([^"]+)"|(\S+)', libraries_match.group(1))]
    exe = OUTPUT / "d3d11_upload_ring_benchmark.exe"
    link_args = [
        str(compiler.with_name("link.exe")), "/NOLOGO", "/MACHINE:X64", "/INCREMENTAL:NO",
        "/LTCG", "/SUBSYSTEM:CONSOLE", "/NODEFAULTLIB:libcmt.lib", "/OUT:" + str(exe),
        str(obj), "d3d11.lib", *libraries,
    ]
    subprocess.run(link_args, cwd=build, env=environment, check=True)
    print(f"Built {exe}", flush=True)
    if args.run:
        forwarded = args.benchmark_args
        if forwarded[:1] == ["--"]:
            forwarded = forwarded[1:]
        if not forwarded:
            forwarded = [str(OUTPUT / "results-500000.csv")]
        else:
            forwarded[0] = str(Path(forwarded[0]).expanduser().resolve())
        Path(forwarded[0]).parent.mkdir(parents=True, exist_ok=True)
        subprocess.run([
            sys.executable, str(ROOT / "tests/phys/run_silent.py"),
            "--exe", str(exe), "--log", str(OUTPUT / "benchmark.log"), "--timeout", "180",
            "--", *forwarded,
        ], cwd=ROOT, check=True)


if __name__ == "__main__":
    main()
