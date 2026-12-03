# Project guide for AI agents

This file documents the project invariants for future coding agents.

## What the project is

A Linux/Wine compatibility layer for Lock On: Горячие скалы 1.1 (1C, 2005).
The repository contains scripts and documentation only. It does not contain
the game, its 1.12b patch, No-CD executables, Wine, DXVK or Microsoft
redistributables.

## Invariants

- `install.sh --game PATH` accepts a prepared game directory. It must not
  unpack discs, run the 1C setup, apply patches or copy No-CD files.
- The game directory must contain `LOCKON.EXE`, `Bazar/` and
  `Config/Graphics.cfg` (the lowercase variant is accepted). Validate the
  directory before changing anything.
- `--dry-run` must not create directories, download files or modify the
  prefix.
- Never run `sudo` unless the user passed `--install-deps`.
- Keep Wine, DXVK and winetricks versions and SHA-256 checks pinned in
  `install.sh`.
- Keep `Config/Graphics.cfg` CRLF-aware; `scripts/fix_graphics.py` edits it
  as bytes. The engine opens the capital `G` spelling; handle a stale
  lowercase `Config/graphics.cfg` as well.
- The widescreen fix must update `aspect` in `DisplayMode`, `Interface` and
  `Simulation`, and must not change `AVI`. `Simulation` controls the 3D view.
- Hor+ state lives in `Config/View/.widescreen.json`; backups use
  `.widescreen-orig`. Repeated launcher runs must not double-scale the view
  angles.
- Do not add game files or links to game downloads.
- Keep `README.md` and `README.ru.md` in sync.
- Documentation style: concise, factual, no marketing language.

## Checks

```bash
shellcheck install.sh run.sh uninstall.sh scripts/*.sh
bash -n install.sh run.sh uninstall.sh scripts/*.sh
python3 -m py_compile scripts/*.py
python3 -m unittest discover -s tests -v
./install.sh --help
```

A dry run against a real prepared game directory:

```bash
./install.sh --game /path/to/LockOn --dry-run
```

## Layout

- `install.sh` — Wine environment installer.
- `run.sh` — launcher and runtime configuration.
- `uninstall.sh` — desktop entry and installation removal.
- `scripts/` — widescreen graphics editor, `fs_cache` source/build, shortcut helper.
- `mods/widescreen/` — standalone widescreen notes and wrapper.
- `docs/` — technical notes, performance, troubleshooting, game files.
- `tests/` — validation, dry-run and widescreen tests; no game files required.

## Commits

Use conventional commit subjects, for example:

```text
feat(installer): accept a prepared game directory
docs: rewrite README in English and Russian
test: cover installer validation
```
