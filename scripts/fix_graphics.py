#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Widescreen configuration editor for Lock On: Flaming Cliffs.

The game engine opens ``Config\\Graphics.cfg`` (capital G) and reads the
``aspect`` field separately for the ``DisplayMode``, ``Interface`` and
``Simulation`` blocks.  The simulator uses the ``Simulation`` block, so a
4:3 value there stretches the 3D view on a widescreen monitor even when the
resolution is already 16:9 or 16:10.

This script edits the file as bytes, keeps CRLF line endings and only
touches the three display blocks.  The ``AVI`` block is left alone: it is
used for movie recording and keeps its 4:3 aspect.

When ``--fov hor+`` is requested, the snap view angles and the external
view default are scaled so that the vertical field of view is preserved.
The scaling is relative to the last applied aspect stored in
``Config/View/.widescreen.json``; without a state file the stock 4:3 view
angles are assumed.

Usage:
    fix_graphics.py --game PATH [--resolution WxH] [--aspect A]
                    [--fov hor+|off] [--fov-reapply] [--restore]

    fix_graphics.py FILE [WIDTH HEIGHT]          # old positional interface
"""
from __future__ import annotations

import argparse
import json
import math
import os
import re
import shutil
import sys
from pathlib import Path

BASE_ASPECT = 4.0 / 3.0
TARGET_BLOCKS = ("DisplayMode", "Interface", "Simulation")
BACKUP_SUFFIX = ".widescreen-orig"
STATE_NAME = ".widescreen.json"
MAX_VIEW_ANGLE = 170.0
DEFAULT_VIEW_LIMIT = 120.0


# ---------------------------------------------------------------------------
# Formatting and file helpers
# ---------------------------------------------------------------------------

def fmt_num(value: float) -> str:
    """Format a float without unnecessary trailing zeroes."""
    text = f"{value:.9f}".rstrip("0").rstrip(".")
    return text or "0"


def split_line_ending(line: str) -> tuple[str, str]:
    if line.endswith("\r\n"):
        return line[:-2], "\r\n"
    if line.endswith("\n"):
        return line[:-1], "\n"
    if line.endswith("\r"):
        return line[:-1], "\r"
    return line, ""


def read_latin1(path: Path) -> str:
    return path.read_bytes().decode("latin-1")


def atomic_write(path: Path, data: bytes) -> None:
    tmp = path.with_name(path.name + ".widescreen-tmp")
    try:
        tmp.write_bytes(data)
        try:
            shutil.copymode(path, tmp)
        except OSError:
            pass
        os.replace(tmp, path)
    finally:
        if tmp.exists():
            try:
                tmp.unlink()
            except OSError:
                pass


def backup_once(path: Path) -> Path:
    backup = path.with_name(path.name + BACKUP_SUFFIX)
    if not backup.exists():
        shutil.copy2(path, backup)
    return backup


def write_if_changed(path: Path, old_text: str, new_text: str) -> bool:
    if old_text == new_text:
        return False
    backup_once(path)
    atomic_write(path, new_text.encode("latin-1"))
    return True


# ---------------------------------------------------------------------------
# Finding the files the engine actually uses
# ---------------------------------------------------------------------------

def find_child_dir(parent: Path, name: str) -> Path | None:
    try:
        entries = list(parent.iterdir())
    except OSError:
        return None
    for entry in entries:
        if entry.is_dir() and entry.name.lower() == name.lower():
            return entry
    return None


def find_child_file(parent: Path, name: str) -> Path | None:
    try:
        entries = list(parent.iterdir())
    except OSError:
        return None
    exact = [p for p in entries if p.is_file() and p.name == name]
    if exact:
        return exact[0]
    for entry in entries:
        if entry.is_file() and entry.name.lower() == name.lower():
            return entry
    return None


def find_config_dir(game_dir: Path) -> Path:
    config_dir = find_child_dir(game_dir, "Config")
    if config_dir is None:
        raise FileNotFoundError(f"Config directory not found in {game_dir}")
    return config_dir


def find_config_files(game_dir: Path) -> list[Path]:
    config_dir = find_config_dir(game_dir)
    try:
        entries = [
            p
            for p in config_dir.iterdir()
            if p.is_file() and p.name.lower() == "graphics.cfg"
        ]
    except OSError as exc:
        raise FileNotFoundError(f"cannot read {config_dir}: {exc}") from exc
    if not entries:
        raise FileNotFoundError(f"Graphics.cfg not found in {config_dir}")
    # The engine opens Config\Graphics.cfg; prefer that exact spelling.
    entries.sort(key=lambda p: (p.name != "Graphics.cfg", p.name))
    return entries


def find_view_dir(game_dir: Path) -> Path | None:
    config_dir = find_child_dir(game_dir, "Config")
    if config_dir is None:
        return None
    return find_child_dir(config_dir, "View")


# ---------------------------------------------------------------------------
# Block-aware config parser
# ---------------------------------------------------------------------------

def _strip_comment(line: str) -> str:
    # The file uses // comments; there are no quoted braces in the blocks.
    pos = line.find("//")
    return line if pos < 0 else line[:pos]


def _block_name_same_line(code: str) -> str | None:
    match = re.match(r"^\s*([^\s{}=]+)\s*=\s*\{\s*$", code)
    if match:
        return match.group(1)
    match = re.match(r"^\s*([^\s{}=]+)\s*\{\s*$", code)
    if match:
        return match.group(1)
    return None


def _bare_block_name(code: str) -> str | None:
    match = re.match(r"^\s*([^\s{}=]+)\s*(?:=\s*)?$", code)
    if not match:
        return None
    name = match.group(1)
    if name in ("resolution", "aspect"):
        return None
    return name


def edit_config_text(
    text: str,
    width: int | None,
    height: int | None,
    aspect: float,
) -> tuple[str, list[str]]:
    """Update resolution/aspect in DisplayMode, Interface and Simulation.

    Returns the new text and a list of warnings.  AVI and all other blocks
    are left untouched.
    """
    lines = text.splitlines(keepends=True)
    frames: list[dict[str, object]] = []
    pending: str | None = None
    inserts: list[tuple[int, str, str]] = []
    warnings: list[str] = []

    for index, raw in enumerate(lines):
        content, ending = split_line_ending(raw)
        code = _strip_comment(content)
        stripped = code.strip()

        # A block name on the previous line, with "{" on this line.
        if pending is not None:
            if stripped == "{":
                frames.append(
                    {
                        "name": pending,
                        "resolution_idx": None,
                        "resolution_indent": "",
                        "aspect_found": False,
                    }
                )
                pending = None
                continue
            pending = None

        # Closing brace (possibly followed by a semicolon).
        if stripped.startswith("}"):
            if frames:
                frame = frames.pop()
                name = frame["name"]
                if name in TARGET_BLOCKS:
                    if (
                        frame["resolution_idx"] is not None
                        and not frame["aspect_found"]
                    ):
                        inserts.append(
                            (
                                int(frame["resolution_idx"]),
                                str(frame["resolution_indent"]),
                                ending,
                            )
                        )
                    elif frame["resolution_idx"] is None:
                        warnings.append(f"{name}: resolution line not found")
            continue

        # Block start on one line: "Name {" or "Name = {".
        name = _block_name_same_line(code)
        if name is not None:
            frames.append(
                {
                    "name": name,
                    "resolution_idx": None,
                    "resolution_indent": "",
                    "aspect_found": False,
                }
            )
            continue

        # Bare block name; the "=" and/or "{" may be on the next line.
        name = _bare_block_name(code)
        if name is not None:
            pending = name
            continue

        if stripped == "{":
            frames.append(
                {
                    "name": None,
                    "resolution_idx": None,
                    "resolution_indent": "",
                    "aspect_found": False,
                }
            )
            continue

        if not frames:
            continue
        frame = frames[-1]
        if frame["name"] not in TARGET_BLOCKS:
            continue

        if width is not None and height is not None:
            match = re.match(
                r"^(\s*)resolution\s*=\s*\{[^}]*\}\s*;(.*)$", content
            )
            if match:
                lines[index] = (
                    f"{match.group(1)}resolution = {{{width}, {height}}};"
                    f"{match.group(2)}{ending}"
                )
                frame["resolution_idx"] = index
                frame["resolution_indent"] = match.group(1)
                continue

        match = re.match(r"^(\s*)aspect\s*=\s*[0-9.]+(\s*;.*)$", content)
        if match:
            lines[index] = (
                f"{match.group(1)}aspect = {fmt_num(aspect)}"
                f"{match.group(2)}{ending}"
            )
            frame["aspect_found"] = True

    for index, indent, ending in sorted(inserts, key=lambda item: item[0], reverse=True):
        lines.insert(index + 1, f"{indent}aspect = {fmt_num(aspect)};{ending}")

    return "".join(lines), warnings


def find_block_body(text: str, name: str) -> str | None:
    pattern = re.compile(
        rf"(?m)^[ \t]*{re.escape(name)}[ \t]*(?:=[ \t]*)?(?:\r?\n[ \t]*)?\{{"
    )
    match = pattern.search(text)
    if not match:
        return None
    start = match.end()
    depth = 1
    index = start
    while index < len(text) and depth > 0:
        char = text[index]
        if char == "{":
            depth += 1
        elif char == "}":
            depth -= 1
        index += 1
    if depth != 0:
        return None
    return text[start : index - 1]


def read_block_value(text: str, block: str, key: str) -> str | None:
    body = find_block_body(text, block)
    if body is None:
        return None
    match = re.search(rf"(?m)^[ \t]*{re.escape(key)}\s*=\s*([^;\r\n]+)", body)
    return match.group(1).strip() if match else None


def current_resolution(text: str) -> tuple[int, int] | None:
    for block in ("Simulation", "DisplayMode"):
        value = read_block_value(text, block, "resolution")
        if value:
            numbers = re.findall(r"\d+", value)
            if len(numbers) >= 2:
                return int(numbers[0]), int(numbers[1])
    return None


def current_aspect(text: str) -> float | None:
    for block in ("Simulation", "DisplayMode"):
        value = read_block_value(text, block, "aspect")
        if value:
            try:
                return float(value)
            except ValueError:
                pass
    return None


# ---------------------------------------------------------------------------
# Hor+ field-of-view scaling
# ---------------------------------------------------------------------------

VIEW_ANGLE_RE = re.compile(
    r'(Snap\[\d+\]\[\d+\]\["viewAngle"\]\s*=\s*)([0-9]+(?:\.[0-9]+)?)'
)
EXTERNAL_DEFAULT_RE = re.compile(
    r"(ExternalViewAngleDefault\s*=\s*)([0-9]+(?:\.[0-9]+)?)"
)
VIEW_LIMIT_RE = re.compile(
    r"(CameraViewAngleLimits\[PlaneIndex\.[A-Za-z0-9_]+\]\s*=\s*\{\s*)"
    r"([0-9]+(?:\.[0-9]+)?)(\s*,\s*)([0-9]+(?:\.[0-9]+)?)(\s*\})"
)


def _scale_angle_files(
    view_dir: Path,
    factor: float,
    reset_limit: bool,
) -> tuple[float | None, list[str]]:
    """Scale snap view angles and the external default by factor.

    Returns the maximum scaled view angle and a list of messages.
    """
    messages: list[str] = []
    snap_files = [
        find_child_file(view_dir, "SnapViews.lua"),
        find_child_file(view_dir, "SnapViewsDefault.lua"),
    ]
    max_scaled: float | None = None

    for path in snap_files:
        if path is None:
            continue
        old_text = read_latin1(path)
        if abs(factor - 1.0) > 1e-12:
            local_max = max_scaled

            def replace(match: re.Match[str]) -> str:
                nonlocal local_max
                value = float(match.group(2)) * factor
                local_max = value if local_max is None else max(local_max, value)
                return match.group(1) + fmt_num(value)

            new_text = VIEW_ANGLE_RE.sub(replace, old_text)
            if write_if_changed(path, old_text, new_text):
                messages.append(f"scaled {path.name}")
            max_scaled = local_max
        else:
            values = [float(m.group(2)) for m in VIEW_ANGLE_RE.finditer(old_text)]
            if values:
                local_max = max(values)
                max_scaled = (
                    local_max
                    if max_scaled is None
                    else max(max_scaled, local_max)
                )

    view_file = find_child_file(view_dir, "View.lua")
    if view_file is not None:
        old_text = read_latin1(view_file)
        new_text = old_text
        if abs(factor - 1.0) > 1e-12:
            def replace_default(match: re.Match[str]) -> str:
                value = min(float(match.group(2)) * factor, MAX_VIEW_ANGLE)
                return match.group(1) + fmt_num(value)

            new_text = EXTERNAL_DEFAULT_RE.sub(replace_default, new_text)

        if reset_limit:
            limit = DEFAULT_VIEW_LIMIT
        elif max_scaled is not None:
            limit = min(
                MAX_VIEW_ANGLE,
                max(DEFAULT_VIEW_LIMIT, float(math.ceil(max_scaled + 1.0))),
            )
        else:
            limit = DEFAULT_VIEW_LIMIT

        def replace_limit(match: re.Match[str]) -> str:
            return (
                match.group(1)
                + match.group(2)
                + match.group(3)
                + fmt_num(limit)
                + match.group(5)
            )

        new_text = VIEW_LIMIT_RE.sub(replace_limit, new_text)
        if write_if_changed(view_file, old_text, new_text):
            messages.append(f"updated {view_file.name}")

    return max_scaled, messages


def read_state(state_path: Path) -> dict[str, object]:
    try:
        data = json.loads(state_path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}
    return data if isinstance(data, dict) else {}


def write_state(state_path: Path, aspect: float) -> None:
    data = {
        "aspect": round(aspect, 9),
        "view_aspect": round(aspect, 9),
        "base_aspect": round(BASE_ASPECT, 9),
        "fov": "hor+",
    }
    atomic_write(
        state_path,
        (json.dumps(data, indent=2, sort_keys=True) + "\n").encode("utf-8"),
    )


def apply_fov(
    game_dir: Path,
    new_aspect: float,
    fov: str,
    reapply: bool,
) -> None:
    view_dir = find_view_dir(game_dir)
    if view_dir is None:
        print("warning: Config/View not found; FOV not changed", file=sys.stderr)
        return
    state_path = view_dir / STATE_NAME
    state = read_state(state_path)

    if fov == "off":
        if not state:
            print("FOV: off (no state, nothing to revert)")
            return
        old_view_aspect = float(state.get("view_aspect", BASE_ASPECT))
        if abs(old_view_aspect - BASE_ASPECT) > 1e-9:
            factor = BASE_ASPECT / old_view_aspect
            _, messages = _scale_angle_files(view_dir, factor, reset_limit=True)
            for message in messages:
                print(f"FOV off: {message}")
        try:
            state_path.unlink()
        except OSError:
            pass
        print("FOV: off, stock 4:3 view angles restored")
        return

    if reapply:
        try:
            state_path.unlink()
        except OSError:
            pass
        state = {}

    old_view_aspect = (
        float(state.get("view_aspect", BASE_ASPECT)) if state else BASE_ASPECT
    )
    if old_view_aspect <= 0:
        old_view_aspect = BASE_ASPECT
    factor = new_aspect / old_view_aspect

    if abs(factor - 1.0) <= 1e-9:
        # Still make sure an old 120-degree limit does not clip wide views.
        _scale_angle_files(view_dir, 1.0, reset_limit=False)
        print(f"FOV: hor+ (already at aspect {fmt_num(new_aspect)})")
        if state:
            write_state(state_path, new_aspect)
        return

    max_scaled, messages = _scale_angle_files(view_dir, factor, reset_limit=False)
    for message in messages:
        print(f"FOV: {message}")
    write_state(state_path, new_aspect)
    limit = "?"
    if max_scaled is not None:
        limit = fmt_num(
            min(
                MAX_VIEW_ANGLE,
                max(DEFAULT_VIEW_LIMIT, float(math.ceil(max_scaled + 1.0))),
            )
        )
    print(
        f"FOV: hor+ factor {fmt_num(factor)}, "
        f"max view angle {fmt_num(max_scaled) if max_scaled is not None else '?'}, "
        f"limit {limit}"
    )


# ---------------------------------------------------------------------------
# Restore
# ---------------------------------------------------------------------------

def restore(game_dir: Path) -> None:
    config_dir = find_config_dir(game_dir)
    view_dir = find_view_dir(game_dir)
    restored = 0
    for directory in (config_dir, view_dir):
        if directory is None:
            continue
        for entry in sorted(directory.iterdir()):
            if not entry.is_file() or not entry.name.endswith(BACKUP_SUFFIX):
                continue
            original = entry.with_name(entry.name[: -len(BACKUP_SUFFIX)])
            shutil.copy2(entry, original)
            print(f"restored {original}")
            restored += 1
    if view_dir is not None:
        try:
            (view_dir / STATE_NAME).unlink()
        except OSError:
            pass
    if restored == 0:
        print("no .widescreen-orig backups found")
    else:
        print(f"restored {restored} file(s)")


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------

def parse_resolution(text: str) -> tuple[int, int]:
    match = re.match(r"^\s*(\d+)\s*[xX]\s*(\d+)\s*$", text)
    if not match:
        raise argparse.ArgumentTypeError(
            f"invalid resolution {text!r}; expected WxH, for example 1920x1080"
        )
    width, height = int(match.group(1)), int(match.group(2))
    if width <= 0 or height <= 0:
        raise argparse.ArgumentTypeError("resolution must be positive")
    return width, height


def infer_game_dir(file_path: Path) -> Path | None:
    parent = file_path.resolve().parent
    if parent.name.lower() == "config":
        return parent.parent
    return None


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Set widescreen resolution/aspect for Lock On: Flaming Cliffs."
    )
    parser.add_argument("file", nargs="?", help="graphics.cfg path (old interface)")
    parser.add_argument("width", nargs="?", help="width (old interface)")
    parser.add_argument("height", nargs="?", help="height (old interface)")
    parser.add_argument("--game", help="prepared game directory")
    parser.add_argument("--resolution", help="resolution WxH")
    parser.add_argument(
        "--aspect",
        default="auto",
        help="aspect override, or 'auto' to use the resolution",
    )
    parser.add_argument(
        "--fov",
        choices=("hor+", "off"),
        default=None,
        help="Hor+ field-of-view compensation (default: hor+ with --game)",
    )
    parser.add_argument(
        "--fov-reapply",
        action="store_true",
        help="treat the current snap views as stock 4:3 before scaling",
    )
    parser.add_argument(
        "--restore",
        action="store_true",
        help="restore .widescreen-orig backups and remove the FOV state",
    )
    args = parser.parse_args(argv)

    if args.game and args.file:
        parser.error("use either --game or a config file, not both")

    if args.restore:
        if not args.game:
            parser.error("--restore requires --game")
        restore(Path(args.game))
        return 0

    if not args.game and not args.file:
        parser.error("specify --game PATH or a config file")

    if args.game:
        game_dir = Path(args.game)
        config_files = find_config_files(game_dir)
        fov = args.fov or "hor+"
    else:
        config_file = Path(args.file)
        if not config_file.is_file():
            print(f"error: {config_file} not found", file=sys.stderr)
            return 1
        config_files = [config_file]
        game_dir = infer_game_dir(config_file)
        fov = args.fov

    preferred_text = read_latin1(config_files[0])
    old_resolution = current_resolution(preferred_text)
    old_aspect = current_aspect(preferred_text)

    resolution = None
    if args.resolution:
        try:
            resolution = parse_resolution(args.resolution)
        except argparse.ArgumentTypeError as exc:
            print(f"error: {exc}", file=sys.stderr)
            return 1
    elif args.width and args.height:
        try:
            width_value = int(args.width)
            height_value = int(args.height)
        except ValueError:
            print("error: width and height must be integers", file=sys.stderr)
            return 1
        if width_value <= 0 or height_value <= 0:
            print("error: width and height must be positive", file=sys.stderr)
            return 1
        resolution = (width_value, height_value)
    elif old_resolution:
        resolution = old_resolution

    if args.aspect and args.aspect.lower() != "auto":
        try:
            new_aspect = float(args.aspect)
        except ValueError:
            print(f"error: invalid aspect {args.aspect!r}", file=sys.stderr)
            return 1
        if not math.isfinite(new_aspect):
            print(f"error: invalid aspect {args.aspect!r}", file=sys.stderr)
            return 1
        if new_aspect <= 0:
            print("error: aspect must be positive", file=sys.stderr)
            return 1
    elif resolution:
        new_aspect = resolution[0] / resolution[1]
    elif old_aspect:
        new_aspect = old_aspect
    else:
        new_aspect = BASE_ASPECT

    width = resolution[0] if resolution else None
    height = resolution[1] if resolution else None

    for config_file in config_files:
        text = read_latin1(config_file) if config_file != config_files[0] else preferred_text
        new_text, warnings = edit_config_text(text, width, height, new_aspect)
        if new_text != text:
            backup_once(config_file)
            atomic_write(config_file, new_text.encode("latin-1"))
        for warning in warnings:
            print(f"warning: {config_file.name}: {warning}", file=sys.stderr)
        res = f"{width}x{height}" if width is not None else "unchanged"
        print(
            f"config: {config_file} "
            f"({res}, aspect {fmt_num(new_aspect)})"
        )

    if game_dir is not None and fov:
        apply_fov(game_dir, new_aspect, fov, args.fov_reapply)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
