"""Run a Windows EXE on an isolated, non-visible desktop, without desktop input.

    python tests/phys/run_silent.py -- --snake-smoke --sdr
    python tests/phys/run_silent.py --timeout 10 -- --snake --sdr --seconds 3

The desktop is never switched into view. Application stdout/stderr share --log;
the launcher returns the application exit code, or 124 on timeout. This runs the
real window/renderer; it is not a substitute for screenshots or physical input.
"""

import argparse
import ctypes as c
from ctypes import wintypes as w
import math
import os
from pathlib import Path
import subprocess
import sys
import time
import uuid


ROOT = Path(__file__).resolve().parents[2]


class SecurityAttributes(c.Structure):
    _fields_ = [("length", w.DWORD), ("descriptor", c.c_void_p), ("inherit", w.BOOL)]


class StartupInfo(c.Structure):
    _fields_ = [
        ("cb", w.DWORD), ("reserved", w.LPWSTR), ("desktop", w.LPWSTR),
        ("title", w.LPWSTR), ("x", w.DWORD), ("y", w.DWORD),
        ("x_size", w.DWORD), ("y_size", w.DWORD), ("x_chars", w.DWORD),
        ("y_chars", w.DWORD), ("fill", w.DWORD), ("flags", w.DWORD),
        ("show", w.WORD), ("reserved_size", w.WORD), ("reserved_data", c.c_void_p),
        ("stdin", w.HANDLE), ("stdout", w.HANDLE), ("stderr", w.HANDLE),
    ]


class ProcessInformation(c.Structure):
    _fields_ = [
        ("process", w.HANDLE), ("thread", w.HANDLE),
        ("process_id", w.DWORD), ("thread_id", w.DWORD),
    ]


