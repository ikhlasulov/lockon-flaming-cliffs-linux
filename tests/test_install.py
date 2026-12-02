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


if __name__ == "__main__":
    unittest.main()
