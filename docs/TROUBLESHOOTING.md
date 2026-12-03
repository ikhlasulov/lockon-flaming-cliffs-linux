# Troubleshooting

## The installer says the directory is not a prepared game directory

`--game` must point to the folder that directly contains `LOCKON.EXE`,
`Bazar/` and `Config/Graphics.cfg` (or its lowercase variant). Do not point it at a disc image, an
installer or a parent folder.

## The installer warns that patch 1.12b was not detected

The `1.12_readme.rtf` marker is missing. The installer continues, but the
project is tested with the official 1.12b patch. Apply the patch and rerun
the installer if the game behaves unexpectedly.

## The game does not start

Run the launcher from a terminal and read the output:

```bash
~/Games/LockOn/run.sh
```

Check that the game is in place:

```bash
ls ~/Games/LockOn/prefix/drive_c/Games/LockOn/LOCKON.EXE
```

Stop leftover Wine processes from a previous run:

```bash
pkill -f 'lib/wine/bin/wine' || true
```

## Black screen when looking at the sun, broken effects

The native `d3dxof` component is missing. Re-run the installer, or install it
manually:

```bash
export WINEPREFIX=~/Games/LockOn/prefix
PATH=~/Games/LockOn/lib/wine/bin:$PATH \
  ~/Games/LockOn/lib/winetricks -q d3dxof
```

## Mission loading crashes, the log mentions `no class object {2933bf90-...}`

The MSXML registration was lost, for example after a prefix update. Repeat it:

```bash
export WINEPREFIX=~/Games/LockOn/prefix
cd ~/Games/LockOn/prefix/drive_c/Games/LockOn
~/Games/LockOn/lib/wine/bin/wine regsvr32 /s MSXML.DLL
~/Games/LockOn/lib/wine/bin/wine reg add \
  'HKLM\Software\Classes\CLSID\{2933BF90-7B36-11D2-B20E-00C04F983E60}\InprocServer32' \
  /ve /d 'C:\Games\LockOn\MSXML.DLL' /f
```

## Russian text shows as `??`

Launch the game through `run.sh`; it sets the Russian locale. If the locale
is missing, install it:

```bash
# Fedora / AlmaLinux
sudo dnf install glibc-langpack-ru

# Debian / Ubuntu
sudo apt install locales
sudo locale-gen ru_RU.UTF-8
```

You can force another locale with `LOCKON_LOCALE`.

## Clicks miss buttons

By default the game runs without a Wine virtual desktop. If clicks are still
offset, enable it:

```bash
LOCKON_VIRTUAL_DESKTOP=1 ~/Games/LockOn/run.sh
```

`Config/Graphics.cfg` must keep CRLF line endings. The launcher rewrites it
with the correct line endings on every start.

## Ground or models disappear, the log says `not found`

The `fs_cache` layer handles case-insensitive paths and directory lookups.
Check that it is installed:

```bash
ls -l ~/Games/LockOn/lib/fs_cache.so
grep -n fs_cache ~/Games/LockOn/run.sh
```

If the file is missing, re-run the installer. For diagnosis, disable the
cache temporarily:

```bash
LOCKON_NO_FSCACHE=1 ~/Games/LockOn/run.sh
```

## Loading is slow or stutters

Check that the launcher uses the private Wine build, not a system Wine. The
tested combination is Wine 9.21 and DXVK 2.7.1. More information and
measurements are in [PERFORMANCE.md](PERFORMANCE.md).

## The menu runs at 500+ FPS and the GPU is at 100%

`run.sh` limits the frame rate to twice the monitor refresh rate through
`d3d9.maxFrameRate`. Set it manually if needed:

```bash
LOCKON_FPS=60 LOCKON_VSYNC=1 ~/Games/LockOn/run.sh   # 60 FPS with vsync
LOCKON_FPS=120 ~/Games/LockOn/run.sh                 # 120 FPS without vsync
LOCKON_FPS=0 ~/Games/LockOn/run.sh                   # no limit
```

## The 3D view is stretched on a 16:9 or 16:10 monitor

The launcher sets the aspect on every start. Check that the `Simulation`
block in `Config/Graphics.cfg` has the same aspect as the resolution:

```bash
grep -n 'aspect' ~/Games/LockOn/prefix/drive_c/Games/LockOn/Config/Graphics.cfg
```

At 1920x1200 it should be `1.6` in `DisplayMode`, `Interface` and
`Simulation`; `AVI` stays `1.3333`. If the file contains a stale lowercase
`Config/graphics.cfg`, the editor updates both variants.

If the view is geometrically correct but too narrow or too wide, choose the
FOV mode:

```bash
LOCKON_FOV=off ~/Games/LockOn/run.sh    # stock 4:3 angles
LOCKON_FOV=hor+ ~/Games/LockOn/run.sh   # preserve vertical FOV (default)
```

For a custom monitor aspect:

```bash
LOCKON_ASPECT=2.3889 ~/Games/LockOn/run.sh   # 21:9
```

To return to the original files:

```bash
python3 ~/Games/LockOn/lib/fix_graphics.py \
    --game ~/Games/LockOn/prefix/drive_c/Games/LockOn --restore
```

## I want a different resolution

```bash
LOCKON_RESOLUTION=1600x900 ~/Games/LockOn/run.sh
```

The launcher updates `Config/Graphics.cfg` and the virtual desktop size.
The aspect is derived from the resolution unless `LOCKON_ASPECT` is set.
