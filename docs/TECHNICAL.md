# Technical notes

This document explains the Linux-specific fixes applied by `install.sh`.
It assumes that the game directory is already installed and patched as
described in [GAME-FILES.md](GAME-FILES.md).

## 1. Mission loading crashes in `msxml3`

**Symptom.** The menu works, but a mission crashes with an unhandled C++
exception (`0xe06d7363`).

**Cause.** The game reads `ME/MEInit.xml` and `PilotLogBook/Countries.xml`
through the COM object `DOMDocument` (CLSID
`{2933BF90-7B36-11D2-B20E-00C04F983E60}`). Wine's `msxml3` implementation
misparses these files and leaves the object tables empty, so the mission
loader throws.

**Fix.** Register the game's own `MSXML.DLL` and point the CLSID at it:

```text
C:\Games\LockOn\MSXML.DLL
```

The installer also registers the older `{CFC399AF-...}` CLSID, registers
`MOM.dll`, and sets the `msxml=native` DLL override.

**Verification.** The log no longer contains `err:msxml:doparse`, and missions
load.

## 2. Black screen when looking at the sun, broken effects

**Symptom.** The screen turns black at certain camera angles; clouds, flares
and smoke look wrong.

**Cause.** Effects are described by `.X` files parsed through `d3dxof.dll`.
Wine's parser is incomplete and reports references to unknown objects, so the
sun sprite is drawn black and other effects are malformed.

**Fix.** Install the native `d3dxof.dll` from DirectX 9 through winetricks and
set the native override. The installer does this automatically.

**Verification.** No `d3dxof_parsing` errors, and the sun renders correctly.

## 3. Case-sensitive paths and missing ground textures

**Symptom.** Textures and models disappear after a while; the log reports
`not found` for files that exist.

**Cause.** Windows paths are case-insensitive. The game requests
`Bazar\Terrain\Surface\...`, while some archives contain `surface`, `Vpp` or
`world`. On Linux these are different paths.

**Fix.** Wine resolves paths case-insensitively, and the `fs_cache` layer
caches directory listings and VFAT 8.3 names. No symlinks are created.

**Verification.** The game loads the map without `not found` errors for
`Bazar/Terrain/*`, and the game directory contains no compatibility symlinks.

See [PERFORMANCE.md](PERFORMANCE.md) for the cache design and measurements.

## 4. `??` instead of Russian text

**Symptom.** Russian text is replaced by question marks.

**Cause.** The game uses code page 1251, while Wine defaults to 1252 when the
locale is not Russian.

**Fix.** The launcher exports `LANG=ru_RU.UTF-8` and `LC_ALL=ru_RU.UTF-8`
when the locale is available. The installer also sets the Windows locale and
code page in the prefix.

**Verification.** Menus and briefings show Cyrillic text.

## 5. Clicks miss buttons in fullscreen

**Symptom.** The game is fullscreen, but button clicks land elsewhere.

**Cause.** The game renders at one resolution while the window or swapchain
uses another, so mouse coordinates are scaled incorrectly.

**Fix.** The installer sets `Config/graphics.cfg` to the native display mode.
By default the game runs directly, without a Wine virtual desktop. If clicks
are still offset on a particular system, enable the virtual desktop:

```bash
LOCKON_VIRTUAL_DESKTOP=1 ~/Games/LockOn/run.sh
```

`Config/graphics.cfg` must keep CRLF line endings. With LF the game prints
`ParseConfig: Can't load Config\Graphics.cfg` and aborts.
`scripts/fix_graphics.py` edits the file as bytes and preserves CRLF.

## 6. Stutters, artifacts and Wine version

**Symptom.** High FPS but visible stutter, flickering textures or renderer
crashes.

**Cause.** The game is sensitive to the Wine build. Wine 11 (TkG) produced
artifacts, and Wine 10 builds crashed in `DXRenderer.dll`.

**Fix.** The project pins Wine 9.21 staging (Kron4ek, wow64) and DXVK 2.7.1.
Launch the game through `run.sh`; do not mix it with a system Wine prefix.

**Verification.** The DXVK log shows the expected device and no renderer
crashes.

## 7. MSVC6 exception errors

**Symptom.** "Runtime Error! abnormal program termination" or
`Exception frame is not in stack limits`.

**Cause.** The game was built with MSVC6 and expects its native runtime. Wine's
`msvcp60` combined with the built-in `msvcrt` breaks C++ exception unwinding.

**Fix.** The installer runs winetricks `vcrun6`, which puts native
`msvcrt`, `msvcp60` and `msvcirt` into the prefix.

## 8. `not found` for optional assets

Some textures and effects (`samara-*.bmp`, `Ground1.x`,
`smokeBigRocket.cfg`, etc.) are not present in the 1C archives. The engine
falls back to alternatives; these messages are not a bug.

## 9. Moving an installation

The Wine prefix contains relative symlinks to the files in `lib/wine` and
`lib/dxvk`. Moving the prefix to a different installation breaks them.

Reinstall instead of copying a prefix:

```bash
./install.sh --game /path/to/LockOn --dest ~/Games/LockOn
```

The installer is idempotent and keeps an existing game directory unless
`--force` is used.

## 10. Frame rate and GPU load

**Symptom.** The menu renders 500–600 FPS and the GPU stays at 100%.

**Cause.** The game does not limit the frame rate, and DXVK's tear-free mode
renders as fast as possible.

**Fix.** `run.sh` sets `d3d9.maxFrameRate` to twice the monitor refresh rate
and disables vsync for that limit. `DXVK_FRAME_RATE` does not work for this
Direct3D 8 path.

```bash
LOCKON_FPS=60 LOCKON_VSYNC=1 ~/Games/LockOn/run.sh
LOCKON_FPS=0 ~/Games/LockOn/run.sh
```

This reduces GPU load in menus but does not remove the first-load stutter when
the game streams new mission assets.

## Known limitations

- The first mission load is slower than later loads; new models and textures
  are still loaded synchronously.
- Multiplayer has not been tested.
- `LOCKON_D3D8=wined3d` can make loading smoother, but the average frame rate
  is lower.
- The game expects the Russian locale for correct text; systems without
  `ru_RU.UTF-8` may show garbled text.
