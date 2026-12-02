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

# Частота обновления текущего режима монитора (kscreen-doctor на KDE/Wayland).
# Нужна, чтобы ограничить FPS: без лимита меню игры выдаёт сотни кадров,
# GPU всё время на 100%, отсюда нагрев/троттлинг и рывки.
detect_refresh() {
    if command -v kscreen-doctor >/dev/null 2>&1; then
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
GAME="$WINEPREFIX/drive_c/Games/LockOn"

# Лимит FPS. По умолчанию — вдвое больше герцовки монитора (на 60 Гц это 120),
# чтобы не упираться в vsync и не грузить GPU на 500+ FPS, как в меню.
# LOCKON_FPS=0 — не ограничивать; LOCKON_FPS=60 — своё значение.
REFRESH="$(detect_refresh)"
FPS="${LOCKON_FPS:-$((REFRESH * 2))}"
[[ "$FPS" =~ ^[0-9]+$ ]] || FPS=0

# Vsync. По умолчанию включён; если просят FPS выше герцовки (например,
# LOCKON_FPS=120 на 60 Гц) или 0 — выключаем, иначе лимит не проверить.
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

# DXVK_FRAME_RATE для D3D8/D3D9 в этой сборке не срабатывает; рабочий ключ —
# d3d9.maxFrameRate. Vsync задаём отдельно через presentInterval.
DXVK_OPTS="d3d9.maxFrameRate = $([ "$FPS" = "0" ] && echo 0 || echo "$FPS")"
if [ "$VSYNC" = "0" ]; then
    DXVK_OPTS="d3d9.presentInterval = 0; $DXVK_OPTS"
else
    DXVK_OPTS="d3d9.presentInterval = 1; $DXVK_OPTS"
fi
export DXVK_CONFIG="$DXVK_OPTS${DXVK_CONFIG:+; $DXVK_CONFIG}"

# Кэш файловых операций. Игра при загрузке многократно перечисляет большие
# каталоги (Bazar/world/Shapes, Bazar/Terrain/Structures/High), а Wine на
# каждый FindFirstFile заново делает getdents/lstat/getxattr для каждого
# файла. LD_PRELOAD-кэш убирает эти повторные обходы. Отключается
# переменной LOCKON_NO_FSCACHE=1.
# Бэкенд D3D8: по умолчанию DXVK; LOCKON_D3D8=wined3d — встроенный wined3d.
# Нужно для проверки, не в DXVK ли специфичный для этой игры рывок.
if [ "${LOCKON_D3D8:-dxvk}" = "wined3d" ]; then
    export WINEDLLOVERRIDES="d3d8=b;d3d9=b${WINEDLLOVERRIDES:+;$WINEDLLOVERRIDES}"
fi

if [ -z "${LOCKON_NO_FSCACHE:-}" ] && [ -f "$HERE/lib/fs_cache.so" ]; then
    # Кэшируем весь drive_c: игра и Wine при старте перечисляют не только
    # Bazar/World, но и C:\windows, C:\windows\system32, Fonts.
    export LOCKON_FSCACHE_ROOT="$WINEPREFIX/drive_c"
    export LOCKON_RESOLVE_ROOT="$GAME"
    export LD_PRELOAD="$HERE/lib/fs_cache.so${LD_PRELOAD:+:$LD_PRELOAD}"
fi

# Разрешение игры = нативное разрешение выхода. При запуске без виртуального
# десктопа этого достаточно; при LOCKON_VIRTUAL_DESKTOP=1 размеры тоже
# совпадают. graphics.cfg правится с сохранением CRLF.
if [ -f "$HERE/lib/fix_graphics.py" ]; then
    python3 "$HERE/lib/fix_graphics.py" "$GAME/Config/graphics.cfg" \
        "${RES%x*}" "${RES#*x}" >/dev/null 2>&1 || true
fi

cd "$GAME"

# По умолчанию запускаем игру напрямую, без виртуального десктопа Wine.
# Если на конкретной системе клики уезжают, можно вернуть его:
#   LOCKON_VIRTUAL_DESKTOP=1 run.sh
if [ -n "${LOCKON_VIRTUAL_DESKTOP:-}" ]; then
    exec "$HERE/lib/wine/bin/wine" explorer "/desktop=lockon,$RES" 'C:\Games\LockOn\LOCKON.EXE'
else
    exec "$HERE/lib/wine/bin/wine" 'C:\Games\LockOn\LOCKON.EXE'
fi
