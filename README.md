<p align="center">
  <img src="assets/logo.png" alt="Lock On: Flaming Cliffs" width="160"/>
</p>

<h1 align="center">Lock On: Flaming Cliffs on Linux</h1>

<p align="center">
  A reproducible Wine 9.21 + DXVK environment for<br>
  <strong>Lock On: Горячие скалы 1.1</strong> (1C, 2005).
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPLv3-blue.svg" alt="License: GPL v3"/></a>
  <a href="https://www.winehq.org/"><img src="https://img.shields.io/badge/Wine-9.21-8B1A1A?logo=wine" alt="Wine 9.21"/></a>
  <a href="https://github.com/doitsujin/dxvk"><img src="https://img.shields.io/badge/DXVK-2.7.1-1f425f" alt="DXVK 2.7.1"/></a>
  <a href="https://www.linux.org/"><img src="https://img.shields.io/badge/Platform-Linux-FCC624?logo=linux&amp;logoColor=black" alt="Linux"/></a>
</p>

<p align="center">
  <a href="README.md">English</a> · <a href="README.ru.md">Русский</a>
</p>

## Overview

This project is a **Linux compatibility layer**, not a game installer. It
takes an already prepared Lock On: Горячие скалы directory and creates a
self-contained Wine environment around it: a private Wine build, DXVK, the
required native Windows components, the correct locale and display settings,
a file-operation cache, and a desktop entry.

The game itself is not included. You need a directory that already contains
Lock On: Горячие скалы 1.1 (1C), the official **1.12b** patch and a working
**No-CD**. Preparing that directory is a one-time manual step; the installer
deliberately does not unpack discs, run the 1C setup, apply the patch or copy
a No-CD.

## Game files

The repository contains no game data, patches or No-CD executables.

A prepared directory looks like this:

```text
LockOn/
├── LOCKON.EXE
├── Bazar/
├── Config/
│   └── Graphics.cfg
├── 1.12_readme.rtf      # marker of the official 1.12b patch
└── ...
```

To prepare it, install the game once in Windows or under Wine, apply the
official 1.12b patch, and copy a No-CD that matches that patch. The installer
only reads this directory; it does not modify the source.

The tested configuration is the Russian 2-CD release from 1C with patch
1.12b. Only this layout is validated; the installer does not try to detect
other editions.

The game is out of print. Original disc images are preserved by community
archives; this repository does not host or link to them. Use the files you
consider appropriate in your jurisdiction.

## Requirements

- Linux x86_64 with a Vulkan-capable GPU driver (RADV, NVIDIA or Intel).
- `curl`, `tar`, `python3` and `cabextract`.
- About 4 GB of free space (game, Wine, prefix).
- The `ru_RU.UTF-8` locale for Russian text. The launcher warns and falls back
  if it is missing.

```bash
# Fedora / AlmaLinux
sudo dnf install -y curl tar python3 cabextract glibc-langpack-ru

# Debian / Ubuntu
sudo apt install -y curl tar python3 cabextract locales

# Arch
sudo pacman -S --needed curl tar python cabextract
```

Tested on AlmaLinux 10 with KDE Plasma on Wayland and an AMD RADV GPU.

## Installation

```bash
git clone https://github.com/ikhlasulov/lockon-flaming-cliffs-linux.git
cd lockon-flaming-cliffs-linux
./install.sh --game /path/to/prepared/LockOn
```

If `--game` is omitted, the installer asks for the path. The default
installation directory is `~/Games/LockOn`.

```bash
# Validate the game directory and print the plan without changing anything
./install.sh --game /path/to/LockOn --dry-run

# Choose another installation directory
./install.sh --game /path/to/LockOn --dest ~/Games/LockOn

# Replace an already copied game directory
./install.sh --game /path/to/LockOn --force

# Do not create the desktop entry
./install.sh --game /path/to/LockOn --no-shortcut
```

The installer checks that the directory contains `LOCKON.EXE`, `Bazar/` and
`Config/Graphics.cfg` (or its lowercase variant). If the `1.12_readme.rtf`
marker is missing, it warns that the official 1.12b patch was not detected.

### What the installer does

1. Downloads a pinned Wine 9.21 staging build (Kron4ek, wow64) and DXVK 2.7.1,
   verifying their SHA-256 checksums.
2. Creates a Windows XP Wine prefix and installs DXVK into it.
3. Copies the prepared game directory into the prefix.
4. Installs the native MSVC6 runtime and `d3dxof.dll` from DirectX 9 through
   a pinned winetricks release.
5. Registers the game's native `MSXML.DLL` and `MOM.dll`.
6. Sets the native display resolution and the DXVK frame limit.
7. Builds `fs_cache.so` from source when a C compiler is available, otherwise
   uses the prebuilt library.
8. Creates the desktop entry and the `~/.local/bin/lockon-flaming-cliffs`
   command.

```text
~/Games/LockOn/
├── lib/wine/          Wine 9.21 staging (Kron4ek, wow64)
├── lib/dxvk/          DXVK 2.7.1
├── prefix/            Wine prefix (Windows XP)
│   └── drive_c/Games/LockOn/   the game
├── run.sh             launcher
└── icon.png
```

## Running

Launch **Lock On: Горячие скалы** from the application menu, run
`~/.local/bin/lockon-flaming-cliffs`, or use the launcher directly:

