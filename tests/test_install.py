# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests for installer validation and the graphics editor.

The tests do not need the actual game files: they create a temporary
directory with the same required layout.
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
INSTALL = ROOT / "install.sh"
FIX_GRAPHICS = ROOT / "scripts" / "fix_graphics.py"


def make_game(root: Path) -> Path:
    game = root / "LockOn"
    (game / "Bazar").mkdir(parents=True)
    (game / "Config").mkdir(parents=True)
    (game / "LOCKON.EXE").write_bytes(b"MZ")
    (game / "1.12_readme.rtf").write_text("patch", encoding="utf-8")
    (game / "Config" / "graphics.cfg").write_bytes(
        b"DisplayMode = {\r\n"
        b"  resolution = {1024, 768};\r\n"
        b"  aspect = 1.3333;\r\n"
        b"};\r\n"
    )
    return game


class InstallValidationTest(unittest.TestCase):
    def run_install(self, *args: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            ["bash", str(INSTALL), *args],
            cwd=ROOT,
            text=True,
            capture_output=True,
            check=False,
        )

    def test_help(self) -> None:
        result = self.run_install("--help")
        self.assertEqual(result.returncode, 0)
        self.assertIn("--game PATH", result.stdout)

    def test_dry_run_accepts_prepared_directory(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            game = make_game(Path(tmp))
            dest = Path(tmp) / "dest"
            result = self.run_install(
                "--game", str(game), "--dest", str(dest), "--dry-run"
            )
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("LOCKON.EXE", result.stdout)
            self.assertIn("patch            yes", result.stdout)
            self.assertIn("Validation passed", result.stdout)
            self.assertFalse(dest.exists())

    def test_dry_run_rejects_unprepared_directory(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            result = self.run_install("--game", tmp, "--dry-run")
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("not a prepared Lock On directory", result.stderr)

    def test_missing_game_path(self) -> None:
        result = self.run_install("--game", "/nonexistent/lockon", "--dry-run")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("No such directory", result.stderr)

    def test_rejects_destination_inside_game(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            game = make_game(Path(tmp))
            result = self.run_install(
                "--game", str(game), "--dest", str(game / "install"), "--dry-run"
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("inside --game", result.stderr)


class GraphicsTest(unittest.TestCase):
    def test_resolution_is_changed_and_crlf_is_kept(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            config = Path(tmp) / "graphics.cfg"
            config.write_bytes(
                b"DisplayMode = {\r\n"
                b"  resolution = {1024, 768};\r\n"
                b"  aspect = 1.3333;\r\n"
                b"};\r\n"
                b"Simulation = {\r\n"
                b"  resolution = {1024, 768};\r\n"
                b"  aspect = 1.3333;\r\n"
                b"};\r\n"
            )
            result = subprocess.run(
                [sys.executable, str(FIX_GRAPHICS), str(config), "1920", "1080"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(result.returncode, 0, result.stderr)
            data = config.read_bytes()
            self.assertEqual(data.count(b"resolution = {1920, 1080};"), 2)
            self.assertGreater(data.count(b"\r\n"), 0)
            self.assertNotIn(b"\n", data.replace(b"\r\n", b""))

    def test_positional_interface_rejects_non_positive_size(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            config = Path(tmp) / "graphics.cfg"
            original = (
                b"DisplayMode = {\r\n"
                b"  resolution = {1024, 768};\r\n"
                b"  aspect = 1.3333;\r\n"
                b"};\r\n"
            )
            config.write_bytes(original)
            result = subprocess.run(
                [sys.executable, str(FIX_GRAPHICS), str(config), "1920", "0"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertNotIn("Traceback", result.stderr)
            self.assertEqual(config.read_bytes(), original)


FULL_CONFIG = (
    b"DisplayMode\r\n"
    b"{\r\n"
    b"    resolution = {1024, 768};\r\n"
    b"    bpp = 32;\r\n"
    b"    fullscreen = 1;\r\n"
    b"    aspect = 1.333333373;\r\n"
    b"    Interface\r\n"
    b"    {\r\n"
    b"        resolution = {1024, 768};\r\n"
    b"        bpp = 32;\r\n"
    b"        fullscreen = 1;\r\n"
    b"    }\r\n"
    b"    Simulation\r\n"
    b"    {\r\n"
    b"        resolution = {1024, 768};\r\n"
    b"        bpp = 32;\r\n"
    b"        fullscreen = 1;\r\n"
    b"        aspect = 1.333333373;\r\n"
    b"    }\r\n"
    b"    AVI\r\n"
    b"    {\r\n"
    b"        resolution = {640, 480};\r\n"
    b"        fullscreen = 0;\r\n"
    b"        aspect = 1.3333;\r\n"
    b"    }\r\n"
    b"}\r\n"
)

LOWER_CONFIG = (
    b"DisplayMode\r\n"
    b"{\r\n"
    b"    resolution = {800, 600};\r\n"
    b"    aspect = 1.3333;\r\n"
    b"    Interface\r\n"
    b"    {\r\n"
    b"        resolution = {800, 600};\r\n"
    b"    }\r\n"
    b"    Simulation\r\n"
    b"    {\r\n"
    b"        resolution = {800, 600};\r\n"
    b"        aspect = 1.3333;\r\n"
    b"    }\r\n"
    b"    AVI\r\n"
    b"    {\r\n"
    b"        resolution = {640, 480};\r\n"
    b"        aspect = 1.3333;\r\n"
    b"    }\r\n"
    b"}\r\n"
)

SNAP_VIEWS = (
    b'Snap = {}\r\n'
    b'Snap[1][1] = {}\r\n'
    b'Snap[1][1]["viewAngle"] = 60\r\n'
    b'Snap[1][2] = {}\r\n'
    b'Snap[1][2]["viewAngle"] = 90\r\n'
)

VIEW_LUA = (
    b"ExternalViewAngleDefault = 60.0\r\n"
    b"CameraViewAngleLimits = {}\r\n"
    b"CameraViewAngleLimits[PlaneIndex.iSu_27] = {20.0, 120.0}\r\n"
)


def make_widescreen_game(root: Path) -> Path:
    game = root / "LockOn"
    (game / "Bazar").mkdir(parents=True)
    (game / "Config" / "View").mkdir(parents=True)
    (game / "LOCKON.EXE").write_bytes(b"MZ")
    (game / "Config" / "Graphics.cfg").write_bytes(FULL_CONFIG)
    (game / "Config" / "graphics.cfg").write_bytes(LOWER_CONFIG)
    (game / "Config" / "View" / "View.lua").write_bytes(VIEW_LUA)
    (game / "Config" / "View" / "SnapViews.lua").write_bytes(SNAP_VIEWS)
    (game / "Config" / "View" / "SnapViewsDefault.lua").write_bytes(SNAP_VIEWS)
    return game


class WidescreenTest(unittest.TestCase):
    def run_script(self, *args: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [sys.executable, str(FIX_GRAPHICS), *args],
            text=True,
            capture_output=True,
            check=False,
        )

    def test_aspect_in_all_display_blocks_and_avi_untouched(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            game = make_widescreen_game(Path(tmp))
            result = self.run_script(
                "--game", str(game), "--resolution", "1920x1080", "--fov", "hor+"
            )
            self.assertEqual(result.returncode, 0, result.stderr)

            data = (game / "Config" / "Graphics.cfg").read_bytes()
            self.assertEqual(data.count(b"resolution = {1920, 1080};"), 3)
            self.assertEqual(data.count(b"aspect = 1.777777778;"), 3)
            # AVI keeps its recording resolution and 4:3 aspect.
            self.assertIn(b"resolution = {640, 480};", data)
            self.assertIn(b"aspect = 1.3333;", data)
            self.assertIn(b"\r\n", data)

            lower = (game / "Config" / "graphics.cfg").read_bytes()
            self.assertEqual(lower.count(b"resolution = {1920, 1080};"), 3)
            self.assertEqual(lower.count(b"aspect = 1.777777778;"), 3)
            self.assertIn(b"resolution = {640, 480};", lower)
            self.assertIn(b"aspect = 1.3333;", lower)

    def test_block_name_with_equals_on_its_own_line_is_updated(self) -> None:
        config = (
            b"DisplayMode =\r\n"
            b"{\r\n"
            b"    resolution = {1024, 768};\r\n"
            b"    aspect = 1.3333;\r\n"
            b"    Interface =\r\n"
            b"    {\r\n"
            b"        resolution = {1024, 768};\r\n"
            b"    }\r\n"
            b"    Simulation =\r\n"
            b"    {\r\n"
            b"        resolution = {1024, 768};\r\n"
            b"        aspect = 1.3333;\r\n"
            b"    }\r\n"
            b"    AVI\r\n"
            b"    {\r\n"
            b"        resolution = {640, 480};\r\n"
            b"        aspect = 1.3333;\r\n"
            b"    }\r\n"
            b"}\r\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            game = make_widescreen_game(Path(tmp))
            (game / "Config" / "Graphics.cfg").write_bytes(config)
            (game / "Config" / "graphics.cfg").unlink()
            result = self.run_script(
                "--game", str(game), "--resolution", "1920x1080", "--fov", "off"
            )
            self.assertEqual(result.returncode, 0, result.stderr)
            data = (game / "Config" / "Graphics.cfg").read_bytes()
            self.assertEqual(data.count(b"resolution = {1920, 1080};"), 3)
            self.assertEqual(data.count(b"aspect = 1.777777778;"), 3)
            self.assertIn(b"resolution = {640, 480};", data)
            self.assertIn(b"aspect = 1.3333;", data)

    def test_hor_plus_scales_views_and_is_idempotent(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            game = make_widescreen_game(Path(tmp))
            args = (
                "--game",
                str(game),
                "--resolution",
                "1920x1080",
                "--fov",
                "hor+",
            )
            result = self.run_script(*args)
            self.assertEqual(result.returncode, 0, result.stderr)

            snap = (game / "Config" / "View" / "SnapViews.lua").read_text(
                encoding="latin-1"
            )
            self.assertIn('"viewAngle"] = 80', snap)
            self.assertIn('"viewAngle"] = 120', snap)
            view = (game / "Config" / "View" / "View.lua").read_text(
                encoding="latin-1"
            )
            self.assertIn("ExternalViewAngleDefault = 80", view)
            self.assertIn("{20.0, 121}", view)

            files = [
                game / "Config" / "Graphics.cfg",
                game / "Config" / "graphics.cfg",
                game / "Config" / "View" / "View.lua",
                game / "Config" / "View" / "SnapViews.lua",
                game / "Config" / "View" / "SnapViewsDefault.lua",
            ]
            before = [p.read_bytes() for p in files]
            result = self.run_script(*args)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(before, [p.read_bytes() for p in files])

    def test_legacy_cli_does_not_revert_fov(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            game = make_widescreen_game(Path(tmp))
            result = self.run_script(
                "--game", str(game), "--resolution", "1920x1080", "--fov", "hor+"
            )
            self.assertEqual(result.returncode, 0, result.stderr)
            snap = game / "Config" / "View" / "SnapViews.lua"
            view = game / "Config" / "View" / "View.lua"
            state = game / "Config" / "View" / ".widescreen.json"
            before = (snap.read_bytes(), view.read_bytes(), state.exists())
            result = self.run_script(
                str(game / "Config" / "Graphics.cfg"), "1920", "1080"
            )
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(
                before, (snap.read_bytes(), view.read_bytes(), state.exists())
            )

    def test_invalid_resolution_option_is_reported_without_traceback(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            game = make_widescreen_game(Path(tmp))
            original = (game / "Config" / "Graphics.cfg").read_bytes()
            result = self.run_script(
                "--game", str(game), "--resolution", "bogus", "--fov", "off"
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertNotIn("Traceback", result.stderr)
            self.assertIn("invalid resolution", result.stderr)
            self.assertEqual(
                (game / "Config" / "Graphics.cfg").read_bytes(), original
            )

    def test_invalid_aspect_option_is_reported_without_traceback(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            game = make_widescreen_game(Path(tmp))
            original = (game / "Config" / "Graphics.cfg").read_bytes()
            for aspect in ("nan", "inf"):
                result = self.run_script(
                    "--game", str(game), "--resolution", "1920x1080",
                    "--aspect", aspect, "--fov", "off",
                )
                self.assertNotEqual(result.returncode, 0)
                self.assertNotIn("Traceback", result.stderr)
                self.assertIn("invalid aspect", result.stderr)
                self.assertEqual(
                    (game / "Config" / "Graphics.cfg").read_bytes(), original
                )

    def test_restore_returns_original_bytes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            game = make_widescreen_game(Path(tmp))
            originals = {
                p.relative_to(game): p.read_bytes()
                for p in [
                    game / "Config" / "Graphics.cfg",
                    game / "Config" / "graphics.cfg",
                    game / "Config" / "View" / "View.lua",
                    game / "Config" / "View" / "SnapViews.lua",
                    game / "Config" / "View" / "SnapViewsDefault.lua",
                ]
            }
            result = self.run_script(
                "--game", str(game), "--resolution", "1920x1080", "--fov", "hor+"
            )
            self.assertEqual(result.returncode, 0, result.stderr)
            result = self.run_script("--game", str(game), "--restore")
            self.assertEqual(result.returncode, 0, result.stderr)
            for relative, data in originals.items():
                self.assertEqual((game / relative).read_bytes(), data, str(relative))
            self.assertFalse((game / "Config" / "View" / ".widescreen.json").exists())


if __name__ == "__main__":
    unittest.main()
