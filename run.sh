#!/usr/bin/env bash
# Lock On: Горячие скалы 1.1 (1C) + патч 1.12b + No-CD
# Wine 9.21 staging (Kron4ek) + DXVK + нативные MSXML/d3dxof
set -e

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

export WINEPREFIX="$HERE/prefix"
export LANG=ru_RU.UTF-8
export LC_ALL=ru_RU.UTF-8

# Нативное разрешение первого подключённого выхода.
detect_resolution() {
    for status in /sys/class/drm/*/status; do
        [ -r "$status" ] || continue
        [ "$(cat "$status" 2>/dev/null)" = "connected" ] || continue
        modes="${status%status}modes"
        [ -r "$modes" ] || continue
        mode="$(head -n1 "$modes" 2>/dev/null)"
        if [[ "$mode" =~ ^[0-9]+x[0-9]+$ ]]; then
            echo "$mode"
            return
        fi
    done
    echo "1920x1080"
}

RES="${LOCKON_RESOLUTION:-$(detect_resolution)}"
GAME="$WINEPREFIX/drive_c/Games/LockOn"

# Игра должна рисовать в том же разрешении, что и виртуальный десктоп,
# иначе клики уезжают. graphics.cfg правится с сохранением CRLF.
if [ -f "$HERE/lib/fix_graphics.py" ]; then
    python3 "$HERE/lib/fix_graphics.py" "$GAME/Config/graphics.cfg" \
        "${RES%x*}" "${RES#*x}" >/dev/null 2>&1 || true
fi

cd "$GAME"
exec "$HERE/lib/wine/bin/wine" explorer "/desktop=lockon,$RES" 'C:\Games\LockOn\LOCKON.EXE'