```bash
~/Games/LockOn/run.sh
```

### Configuration

| Variable | Default | Meaning |
|---|---|---|
| `LOCKON_RESOLUTION` | native display mode | `1600x900`, `1920x1080`, … |
| `LOCKON_ASPECT` | `auto` | display aspect; `auto` derives it from the resolution |
| `LOCKON_FOV` | `hor+` | widescreen FOV compensation; `off` keeps the stock 4:3 angles |
| `LOCKON_FPS` | `2 × refresh rate` | frame limit; `0` disables it |
| `LOCKON_VSYNC` | automatic | `1` or `0` |
| `LOCKON_VIRTUAL_DESKTOP` | off | `1` enables a Wine virtual desktop |
| `LOCKON_D3D8` | `dxvk` | `wined3d` uses Wine's Direct3D 8 |
| `LOCKON_NO_FSCACHE` | off | `1` disables the file-operation cache |
| `LOCKON_LOCALE` | `ru_RU.UTF-8` | launcher locale |
| `LOCKON_FSCACHE_DEBUG` | off | `1` prints cache statistics on exit |

Example:

```bash
LOCKON_RESOLUTION=1600x900 LOCKON_FPS=60 ~/Games/LockOn/run.sh
```

Lock On supports widescreen natively through the `aspect` field in
`Config/Graphics.cfg`. The launcher sets it for `DisplayMode`, `Interface`
and `Simulation` on every start and, by default, applies Hor+ compensation:
the horizontal field of view grows while the vertical field of view stays the
same. Set `LOCKON_FOV=off` to keep the stock 4:3 view angles, or use a custom
`LOCKON_ASPECT` for an unusual monitor. The separate `AVI` block stays 4:3
for movie recording.

## What this project fixes

| Problem | Solution |
|---|---|
| Mission loading crashes in `msxml3` | register the game's native `MSXML.DLL` |
| Black screen when looking at the sun, broken effects | native `d3dxof.dll` from DirectX 9 |
| Missing ground textures, slow directory lookups | Wine's case handling plus the `fs_cache` LD_PRELOAD layer |
| `??` instead of Russian text | Russian locale and code page 1251 |
| Clicks miss buttons in fullscreen | native resolution, no virtual desktop by default |
| Stretched 3D view on 16:9/16:10 | correct `Simulation`/`Interface` aspect and Hor+ FOV |
| 500+ FPS in menus, GPU at 100% | DXVK frame limit at twice the refresh rate |
| MSVC6 exception errors | native MSVC6 runtime through winetricks |

A detailed symptom → cause → fix report is in
[docs/TECHNICAL.md](docs/TECHNICAL.md). Performance measurements are in
[docs/PERFORMANCE.md](docs/PERFORMANCE.md).

## Troubleshooting

Start with [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md). If the game
does not start, run the launcher from a terminal and include the output in a
bug report.

## Uninstallation

```bash
./uninstall.sh                          # remove the desktop entry and command
./uninstall.sh --purge                  # also delete ~/Games/LockOn
./uninstall.sh --dest ~/Games/LockOn --purge --yes
```

## Project structure

```text
install.sh                 Wine environment installer
run.sh                     game launcher
uninstall.sh               shortcut and installation removal
scripts/fix_graphics.py    resolution/aspect/Hor+ editor that preserves CRLF
scripts/fs_cache.c         LD_PRELOAD file-operation cache (source)
scripts/fs_cache.so        prebuilt x86_64 fallback
scripts/build_fs_cache.sh  builds fs_cache.so
scripts/make_shortcut.sh   desktop entry and ~/.local/bin wrapper
docs/TECHNICAL.md          detailed Linux fixes
docs/PERFORMANCE.md        fs_cache measurements and limits
docs/TROUBLESHOOTING.md    user-facing troubleshooting
docs/GAME-FILES.md         prepared game directory and legal notes
docs/README-LINUX.txt      short note copied into the game directory
assets/logo.png            project logo
tests/                     validation and launcher tests
mods/widescreen/           standalone widescreen patcher and manual notes
```

## Credits

- **Wine 9.21** — [Kron4ek/Wine-Builds](https://github.com/Kron4ek/Wine-Builds);
- **DXVK** — [doitsujin/dxvk](https://github.com/doitsujin/dxvk);
- **winetricks** — [Winetricks](https://github.com/Winetricks/winetricks);
- **Lock On: Flaming Cliffs** — Eagle Dynamics and 1C. The game, its patches
  and No-CD fixes are not distributed here.

The installer downloads Wine, DXVK and winetricks from their official
releases. Microsoft redistributable components are installed into the local
Wine prefix by winetricks.

> This is an independent project. It is not affiliated with, endorsed by or
> supported by Eagle Dynamics, 1C or Ubisoft.

## License

Copyright (C) 2026 Ikhlasulov.

The scripts and documentation are free software under the **GNU General
Public License, version 3 or later**. See [LICENSE](LICENSE) for the full
text. Third-party components are described in [THIRD_PARTY.md](THIRD_PARTY.md).

## Author

**Ikhlasulov** — [github.com/ikhlasulov](https://github.com/ikhlasulov)

Contributions and bug reports are welcome; see [CONTRIBUTING.md](CONTRIBUTING.md).
