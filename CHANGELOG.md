# Changelog

All notable changes to this project are documented here. The format is based
on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project
uses [Semantic Versioning](https://semver.org/).

## [0.1.4] - 2027-01-01

### Fixed

- `scripts/fix_graphics.py` rejects non-finite `--aspect` values such as
  `nan` and `inf` instead of writing them into `Config/Graphics.cfg`.

## [0.1.3] - 2026-12-28

### Fixed

- `scripts/fix_graphics.py` reports an invalid `--resolution` value with an
  error message instead of raising a traceback.

## [0.1.2] - 2026-12-25

### Fixed

- `scripts/fix_graphics.py` no longer reverts Hor+ view angles when the
  legacy positional config interface is used without `--fov`.

## [0.1.1] - 2026-12-22

### Fixed

- `scripts/fix_graphics.py` rejects non-positive width and height in the
  legacy positional interface instead of failing with a traceback.

## [1.0.0] - 2026-12-03

### Added

- English and Russian READMEs.
- `--game PATH` mode: the installer now accepts a prepared Lock On directory.
- `--dry-run`, `--force`, `--no-shortcut` and `--install-deps` options.
- Pinned Wine, DXVK and winetricks versions with SHA-256 checks.
- English and Russian game-file documentation.
- Shell, Python and dry-run tests in GitHub Actions.
- `CONTRIBUTING.md`, `SECURITY.md`, `THIRD_PARTY.md` and `AGENTS.md`.
- SPDX headers in the scripts.

### Changed

- The installer is now a Linux/Wine adapter. It no longer unpacks 1C CD
  archives, applies the 1.12b patch or copies a No-CD; the game directory
  must be prepared beforehand.
- The launcher detects the Russian locale and falls back with a warning when
  it is missing.
- The desktop entry uses XDG directories and a generic fallback icon.
- The uninstaller supports `--dest`, `--purge`, `--yes` and `--help`.
- Technical documentation was condensed and translated to English.

### Removed

- `scripts/extract_game.py` and the CD-image extraction logic.
- `scripts/fix_case.py` and `scripts/case-links.txt`; legacy symlinks are
  removed directly by the installer.
- The unused disc photo from the README and repository.
- Marketing-style descriptions from the README.

### Fixed

- Automatic `sudo` package installation is no longer performed without
  `--install-deps`.
- winetricks is no longer downloaded from the mutable `master` branch.
- The launcher no longer fails when `python3` is missing while detecting the
  refresh rate.
- The project logo was resized to 512×512 to reduce the repository size.
