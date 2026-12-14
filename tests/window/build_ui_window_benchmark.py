"""Build the UI window benchmark; --run executes it on an invisible desktop.

    python tests/window/build_ui_window_benchmark.py --run -- C:/Codes/xx11/build/ui-window-benchmark/results.csv 5000
    python tests/window/build_ui_window_benchmark.py --run -- C:/Codes/xx11/build/ui-window-benchmark/unlimited.csv 5000 0

Arguments after -- are forwarded to the benchmark after its resource directory.
The optional window limit follows the maximum window count and defaults to 100.
Pass 0 to disable the limit.
The existing Ninja Release build supplies the application objects and libraries.
"""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / "build/ui-window-benchmark"


def developer_environment(compiler):
    vs_root = next(parent for parent in compiler.parents if parent.name == "VC").parent
    devcmd = vs_root / "Common7/Tools/VsDevCmd.bat"
    environment_text = subprocess.check_output(
        f'cmd.exe /d /c call "{devcmd}" -arch=x64 -host_arch=x64 >nul && set',
        text=True, errors="replace")
    environment = os.environ.copy()
    for line in environment_text.splitlines():
        if "=" in line and not line.startswith("="):
            key, value = line.split("=", 1)
            environment[key] = value
    return environment


def engine_command(build):
    commands = json.loads((build / "compile_commands.json").read_text(encoding="utf-8"))
    return next(entry["command"] for entry in commands
                if entry["file"].replace("\\", "/").endswith("/src/xx.cpp"))


def backend_define(command):
    match = re.search(r'[-/]DXX_DX_VERSION=(11|12)\b', command)
    if not match:
        raise RuntimeError("Missing XX_DX_VERSION in engine compile command")
    return match.group(0)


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
    subprocess.run(["cmake", "--build", str(build), "--target", "examples_window"],
                   cwd=ROOT, env=environment, check=True)

    command = engine_command(build)
    includes = [quoted or plain for quoted, plain in
                re.findall(r'[-/]I(?:"([^"]+)"|([^\s]+))', command)]
    includes.extend(str(ROOT / path) for path in (
        "examples/window/src", "examples/window/tp_base", "examples/window/tp_res", "DirectXMath/Inc"))
    OUTPUT.mkdir(parents=True, exist_ok=True)
    obj = OUTPUT / "ui_window_benchmark.obj"
    compile_args = [str(compiler), "/nologo", "/TP", "/std:c++latest", "/EHsc", "/MD", "/O2",
                    "/DNDEBUG", "/bigobj", "/utf-8", "/fp:fast", "/Zc:preprocessor",
                    "/DUNICODE", "/D_UNICODE", "/DWIN32", "/D_WINDOWS", backend_define(command),
                    "/DENKITS_TASK_PRIORITIES_NUM=3", "/D_SECURE_SCL=0", "/D_HAS_ITERATOR_DEBUGGING=0",
                    *["/I" + path for path in includes], "/c",
                    str(ROOT / "tests/window/ui_window_benchmark.cpp"), "/Fo" + str(obj)]
    subprocess.run(compile_args, cwd=build, env=environment, check=True)

    ninja = (build / "build.ninja").read_text(encoding="utf-8")
    block = re.search(r'^build examples\\window\\examples_window\.exe:([^\n]+)\n((?:  [^\n]*\n)+)',
                      ninja, re.M)
    if not block:
        raise RuntimeError("Cannot find the examples_window link rule")
    dependencies = block.group(1).split(" |", 1)[0].split()[1:]
    objects = [str(build / path) for path in dependencies
               if path.endswith(".obj") and not path.endswith("\\src\\main.cpp.obj")]
    libraries_match = re.search(r'^  LINK_LIBRARIES = (.+)$', block.group(2), re.M)
    if not objects or not libraries_match:
        raise RuntimeError("Cannot find the examples_window objects or libraries")
    libraries = libraries_match.group(1).split()
    exe = OUTPUT / "ui_window_benchmark.exe"
    link_args = [str(compiler.with_name("link.exe")), "/NOLOGO", "/MACHINE:X64", "/INCREMENTAL:NO",
                 "/LTCG", "/SUBSYSTEM:CONSOLE", "/NODEFAULTLIB:libcmt.lib", "/OUT:" + str(exe),
                 str(obj), *objects, *libraries]
    subprocess.run(link_args, cwd=build, env=environment, check=True)
    print(f"Built {exe}", flush=True)
    if args.run:
        forwarded = args.benchmark_args
        if forwarded[:1] == ["--"]:
            forwarded = forwarded[1:]
        if not forwarded:
            forwarded = [str(OUTPUT / "results.csv")]
        subprocess.run([sys.executable, str(ROOT / "tests/phys/run_silent.py"),
                        "--exe", str(exe), "--log", str(OUTPUT / "benchmark.log"), "--timeout", "180",
                        "--", str(ROOT / "examples/window"), *forwarded], cwd=ROOT, check=True)


if __name__ == "__main__":
    main()
