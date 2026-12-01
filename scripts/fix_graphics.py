#!/usr/bin/env python3
"""Правка Config/graphics.cfg: разрешение и CRLF.

Игра не разбирает конфиг с LF-переводами строк (пишет
"ParseConfig: Can't load Config\\Graphics.cfg" и падает), поэтому
файл редактируется побайтно с сохранением CRLF.
"""
import re
import sys

path = sys.argv[1]
width = int(sys.argv[2]) if len(sys.argv) > 2 else 1024
height = int(sys.argv[3]) if len(sys.argv) > 3 else 768
aspect = round(width / height, 4)

data = open(path, "rb").read()

# Разрешения в блоках DisplayMode / Interface / Simulation.
data = re.sub(
    rb"resolution = \{\s*\d+\s*,\s*\d+\s*\};",
    b"resolution = {%d, %d};" % (width, height),
    data,
)

# aspect — только в DisplayMode и Simulation (первые два), AVI не трогаем.
seen = [0]


def _aspect(match):
    seen[0] += 1
    if seen[0] > 2:
        return match.group(0)
    return b"aspect = %s;" % str(aspect).encode()


data = re.sub(rb"aspect = \d+(?:\.\d+)?;", _aspect, data)

open(path, "wb").write(data)
print(f"  разрешение: {width}x{height}, aspect {aspect}, строк CRLF: {data.count(bytes([13, 10]))}")
