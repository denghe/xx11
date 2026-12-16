"""Archive official SDL3 gamepad tables. Requires Python 3.14 or newer."""

import argparse
from compression import zstd
import hashlib
import io
import json
from pathlib import Path
import re
import subprocess
import tarfile
import tempfile
from urllib.request import urlopen


REPO = "libsdl-org/SDL"
TABLES = {
    "src/joystick/SDL_gamepad_db.h": b"s_GamepadMappings",
    "src/joystick/controller_list.h": b"arrControllers",
    "src/joystick/usb_ids.h": b"USB_VENDOR_",
}


def fetch(url):
    with urlopen(url, timeout=20) as response:
        return response.read()


def snapshot(local):
    if local:
        def git(*args):
            return subprocess.check_output(["git", "-C", str(local), *args], timeout=30)

        commit = git("rev-parse", "--verify", "origin/main^{commit}").decode().strip()
    else:
        commit = json.loads(fetch(f"https://api.github.com/repos/{REPO}/commits/main"))["sha"]
    if not re.fullmatch("[0-9a-f]{40}", commit):
        raise ValueError("Invalid commit ID")

    files = {}
    for path, marker in TABLES.items():
        data = (git("show", f"{commit}:{path}") if local else
                fetch(f"https://raw.githubusercontent.com/{REPO}/{commit}/{path}"))
        if marker not in data:
            raise ValueError(f"Unexpected table format in {path}")
        files[path] = data
    manifest = {
        "repository": f"https://github.com/{REPO}",
        "commit": commit,
        "sha256": {path: hashlib.sha256(data).hexdigest() for path, data in files.items()},
    }
    files["manifest.json"] = (json.dumps(manifest, indent=2) + "\n").encode()
    return commit, files


def pack(files):
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w") as archive:
        for path, data in files.items():
            entry = tarfile.TarInfo(path)
            entry.size = len(data)
            archive.addfile(entry, io.BytesIO(data))
    return zstd.compress(buf.getvalue(), level=15)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--local", type=Path, help="Use cached origin/main in an SDL clone offline")
    parser.add_argument("--output", type=Path, default=Path("build/sdl-gamepads.tar.zst"))
    args = parser.parse_args()
    commit, files = snapshot(args.local)
    data = pack(files)
    target = args.output
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        staged = Path(tmp) / "snapshot"
        staged.write_bytes(data)
        with tarfile.open(fileobj=io.BytesIO(zstd.decompress(staged.read_bytes())), mode="r:") as archive:
            if {entry.name: archive.extractfile(entry).read() for entry in archive} != files:
                raise ValueError("Archive verification failed")
        staged.replace(target)
    print(f"{commit}  {sum(map(len, files.values()))} -> {len(data)} bytes  {target}")


if __name__ == "__main__":
    main()
