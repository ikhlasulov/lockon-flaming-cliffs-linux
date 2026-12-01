#!/usr/bin/env bash
# Lock On: Горячие скалы 1.1 (1C) + патч 1.12b + No-CD — установщик для Linux.
# Ставит самодостаточную папку: игра + Wine 9.21 (Kron4ek) + DXVK + префикс.
set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEST="${HOME}/Games/LockOn"
SRC=""
WINE_VERSION="9.21"
DXVK_VERSION="2.7.1"
WINE_URL="https://github.com/Kron4ek/Wine-Builds/releases/download/${WINE_VERSION}/wine-${WINE_VERSION}-staging-amd64-wow64.tar.xz"
DXVK_URL="https://github.com/doitsujin/dxvk/releases/download/v${DXVK_VERSION}/dxvk-${DXVK_VERSION}.tar.gz"
WINETRICKS_URL="https://raw.githubusercontent.com/Winetricks/winetricks/master/src/winetricks"

info()  { printf '\033[1;36m==>\033[0m %s\n' "$*"; }
warn()  { printf '\033[1;33m!!\033[0m %s\n' "$*"; }
die()   { printf '\033[1;31mxx\033[0m %s\n' "$*" >&2; exit 1; }

usage() {
    cat <<EOF
Использование: ./install.sh --src /путь/к/дискам [--dest ~/Games/LockOn]

  --src   папка с файлами игры: lo1.dat, lo2.dat (CD 1), lo3.dat (CD 2),
          патч 1.12b (LO_Flaming_Cliffs_Patch_*.exe) и No-CD (LOCKON.EXE).
          Можно указать родительскую папку — файлы ищутся рекурсивно.
  --dest  куда установить (по умолчанию ~/Games/LockOn).

Результат: <dest>/lib/wine (Wine ${WINE_VERSION}), <dest>/prefix (префикс),
<dest>/run.sh и ярлык в меню приложений.
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --src)  SRC="${2:-}"; shift 2 ;;
        --dest) DEST="${2:-}"; shift 2 ;;
        -h|--help) usage; exit 0 ;;
        *) die "Неизвестный аргумент: $1 (см. --help)" ;;
    esac
done
[[ -n "$SRC" ]] || { usage; die "Не указан --src"; }
[[ -d "$SRC" ]] || die "Нет такой папки: $SRC"

for cmd in curl tar python3; do
    command -v "$cmd" >/dev/null || die "Не найдено: $cmd"
done

info "Установка в $DEST"
mkdir -p "$DEST/lib"

# Нативное разрешение первого подключённого выхода (для graphics.cfg и
# виртуального десктопа Wine — они должны совпадать).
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
info "Разрешение: $RES"

# --- 1. Wine 9.21 (Kron4ek) -------------------------------------------------
if [[ ! -x "$DEST/lib/wine/bin/wine" ]]; then
    info "Скачиваю Wine ${WINE_VERSION} (Kron4ek, ~60 МБ)"
    curl -L --fail --progress-bar "$WINE_URL" -o "$DEST/lib/wine.tar.xz"
    tar -xf "$DEST/lib/wine.tar.xz" -C "$DEST/lib"
    mv "$DEST"/lib/wine-*-amd64-wow64 "$DEST/lib/wine"
    rm -f "$DEST/lib/wine.tar.xz"
else
    info "Wine уже установлен: $DEST/lib/wine"
fi
WINE="$DEST/lib/wine/bin/wine"
"$WINE" --version >/dev/null || die "Wine не запускается"

# --- 2. DXVK ----------------------------------------------------------------
if [[ ! -f "$DEST/lib/dxvk/.installed" ]]; then
    info "Скачиваю DXVK ${DXVK_VERSION}"
    curl -L --fail --progress-bar "$DXVK_URL" -o "$DEST/lib/dxvk.tar.gz"
    mkdir -p "$DEST/lib/dxvk"
    tar -xzf "$DEST/lib/dxvk.tar.gz" -C "$DEST/lib/dxvk" --strip-components=1
    rm -f "$DEST/lib/dxvk.tar.gz"
    touch "$DEST/lib/dxvk/.installed"
fi

# --- 3. Префикс -------------------------------------------------------------
export WINEPREFIX="$DEST/prefix"
if [[ ! -d "$WINEPREFIX/drive_c" ]]; then
    info "Создаю Wine-префикс (Windows XP)"
    "$WINE" wineboot -i >/dev/null 2>&1 || true
fi
"$WINE" reg add 'HKCU\Software\Wine' /v Version /d winxp /f >/dev/null

info "Ставлю DXVK в префикс"
for pair in "x64:system32" "x32:syswow64"; do
    arch="${pair%%:*}"; sysdir="${pair##*:}"
    for dll in d3d8 d3d9 dxgi d3d11; do
        cp -f "$DEST/lib/dxvk/$arch/$dll.dll" "$WINEPREFIX/drive_c/windows/$sysdir/$dll.dll"
    done
