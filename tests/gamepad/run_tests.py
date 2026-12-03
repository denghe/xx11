#!/usr/bin/env python3
"""Build/run only the standalone gamepad tests, with no project CMake/build.

Examples (run from any directory):
  py -I tests/gamepad/run_tests.py --compiler msvc --smoke
  py -I tests/gamepad/run_tests.py --compiler g++ --cxx C:/path/to/g++.exe
  py -I tests/gamepad/run_tests.py --compiler msvc --no-win32

--smoke creates a temporary hidden HWND to test real system DLL loading and HID
notification registration/cleanup. It does not require a connected controller.
Build artifacts are put in a new temporary directory outside the source tree.
"""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def find_vcvars() -> Path:
    installer = Path(os.environ.get("ProgramFiles(x86)", "C:/Program Files (x86)")) / "Microsoft Visual Studio/Installer/vswhere.exe"
    if installer.is_file():
        result = subprocess.run([str(installer), "-latest", "-products", "*", "-requires",
                                 "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
                                check=True, capture_output=True, text=True)
        path = Path(result.stdout.strip()) / "VC/Auxiliary/Build/vcvars64.bat"
        if path.is_file():
            return path
    base = Path(os.environ.get("ProgramFiles", "C:/Program Files")) / "Microsoft Visual Studio"
    paths = sorted(base.glob("*/*/VC/Auxiliary/Build/vcvars64.bat"))
    if paths:
        return paths[-1]
    raise RuntimeError("MSVC x64 toolchain not found; pass --vcvars or use --compiler g++")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--compiler", choices=("msvc", "g++"), default="msvc" if os.name == "nt" else "g++")
    parser.add_argument("--cxx", help="g++ executable path")
    parser.add_argument("--vcvars", type=Path, help="explicit trusted vcvars64.bat path")
    parser.add_argument("--no-win32", action="store_true", help="test portable mapping code with backends compiled out")
    parser.add_argument("--smoke", action="store_true")
    args = parser.parse_args()
    if not sys.flags.isolated:
        parser.error("run Python with -I")
    root = Path(__file__).resolve().parents[2]
    source = Path(__file__).resolve().parent / "gamepad_tests.cpp"
    subprocess.run([sys.executable, "-I", str(source.parent / "test_updater.py")], check=True)
    with tempfile.TemporaryDirectory(prefix="xx-gamepad-tests-") as directory:
        build = Path(directory)
        executable = build / ("gamepad_tests.exe" if os.name == "nt" else "gamepad_tests")
        if args.compiler == "msvc":
            vcvars = args.vcvars or find_vcvars()
            command = ["cl.exe", "/nologo", "/std:c++latest", "/Zc:preprocessor", "/EHsc", "/utf-8", "/W4", "/WX",
                       f"/I{root / 'include'}", str(source), f"/Fo:{build / 'gamepad_tests.obj'}", f"/Fe:{executable}"]
            if args.no_win32:
                command.append("/DXX_GAMEPAD_NO_WIN32")
            command.extend(["/link", "user32.lib"])
            batch = build / "compile.cmd"
            batch.write_text("@echo off\ncall " + subprocess.list2cmdline([str(vcvars)]) + " >nul\n"
                             "if errorlevel 1 exit /b 1\n" + subprocess.list2cmdline(command) + "\n"
                             "exit /b %errorlevel%\n", encoding="utf-8")
            subprocess.run(["cmd.exe", "/d", "/c", str(batch)], cwd=build, check=True)
        else:
            cxx = args.cxx or shutil.which("g++")
            if not cxx:
                raise RuntimeError("g++ not found; pass --cxx")
            command = [str(cxx), "-std=c++23", "-Wall", "-Wextra", "-Werror", "-pedantic",
                       "-I", str(root / "include"), str(source), "-o", str(executable)]
            if args.no_win32:
                command.append("-DXX_GAMEPAD_NO_WIN32")
            if os.name == "nt":
                command.extend(["-static", "-luser32"])
            subprocess.run(command, cwd=build, check=True)
        subprocess.run([str(executable)] + (["--smoke"] if args.smoke else []), cwd=build, check=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
