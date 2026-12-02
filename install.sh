#!/usr/bin/env bash
# Lock On: Горячие скалы 1.1 (1C) + патч 1.12b + No-CD — установщик для Linux.
# Ставит самодостаточную папку: игра + Wine 9.21 (Kron4ek) + DXVK + префикс.
set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEST="${HOME}/Games/LockOn"
SRC=""
DRY_RUN=0
NO_SHORTCUT=0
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
Использование: ./install.sh [--src ПАПКА] [--dest ПАПКА] [--dry-run]

  --src      папка с файлами игры (можно указать родительскую — файлы
             ищутся рекурсивно). Если не указана, установщик спросит.
  --dest     куда установить (по умолчанию ${HOME}/Games/LockOn)
  --dry-run  только проверить исходники и показать план, ничего не ставить
  --no-shortcut  не создавать ярлык в меню (для тестовых установок)

Что должно лежать в --src (рекурсивно):

  lo1.dat            CD 1
  lo2.dat            CD 1
  lo3.dat            CD 2
  LO_Flaming_Cliffs_Patch_1.12b_*.exe    патч 1.12b
  <папка No-CD>/     LOCKON.EXE + WORLD.DLL (+ DLL и Sounds)

Проще всего распаковать оба диска и положить рядом:

  ~/lockon-src/
  ├── CD 1/  (lo1.dat, lo2.dat, install.exe, …)
  ├── CD 2/  (lo3.dat, …)
  ├── No-CD/ (LOCKON.EXE, WORLD.DLL, …)
  └── Патч до 1.12b/ (LO_Flaming_Cliffs_Patch_1.12b_RusCD.exe)

Если есть только образы CD 1.mdf / CD 2.mdf — распакуйте их
(7z x "CD 1.mdf" или mdf2iso + монтирование), установщику нужны .dat.

Результат: <dest>/lib/wine (Wine ${WINE_VERSION}), <dest>/prefix (префикс),
<dest>/run.sh и ярлык «Lock On: Горячие скалы» в меню приложений.
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --src)     SRC="${2:-}"; shift 2 ;;
        --dest)    DEST="${2:-}"; shift 2 ;;
        --dry-run) DRY_RUN=1; shift ;;
        --no-shortcut) NO_SHORTCUT=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) die "Неизвестный аргумент: $1 (см. --help)" ;;
    esac
done

for cmd in curl tar python3; do
    command -v "$cmd" >/dev/null || die "Не найдено: $cmd"
done

if [[ -z "$SRC" ]]; then
    usage
    echo
    [[ -t 0 ]] || die "Укажите --src"
    read -rp "Путь к папке с файлами игры: " SRC
fi
[[ -d "$SRC" ]] || die "Нет такой папки: $SRC"

info "Проверяю исходники в $SRC"
python3 "$REPO_DIR/scripts/extract_game.py" --src "$SRC" --check || \
    die "Исходники не подходят — см. сообщения выше (--src указывает на папку с lo1/lo2/lo3.dat, патчем и No-CD)"
if [[ "$DRY_RUN" == "1" ]]; then
    info "Проверка пройдена (--dry-run). Установка не выполнялась."
    exit 0
fi

info "Установка в $DEST"
mkdir -p "$DEST/lib"

# Нативное разрешение первого подключённого выхода. Оно же пишется в
# graphics.cfg; при LOCKON_VIRTUAL_DESKTOP=1 совпадает и с размером десктопа.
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
        rm -f "$WINEPREFIX/drive_c/windows/$sysdir/$dll.dll"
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

info "Убираю старые симлинки регистра (их заменяет fs_cache)"
python3 "$REPO_DIR/scripts/fix_case.py" --game "$GAME_DIR" --links "$REPO_DIR/scripts/case-links.txt"

# --- 5. Нативные компоненты (MSVC6 + d3dxof) --------------------------------
if [[ ! -f "$DEST/lib/winetricks" ]]; then
    info "Скачиваю winetricks"
    curl -L --fail "$WINETRICKS_URL" -o "$DEST/lib/winetricks"
    chmod +x "$DEST/lib/winetricks"
fi
ensure_cabextract() {
    command -v cabextract >/dev/null && return 0
    info "Нужен cabextract (распаковка DLL из DirectX/VC6) — ставлю"
    if command -v dnf >/dev/null; then
        # bootc/immutable: обычная установка запрещена, нужен --transient
        sudo dnf install --transient -y cabextract >/dev/null 2>&1 || \
        sudo dnf install -y cabextract >/dev/null 2>&1 || true
    elif command -v apt-get >/dev/null; then
        sudo apt-get update -qq >/dev/null 2>&1 || true
        sudo apt-get install -y cabextract >/dev/null 2>&1 || true
    elif command -v pacman >/dev/null; then
        sudo pacman -S --noconfirm cabextract >/dev/null 2>&1 || true
    fi
    command -v cabextract >/dev/null || die "Установите cabextract и повторите запуск"
}
ensure_cabextract
info "Ставлю нативный MSVC6-рантайм и d3dxof из DirectX 9 (winetricks)"
PATH="$DEST/lib/wine/bin:$PATH" "$DEST/lib/winetricks" -q vcrun6 d3dxof >/dev/null 2>&1 || \
    warn "winetricks вернул ошибку — проверьте: $DEST/lib/winetricks -q vcrun6 d3dxof"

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
# Vsync/FPS-лимит выставляет run.sh (по умолчанию 2× герцовки монитора,
# чтобы меню не крутилось на 500-600 FPS и GPU не уходил в 100%).
printf 'dxvk.tearFree = True\ndxvk.numCompilerThreads = 4\n' > "$GAME_DIR/dxvk.conf"

# --- 7. Кэш файловых операций ----------------------------------------------
# Игра многократно перечисляет большие каталоги, а Wine каждый раз делает
# getdents + lstat + getxattr на каждый файл. LD_PRELOAD-кэш убирает это.
info "Ставлю кэш файловых операций (fs_cache.so)"
FS_CACHE="$DEST/lib/fs_cache.so"
if bash "$REPO_DIR/scripts/build_fs_cache.sh" "$FS_CACHE" >/dev/null 2>&1; then
    info "fs_cache.so собран из исходников"
else
    info "Компилятор не найден или сборка не удалась — беру готовый fs_cache.so"
    cp -f "$REPO_DIR/scripts/fs_cache.so" "$FS_CACHE"
fi
chmod 644 "$FS_CACHE" 2>/dev/null || true
cp -f "$REPO_DIR/scripts/fs_cache.c" "$DEST/lib/fs_cache.c" 2>/dev/null || true

# --- 8. Запуск и ярлык ------------------------------------------------------
cp -f "$REPO_DIR/run.sh" "$DEST/run.sh"
chmod +x "$DEST/run.sh"
if [[ "$NO_SHORTCUT" == "1" ]]; then
    warn "Ярлык не создаю (--no-shortcut)."
else
    bash "$REPO_DIR/scripts/make_shortcut.sh" "$DEST" "$REPO_DIR/assets/logo.png"
fi

cp -f "$REPO_DIR/docs/README-LINUX.txt" "$GAME_DIR/README-LINUX.txt" 2>/dev/null || true

info "Готово!"
echo
echo "  Запуск:  $DEST/run.sh"
echo "  Ярлык:   «Lock On: Горячие скалы» в меню приложений"
echo "  Папка:   $DEST"
