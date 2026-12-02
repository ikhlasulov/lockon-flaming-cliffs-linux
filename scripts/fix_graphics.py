#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Set the resolution in Lock On's Config/graphics.cfg.

The game only parses the file with CRLF line endings; with LF it prints
"ParseConfig: Can't load Config\\Graphics.cfg" and aborts.  This script edits
the file as bytes and keeps its line endings unchanged.
"""
import re
import sys


def main() -> int:
    if len(sys.argv) < 2:
        print("usage: fix_graphics.py graphics.cfg [width height]", file=sys.stderr)
        return 2

    path = sys.argv[1]
    width = int(sys.argv[2]) if len(sys.argv) > 2 else 1024
    height = int(sys.argv[3]) if len(sys.argv) > 3 else 768
    aspect = round(width / height, 4)

    with open(path, "rb") as handle:
        data = handle.read()

    # Resolution appears in the DisplayMode / Interface / Simulation blocks.
    data = re.sub(
        rb"resolution = \{\s*\d+\s*,\s*\d+\s*\};",
        b"resolution = {%d, %d};" % (width, height),
        data,
    )

    # The aspect ratio appears only in DisplayMode and Simulation; leave AVI.
    seen = [0]

    def replace_aspect(match: re.Match[bytes]) -> bytes:
        seen[0] += 1
        if seen[0] > 2:
            return match.group(0)
        return b"aspect = %s;" % str(aspect).encode()

    data = re.sub(rb"aspect = \d+(?:\.\d+)?;", replace_aspect, data)

    with open(path, "wb") as handle:
        handle.write(data)

    print(
        f"  resolution: {width}x{height}, aspect {aspect}, "
        f"CRLF lines: {data.count(bytes([13, 10]))}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
