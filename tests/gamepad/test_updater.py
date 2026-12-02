#!/usr/bin/env python3
"""Offline tests for the explicit updater's pure functions; never call main/update."""
from __future__ import annotations

import ast
from collections import Counter
import hashlib
from pathlib import Path
import re
import runpy
import sys


def main() -> int:
    if not sys.flags.isolated:
        raise SystemExit("Run this test with Python -I")
    root = Path(__file__).resolve().parents[2]
    api = runpy.run_path(str(root / "tools" / "update_gamepad_mappings.py"))
    check_count = 0

    def check(condition: bool, message: str) -> None:
        nonlocal check_count
        check_count += 1
        if not condition:
            raise AssertionError(message)

    guid = "03000000010200000304000000000000"

    def row(fields: str, name: str = "fixture") -> str:
        return f"{guid},{name},{fields}"

    validate = api["validate_mapping"]
    for fields in ("a:b0,", "leftx:-a255~,", "a:h15.15,", "a:b0,crc:ABCD,",
                   "a:b0,paddle1:b200,touchpad:h15.15,misc6:+a255~,", "a:b0,platform:Windows,"):
        check(validate(row(fields)) is None, f"valid input rejected: {fields}")
    invalid_fields = (
        "a:b256,", "a:b-1,", "a:b,", "a:b9999999999999999999999999999,", "a:a256,",
        "a:a0garbage,", "a:a0~~,", "a:++a0,", "a:+b0,", "a:b0~,", "a:h0,", "a:h0.0,",
        "a:h0.16,", "a:h16.1,", "a:h0.1~,", "a:+h0.1,", "a:b0,a:b1,", "a:b0,crc:xyz,",
        "a:b0,platform:Windows,platform:Windows,", "a:b0\t,", "a:b0\n,", "a:b0\r,",
        "a:b0,touchpad:bad,", "platform:Windows,",
    )
    for fields in invalid_fields:
        check(validate(row(fields)) == "invalid_syntax", f"bad input accepted: {fields!r}")
    check(validate(row("+leftx:b0,-leftx:b1,a:b0,")) == "output_modifier", "output modifier accepted")
    check(validate(row("a:b0,unknown:b0,")) == "unknown_field", "unknown extension accepted")
    check(validate(row("a:b0,platform:Linux,")) == "platform", "wrong platform accepted")
    check(validate(row("a:b0,", "a" * 128)) == "invalid_syntax", "long name accepted")
    check(validate(row("a:b0,", "\u00f6" * 64)) == "invalid_syntax", "UTF-8 name limit differs from runtime")
    check(validate(row("a:b0," + "," * 4096)) == "invalid_syntax", "long line accepted")
    for text in ('quote" slash\\', "UTF-8 \u00f6\u4e2d", "??/trigraph", "\n\x00\x7f", "\u00f6af012345"):
        escaped = api["c_string"](text)
        decoded = ast.literal_eval(escaped).encode("latin-1").decode("utf-8")
        check(decoded == text, "C literal did not preserve UTF-8 bytes")
        check(escaped.isascii(), "C literals must be compiler-encoding independent")

    select = api["select_windows"]
    fixture = "\n".join([
        "# offline fixture", "", row("a:b0,platform:Linux,"), row("a:b0,platform:WindowsExtra,"),
        row("a:b0,platform:Windows,"), row("a:b1,platform:Windows,"),
        row("+leftx:b0,platform:Windows,"), row("a:b256,platform:Windows,"),
        row("unknown:b0,platform:Windows,"),
    ])
    rows, stats, reasons = select(fixture)
    check(rows == [row("a:b1,platform:Windows,")], "final valid duplicate must win")
    check(stats == Counter(accepted=2, rejected=3, skipped=4, duplicates=1), "selection statistics differ")
    check(reasons == Counter(output_modifier=1, invalid_syntax=1, unknown_field=1), "rejection categories differ")

    header_path = root / "deps" / "xx_gamepad_mappings.h"
    seeds, local_hash = api["read_seeds"](header_path)
    check(len(seeds) == 7, "XInput seeds lost")
    local_payload = (root / "glfw" / "src" / "mappings.h").read_bytes()
    check(hashlib.sha256(local_payload).hexdigest() == local_hash, "local source SHA-256 does not match")
    body = local_payload.decode("utf-8").split("#if defined(_GLFW_WIN32)", 1)[1].split("#endif", 1)[0]
    local_rows = [ast.literal_eval(line.strip()[:-1]) for line in body.splitlines() if line.strip().startswith('"')]
    snapshot = header_path.read_text(encoding="utf-8")
    snapshot_rows = [ast.literal_eval(line.strip()[:-1]).encode("latin-1").decode("utf-8")
                     for line in snapshot.splitlines() if line.startswith('"') and line.endswith(",")]
    check(snapshot_rows == local_rows, "offline snapshot must preserve local Windows rows verbatim and in order")
    metadata = {key: ast.literal_eval(value) for key, value in
                re.findall(r'^inline constexpr char (\w+)\[\] = (".*");$', snapshot, re.MULTILINE)}
    output_stats = {key: int(value) for key, value in
                    re.findall(r'^inline constexpr unsigned (\w+) = (\d+)u;$', snapshot, re.MULTILINE)}
    reasons = Counter(validate(line) for line in snapshot_rows)
    check(reasons[None] == output_stats["runtimeAccepted"] == 839, "runtime accepted count differs")
    check(reasons["output_modifier"] == output_stats["runtimeRejected"] == 17, "output modifier count differs")
    render = api["render_header"]
    rendered = render(snapshot_rows, metadata, output_stats)
    check(rendered == header_path.read_bytes(), "snapshot rendering is not reproducible")
    check(rendered == render(snapshot_rows, dict(reversed(list(metadata.items()))),
                             dict(reversed(list(output_stats.items())))), "output depends on dictionary insertion order")
    check(metadata["seedSha256"] == hashlib.sha256(("\n".join(seeds) + "\n").encode()).hexdigest(), "seed SHA-256 differs")
    print(f"mapping updater offline tests passed: {check_count} checks; no downloads or updates executed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
