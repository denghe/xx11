"""Pack Spine 3.8 timeline keys and clip metadata for the embedded Windows resource."""

import json
import struct
import sys
from pathlib import Path


def key(frame, kind, component):
    x, y = frame.get("x", 0), frame.get("y", 0)
    curve = frame.get("curve", -1)
    if curve == "stepped":
        curve = -2
    if kind == "scale":
        x, y = frame.get("x", 1), frame.get("y", 1)
    elif kind == "rotate":
        x = frame.get("angle", 0)
    elif kind in ("position", "spacing"):
        x = frame.get(kind, 0)
    elif kind in ("mix", "transform"):
        a, b = ("scaleMix", "shearMix") if component else ("rotateMix", "translateMix")
        x, y = frame.get(a, 1), frame.get(b, 1)
    elif kind == "ik":
        if component:
            x = 1 if frame.get("bendPositive", True) else -1
            y = int(frame.get("compress", False)) + 2 * int(frame.get("stretch", False))
            curve = -2
        else:
            x, y = frame.get("mix", 1), frame.get("softness", 0)
    elif kind == "twoColor":
        rgba = bytes.fromhex(frame["light"] if component < 2 else frame["dark"] + "00")
        start = component % 2 * 2
        x, y = rgba[start] / 255, rgba[start + 1] / 255
    return struct.pack("<7f", frame.get("time", 0), x, y, curve, frame.get("c2", 0),
                       frame.get("c3", 1), frame.get("c4", 1))


def channels(animation, bones, fixture):
    # IDs match the channel switch in Model. Keep the original packing order.
    for name, tracks in sorted(animation.get("path", {}).items()):
        for code, kind in enumerate(("position", "spacing", "mix"), 4):
            if kind in tracks:
                yield code, name, kind, 0, tracks[kind]
    for kind, code in (("ik", 7), ("transform", 9)):
        for name, frames in sorted(animation.get(kind, {}).items()):
            for component in range(2):
                yield code + component, name, kind, component, frames
    for index, bone in enumerate(bones):
        tracks = animation.get("bones", {}).get(bone["name"], {})
        for code, kind in enumerate(("rotate", "translate", "scale", "shear")):
            if kind in tracks:
                yield code, str(index), kind, 0, tracks[kind]
    if fixture in (0, 1, 3):
        return
    for group in ("deform", "slots"):
        slots = animation.get(group, {})
        if group == "deform":
            slots = slots.get("default", {})
        for slot, tracks in sorted(slots.items()):
            for name, frames in sorted(tracks.items()):
                if group == "slots" and name == "twoColor":
                    for component in range(4):
                        yield 11, f"{slot}/dual{component}", name, component, frames
                elif group == "deform" or name == "color":
                    yield 11, f"{slot}/{name}", "channel", 0, frames


def string(value):
    return value.encode("utf-8") + b"\0"


def pack(paths):
    out = bytearray(b"SP38\x01")
    fixture = -1
    for path in paths:
        if path.parent.name == "checks":
            fixture += 1
        rig = json.loads(path.read_text(encoding="utf-8-sig"))
        for clip, animation in sorted(rig["animations"].items()):
            block = bytearray()
            for code, target, kind, component, frames in channels(animation, rig["bones"], fixture):
                if not frames:
                    continue
                block += bytes([code]) + string(target) + struct.pack("<I", len(frames))
                for frame in frames:
                    block += key(frame, kind, component)
            out += string(path.stem) + string(clip) + struct.pack("<bI", fixture, len(block)) + block
    return out


if __name__ == "__main__":
    dest = Path(sys.argv[1])
    data = pack(map(Path, sys.argv[2:]))
    dest.parent.mkdir(parents=True, exist_ok=True)
    if not dest.exists() or dest.read_bytes() != data:
        dest.write_bytes(data)
