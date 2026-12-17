"""Refresh the Windows gamepad database using Python 3.14+ and GLFW's sources."""

from compression import zstd
from pathlib import Path
import re
import tempfile
from urllib.request import urlopen


RAW = "https://raw.githubusercontent.com/"
DATABASE = RAW + "gabomdq/SDL_GameControllerDB/master/gamecontrollerdb.txt"
TEMPLATE = RAW + "glfw/glfw/master/src/mappings.h.in"
OUTPUT = Path(__file__).resolve().parents[1] / "resources" / "gamecontrollerdb.txt.zst"


def download(url):
    with urlopen(url, timeout=30) as response:
        return response.read().decode("utf-8-sig")


def windows_mappings(database, template):
    rows = [line for line in database.splitlines()
            if re.match(r"^[0-9a-fA-F]", line) and "platform:Windows" in line.split(",")]
    header, marker, rest = template.partition("const char* _glfwDefaultMappings[]")
    if not marker or "Copyright" not in header:
        raise ValueError("Unexpected GLFW mapping template")
    block = rest.split("@GLFW_WIN32_MAPPINGS@", 1)[1].split("#endif", 1)[0]
    seeds = re.findall(r'^\s*"(78696e707574[^"]+)",', block, re.MULTILINE)
    if not rows or len(seeds) < 7:
        raise ValueError("Missing Windows mappings or GLFW XInput entries")
    if any(not re.match(r"^[0-9a-fA-F]{32},[^,]+,", row) for row in rows + seeds):
        raise ValueError("Invalid mapping GUID or name")

    # Keep both upstream license notices as comments accepted by the text loader.
    comments = ["# Windows-only export of SDL_GameControllerDB and GLFW XInput mappings."]
    comments.extend("#" + line[2:] for line in header.splitlines() if line.startswith("//"))
    payload = ("\n".join(comments + rows + seeds) + "\n").encode("utf-8")
    return payload, len(rows), len(seeds)


def main():
    payload, count, seeds = windows_mappings(download(DATABASE), download(TEMPLATE))
    compressed = zstd.compress(payload, level=15)
    with tempfile.TemporaryDirectory(dir=OUTPUT.parent) as directory:
        staged = Path(directory) / OUTPUT.name
        staged.write_bytes(compressed)
        if zstd.decompress(staged.read_bytes()) != payload:
            raise ValueError("Zstd round-trip verification failed")
        staged.replace(OUTPUT)
    print(f"{count} Windows + {seeds} GLFW XInput mappings")
    print(f"{len(payload)} -> {len(compressed)} bytes in {OUTPUT}")


if __name__ == "__main__":
    main()