done
for dll in d3d8 d3d9 dxgi d3d11; do
    "$WINE" reg add 'HKCU\Software\Wine\DllOverrides' /v "$dll" /d native /f >/dev/null
done

# --- 4. Игра ----------------------------------------------------------------
GAME_DIR="$WINEPREFIX/drive_c/Games/LockOn"
if [[ ! -f "$GAME_DIR/LOCKON.EXE" ]]; then
    info "Распаковываю игру из $SRC"
    python3 "$REPO_DIR/scripts/extract_game.py" --src "$SRC" --dst "$GAME_DIR"
else
    info "Игра уже распакована: $GAME_DIR"
fi

info "Правлю регистр путей (симлинки под запросы игры)"
python3 "$REPO_DIR/scripts/fix_case.py" --game "$GAME_DIR" --links "$REPO_DIR/scripts/case-links.txt"

# --- 5. Нативные компоненты (MSVC6 + d3dxof) --------------------------------
if [[ ! -f "$DEST/lib/winetricks" ]]; then
    info "Скачиваю winetricks"
    curl -L --fail "$WINETRICKS_URL" -o "$DEST/lib/winetricks"
    chmod +x "$DEST/lib/winetricks"
fi
if ! command -v cabextract >/dev/null; then
    warn "Для установки нативных DLL нужен cabextract."
    warn "Fedora/AlmaLinux: sudo dnf install -y cabextract"
    warn "Debian/Ubuntu:    sudo apt install -y cabextract"
    die "Установите cabextract и запустите установщик снова."
fi
info "Ставлю нативный MSVC6-рантайм и d3dxof из DirectX 9 (winetricks)"
PATH="$DEST/lib/wine/bin:$PATH" "$DEST/lib/winetricks" -q vcrun6 d3dxof >/dev/null 2>&1 || \
    warn "winetricks вернул ошибку — проверьте вывод: $DEST/lib/winetricks -q vcrun6 d3dxof"

# --- 6. Регистрация MSXML/MOM и настройка графики ---------------------------
info "Регистрирую MOM.dll и нативный MSXML.DLL"
( cd "$GAME_DIR" && "$WINE" regsvr32 /s MOM.dll >/dev/null 2>&1 || true )
( cd "$GAME_DIR" && "$WINE" regsvr32 /s MSXML.DLL >/dev/null 2>&1 || true )
"$WINE" reg add 'HKLM\Software\Classes\CLSID\{2933BF90-7B36-11D2-B20E-00C04F983E60}\InprocServer32' \
    /ve /d 'C:\Games\LockOn\MSXML.DLL' /f >/dev/null
"$WINE" reg add 'HKLM\Software\Classes\CLSID\{CFC399AF-D876-11D0-9C10-00C04FC99C8E}\InprocServer32' \
    /ve /d 'C:\Games\LockOn\MSXML.DLL' /f >/dev/null
"$WINE" reg add 'HKCU\Software\Wine\DllOverrides' /v msxml /d native /f >/dev/null
"$WINE" reg add 'HKLM\Software\Microsoft\DirectX' /v Version /d '4.09.00.0904' /f >/dev/null
"$WINE" reg add 'HKLM\Software\Microsoft\DirectX' /v InstalledVersion /d '4.09.00.0904' /f >/dev/null
"$WINE" reg add 'HKCU\Control Panel\International' /v sLanguage /d RUS /f >/dev/null
"$WINE" reg add 'HKCU\Control Panel\International' /v Locale /d 00000419 /f >/dev/null

info "Настраиваю разрешение игры ($RES) и DXVK"
python3 "$REPO_DIR/scripts/fix_graphics.py" "$GAME_DIR/Config/graphics.cfg" "${RES%x*}" "${RES#*x}"
cp -f "$REPO_DIR/scripts/fix_graphics.py" "$DEST/lib/fix_graphics.py"
printf 'dxvk.tearFree = True\ndxvk.numCompilerThreads = 4\n' > "$GAME_DIR/dxvk.conf"

# --- 7. Запуск и ярлык ------------------------------------------------------
cp -f "$REPO_DIR/run.sh" "$DEST/run.sh"
chmod +x "$DEST/run.sh"
bash "$REPO_DIR/scripts/make_shortcut.sh" "$DEST" "$REPO_DIR/assets/logo.png"

cp -f "$REPO_DIR/docs/README-LINUX.txt" "$GAME_DIR/README-LINUX.txt" 2>/dev/null || true

info "Готово!"
echo
echo "  Запуск:  $DEST/run.sh"
echo "  Ярлык:   «Lock On: Горячие скалы» в меню приложений"
echo "  Папка:   $DEST"
