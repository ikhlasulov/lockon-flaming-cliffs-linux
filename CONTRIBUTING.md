# Contributing

Thank you for helping improve the project.

## Scope

This repository is a Linux/Wine compatibility layer, not a game installer.
Keep the boundary intact: `install.sh` accepts a prepared game directory and
must not unpack discs, run the 1C setup, apply patches or copy No-CD files.

Do not add game binaries, patches, No-CD executables, Wine builds, DXVK
archives or links to game downloads to the repository.

## Before you start

- Read [docs/GAME-FILES.md](docs/GAME-FILES.md) for the expected game layout.
- Read [docs/TECHNICAL.md](docs/TECHNICAL.md) before changing a Wine fix.
- Keep the English and Russian READMEs in sync.

## Checks

Run the same checks as CI:

```bash
shellcheck install.sh run.sh uninstall.sh scripts/*.sh
bash -n install.sh run.sh uninstall.sh scripts/*.sh
python3 -m py_compile scripts/*.py
python3 -m unittest discover -s tests -v
```

A dry run against a real prepared game directory is also useful:

```bash
./install.sh --game /path/to/LockOn --dry-run
```

## Style

- Shell: `set -euo pipefail`, quoted variables, no silent `sudo`.
- Python: standard library only, no network access.
- Documentation: concise, no marketing language, no duplicated instructions.
- New files get an SPDX header: `GPL-3.0-or-later`.

## Pull requests

- Keep changes focused and explain the user-visible effect.
- Update `CHANGELOG.md` for user-visible changes.
- Do not commit build output, downloaded archives or local paths.
- If a downloaded dependency changes, update its pinned version and SHA-256
  in `install.sh`.

## Reporting bugs

Include the distribution, desktop environment, display server (Wayland or
X11), GPU driver, Wine version and the terminal output of `run.sh`.
