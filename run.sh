#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Launch Lock On: Flaming Cliffs 1.1 through the private Wine build.
# The game directory must already be prepared by install.sh.
set -e

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GAME="$HERE/prefix/drive_c/Games/LockOn"

usage() {
    cat <<EOF
Usage: run.sh [--help]

Environment:
  LOCKON_RESOLUTION=WxH   override the detected display resolution
  LOCKON_ASPECT=auto|N    override the display aspect (auto from resolution)
  LOCKON_FOV=hor+|off     widescreen FOV compensation (default: hor+)
  LOCKON_FPS=N            frame limit (0 = unlimited, default: 2x refresh rate)
  LOCKON_VSYNC=0|1        force vsync off/on
  LOCKON_VIRTUAL_DESKTOP=1  run inside a Wine virtual desktop
  LOCKON_D3D8=wined3d     use Wine's wined3d instead of DXVK for Direct3D 8
  LOCKON_NO_FSCACHE=1     disable the file-operation cache
  LOCKON_LOCALE=...       override the locale (default: ru_RU.UTF-8)
  LOCKON_FSCACHE_DEBUG=1  print fs_cache statistics on exit
EOF
}

case "${1:-}" in
    -h|--help) usage; exit 0 ;;
    "") ;;
    *) echo "Unknown argument: $1 (see --help)" >&2; exit 2 ;;
esac

GAME_EXE="$(find "$GAME" -maxdepth 1 -type f -iname 'lockon.exe' -print -quit 2>/dev/null || true)"
[[ -n "$GAME_EXE" ]] || {
    echo "Lock On is not installed in $GAME" >&2
    echo "Run install.sh --game PATH first." >&2
    exit 1
}

export WINEPREFIX="$HERE/prefix"

# The game is Russian and uses code page 1251.  Keep the locale if it is
# available; fall back to C.UTF-8 on systems without ru_RU.
if [[ -n "${LOCKON_LOCALE:-}" ]]; then
    export LANG="$LOCKON_LOCALE" LC_ALL="$LOCKON_LOCALE"
elif command -v locale >/dev/null 2>&1 && locale -a 2>/dev/null | grep -qiE '^ru_RU\.utf-?8$'; then
    export LANG=ru_RU.UTF-8 LC_ALL=ru_RU.UTF-8
else
    export LANG="${LANG:-C.UTF-8}" LC_ALL="${LC_ALL:-C.UTF-8}"
    echo "warning: ru_RU.UTF-8 locale is not available; using $LC_ALL" >&2
    echo "         install the Russian locale if the in-game text is garbled." >&2
fi

detect_resolution() {
    for status in /sys/class/drm/*/status; do
        [[ -r "$status" ]] || continue
        [[ "$(cat "$status" 2>/dev/null)" == "connected" ]] || continue
        modes="${status%status}modes"
        [[ -r "$modes" ]] || continue
        mode="$(head -n1 "$modes" 2>/dev/null)"
        if [[ "$mode" =~ ^[0-9]+x[0-9]+$ ]]; then
            echo "$mode"
            return
        fi
    done
    echo "1920x1080"
}

detect_refresh() {
    if command -v kscreen-doctor >/dev/null 2>&1 && command -v python3 >/dev/null 2>&1; then
        local hz
        hz=$(kscreen-doctor -j 2>/dev/null | python3 -c '
import json, sys
try:
    data = json.load(sys.stdin)
except Exception:
    sys.exit(1)
for out in data.get("outputs", []):
    if not (out.get("enabled") and out.get("connected")):
        continue
    cur = str(out.get("currentModeId"))
    for mode in out.get("modes", []):
        if str(mode.get("id")) == cur:
            rate = mode.get("refreshRate")
            if rate:
                print(round(float(rate)))
                sys.exit(0)
sys.exit(1)
' 2>/dev/null || true)
        if [[ "$hz" =~ ^[0-9]+$ ]] && [ "$hz" -gt 0 ]; then
            echo "$hz"
            return
        fi
    fi
    echo "60"
}

RES="${LOCKON_RESOLUTION:-$(detect_resolution)}"

# Limit the frame rate to twice the monitor refresh rate by default.  Without
# a limit the menu can render hundreds of frames per second and keep the GPU
# at 100%.
REFRESH="$(detect_refresh)"
FPS="${LOCKON_FPS:-$((REFRESH * 2))}"
[[ "$FPS" =~ ^[0-9]+$ ]] || FPS=0

if [ -n "${LOCKON_VSYNC:-}" ]; then
    VSYNC="$LOCKON_VSYNC"
elif [ "$FPS" = "0" ] || { [[ "$FPS" =~ ^[0-9]+$ ]] && [ "$FPS" -gt "$REFRESH" ]; }; then
    VSYNC=0
else
    VSYNC=1
fi
if [ "$VSYNC" = "0" ]; then
    export vblank_mode=0
fi

DXVK_OPTS="d3d9.maxFrameRate = $([ "$FPS" = "0" ] && echo 0 || echo "$FPS")"
if [ "$VSYNC" = "0" ]; then
    DXVK_OPTS="d3d9.presentInterval = 0; $DXVK_OPTS"
else
    DXVK_OPTS="d3d9.presentInterval = 1; $DXVK_OPTS"
fi
export DXVK_CONFIG="$DXVK_OPTS${DXVK_CONFIG:+; $DXVK_CONFIG}"

if [ "${LOCKON_D3D8:-dxvk}" = "wined3d" ]; then
    export WINEDLLOVERRIDES="d3d8=b;d3d9=b${WINEDLLOVERRIDES:+;$WINEDLLOVERRIDES}"
fi

if [ -z "${LOCKON_NO_FSCACHE:-}" ] && [ -f "$HERE/lib/fs_cache.so" ]; then
    export LOCKON_FSCACHE_ROOT="$WINEPREFIX/drive_c"
    export LOCKON_RESOLVE_ROOT="$GAME"
    export LD_PRELOAD="$HERE/lib/fs_cache.so${LD_PRELOAD:+:$LD_PRELOAD}"
fi

# The engine opens Config\Graphics.cfg (capital G).  The editor updates
# every case variant of Graphics.cfg it finds, so a stale lowercase copy
# cannot leave the 3D view at 4:3.
if [ -f "$HERE/lib/fix_graphics.py" ]; then
    python3 "$HERE/lib/fix_graphics.py" \
        --game "$GAME" \
        --resolution "$RES" \
        --aspect "${LOCKON_ASPECT:-auto}" \
        --fov "${LOCKON_FOV:-hor+}" >/dev/null 2>&1 || true
fi

cd "$GAME"

if [ -n "${LOCKON_VIRTUAL_DESKTOP:-}" ]; then
    exec "$HERE/lib/wine/bin/wine" explorer "/desktop=lockon,$RES" 'C:\Games\LockOn\LOCKON.EXE'
else
    exec "$HERE/lib/wine/bin/wine" 'C:\Games\LockOn\LOCKON.EXE'
fi