def run(executable, log, timeout, arguments):
    kernel = c.WinDLL("kernel32", use_last_error=True)
    user = c.WinDLL("user32", use_last_error=True)
    user.CreateDesktopW.argtypes = [w.LPCWSTR, w.LPCWSTR, c.c_void_p, w.DWORD, w.DWORD, c.c_void_p]
    user.CreateDesktopW.restype = w.HANDLE
    user.CloseDesktop.argtypes = [w.HANDLE]
    user.CloseDesktop.restype = w.BOOL
    user.OpenInputDesktop.argtypes = [w.DWORD, w.BOOL, w.DWORD]
    user.OpenInputDesktop.restype = w.HANDLE
    user.GetThreadDesktop.argtypes = [w.DWORD]
    user.GetThreadDesktop.restype = w.HANDLE
    user.GetUserObjectInformationW.argtypes = [w.HANDLE, c.c_int, c.c_void_p, w.DWORD, c.POINTER(w.DWORD)]
    user.GetUserObjectInformationW.restype = w.BOOL
    enum_window = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    user.EnumDesktopWindows.argtypes = [w.HANDLE, enum_window, w.LPARAM]
    user.EnumDesktopWindows.restype = w.BOOL
    user.GetWindowThreadProcessId.argtypes = [w.HWND, c.POINTER(w.DWORD)]
    user.GetWindowThreadProcessId.restype = w.DWORD
    kernel.CreateFileW.argtypes = [
        w.LPCWSTR, w.DWORD, w.DWORD, c.POINTER(SecurityAttributes), w.DWORD, w.DWORD, w.HANDLE,
    ]
    kernel.CreateFileW.restype = w.HANDLE
    kernel.CreateProcessW.argtypes = [
        w.LPCWSTR, w.LPWSTR, c.c_void_p, c.c_void_p, w.BOOL, w.DWORD,
        c.c_void_p, w.LPCWSTR, c.POINTER(StartupInfo), c.POINTER(ProcessInformation),
    ]
    kernel.CreateProcessW.restype = w.BOOL
    kernel.WaitForSingleObject.argtypes = [w.HANDLE, w.DWORD]
    kernel.WaitForSingleObject.restype = w.DWORD
    kernel.GetExitCodeProcess.argtypes = [w.HANDLE, c.POINTER(w.DWORD)]
    kernel.GetExitCodeProcess.restype = w.BOOL
    kernel.TerminateProcess.argtypes = [w.HANDLE, w.UINT]
    kernel.TerminateProcess.restype = w.BOOL
    kernel.CloseHandle.argtypes = [w.HANDLE]
    kernel.CloseHandle.restype = w.BOOL

    def desktop_label(handle):
        needed = w.DWORD()
        user.GetUserObjectInformationW(handle, 2, None, 0, c.byref(needed))  # UOI_NAME
        if not needed.value:
            raise c.WinError(c.get_last_error())
        label = c.create_unicode_buffer((needed.value + c.sizeof(c.c_wchar) - 1) // c.sizeof(c.c_wchar))
        if not user.GetUserObjectInformationW(handle, 2, label, c.sizeof(label), c.byref(needed)):
            raise c.WinError(c.get_last_error())
        return label.value

    def process_windows(handle, pid):
        count = 0
        @enum_window
        def visit(hwnd, _):
            nonlocal count
            owner = w.DWORD()
            user.GetWindowThreadProcessId(hwnd, c.byref(owner))
            count += owner.value == pid
            return True
        c.set_last_error(0)
        if not user.EnumDesktopWindows(handle, visit, 0):
            # A new desktop with no windows returns FALSE without an error.
            error = c.get_last_error()
            if error:
                raise c.WinError(error)
        return count

    desktop_name = "xx11-phys-" + uuid.uuid4().hex
    desktop = user.CreateDesktopW(desktop_name, None, None, 0, 0x01FF, None)
    if not desktop:
        raise c.WinError(c.get_last_error())

    handles = []
    process = ProcessInformation()
    completed = False
    timed_out = False
    input_desktop = None
    try:
        input_desktop = user.OpenInputDesktop(0, False, 0x0041)  # READOBJECTS | ENUMERATE
        if not input_desktop:
            raise c.WinError(c.get_last_error())
        print(f"Silent desktops: input={desktop_label(input_desktop)}; private={desktop_name}", flush=True)
        security = SecurityAttributes(c.sizeof(SecurityAttributes), None, True)
        for path, access, disposition in ((str(log), 0x40000000, 2), ("NUL", 0x80000000, 3)):
            handle = kernel.CreateFileW(path, access, 3, c.byref(security), disposition, 0x80, None)
            if handle == c.c_void_p(-1).value:
                raise c.WinError(c.get_last_error())
            handles.append(handle)

        startup = StartupInfo()
        startup.cb = c.sizeof(startup)
        startup.desktop = desktop_name
        startup.flags = 0x100 | 0x1  # STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW
        startup.show = 0  # SW_HIDE; explicit application ShowWindow stays on the isolated desktop.
        startup.stdin = handles[1]
        startup.stdout = startup.stderr = handles[0]
        command = c.create_unicode_buffer(subprocess.list2cmdline([str(executable), *arguments]))
        # Cooperating test executables can check this before creating any window.
        child_environment = dict(os.environ, XX11_SILENT_DESKTOP=desktop_name)
        environment = c.create_unicode_buffer("\0".join(
            f"{key}={value}" for key, value in sorted(child_environment.items(), key=lambda item: item[0].upper())
        ) + "\0\0")
        if not kernel.CreateProcessW(str(executable), command, None, None, True,
                                    0x08000400, environment, str(executable.parent),
                                    c.byref(startup), c.byref(process)):  # NO_WINDOW | UNICODE_ENVIRONMENT
            raise c.WinError(c.get_last_error())

        deadline = time.monotonic() + timeout
        thread_desktop_name = None
        window_verified = False
        while True:
            # The GUI thread may not exist yet, or the process may already have exited.
            thread_desktop = user.GetThreadDesktop(process.thread_id)  # Borrowed handle; never close.
            if thread_desktop:
                try:
                    thread_desktop_name = desktop_label(thread_desktop)
                except OSError:
                    if kernel.WaitForSingleObject(process.process, 0) != 0:
                        raise
                if thread_desktop_name and thread_desktop_name != desktop_name:
                    raise RuntimeError(f"Isolation failed: PID {process.process_id} thread desktop is {thread_desktop_name}")
            private_windows = process_windows(desktop, process.process_id)
            input_windows = process_windows(input_desktop, process.process_id)
            if input_windows:
                raise RuntimeError(f"Isolation failed: PID {process.process_id} has {input_windows} window(s) on the input desktop")
            if private_windows and thread_desktop_name == desktop_name and not window_verified:
                window_verified = True
                print(f"Isolation verified: PID={process.process_id}; thread_desktop={thread_desktop_name}; "
                      f"private_windows={private_windows}; input_windows={input_windows}", flush=True)
            remaining = deadline - time.monotonic()
            interval = 1000 if window_verified else 50
            wait = kernel.WaitForSingleObject(process.process, max(0, min(interval, math.ceil(remaining * 1000))))
            if wait == 0:
                completed = True
                break
            if wait != 258:  # WAIT_TIMEOUT
                raise c.WinError(c.get_last_error())
            if time.monotonic() >= deadline:
                timed_out = True
                if not kernel.TerminateProcess(process.process, 124):
                    # It may have exited between waiting and termination.
                    if kernel.WaitForSingleObject(process.process, 0) != 0:
                        raise c.WinError(c.get_last_error())
                if kernel.WaitForSingleObject(process.process, 5000) != 0:
                    raise RuntimeError("Timed-out application did not stop")
                completed = True
                break
        code = w.DWORD()
        if not kernel.GetExitCodeProcess(process.process, c.byref(code)):
            raise c.WinError(c.get_last_error())
        if not window_verified:
            print(f"Isolation observation: PID={process.process_id}; thread_desktop={thread_desktop_name or 'not observed'}; "
                  "external GUI observation unavailable; check executable preflight in the app log", flush=True)
        result = 124 if timed_out else code.value
        print(f"Silent run: {'timeout' if timed_out else 'exit ' + str(result)}; log: {log}")
        return result
    finally:
        if process.process and not completed:
            # Clean up only the process created by this invocation.
            kernel.TerminateProcess(process.process, 130)
            kernel.WaitForSingleObject(process.process, 5000)
        for handle in (process.thread, process.process, *reversed(handles)):
            if handle:
                kernel.CloseHandle(handle)
        if input_desktop:
            user.CloseDesktop(input_desktop)
        user.CloseDesktop(desktop)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", type=Path, default=ROOT / "build/phys/Release/examples_phys.exe")
    parser.add_argument("--log", type=Path, default=ROOT / "build/phys/silent.log")
    parser.add_argument("--timeout", type=float, default=30)
    parser.add_argument("app_args", nargs=argparse.REMAINDER, help="EXE arguments after --")
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("This launcher requires Windows")
    if not math.isfinite(args.timeout) or args.timeout <= 0:
        parser.error("--timeout must be a positive finite number")
    executable = args.exe.expanduser().resolve()
    if not executable.is_file():
        parser.error(f"EXE does not exist: {executable}")
    log = args.log.expanduser().resolve()
    log.parent.mkdir(parents=True, exist_ok=True)
    arguments = args.app_args
    if arguments[:1] == ["--"]:
        arguments = arguments[1:]
    if not arguments:
        arguments = ["--snake", "--sdr", "--seconds", "3"]
    try:
        return run(executable, log, args.timeout, arguments)
    except (OSError, RuntimeError) as error:
        print(f"Silent run failed: {error}; log: {log}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print(f"Silent run interrupted; log: {log}", file=sys.stderr)
        return 130


if __name__ == "__main__":
    sys.exit(main())
