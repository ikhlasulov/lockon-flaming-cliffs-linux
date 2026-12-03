#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Lock On: Flaming Cliffs 1.1 — Linux/Wine adapter.
#
# The installer does not install the game, unpack discs, apply the 1.12b
# patch or copy a No-CD.  It expects a prepared game directory and only sets
# up the Linux side: a private Wine build, DXVK, the Wine prefix, the native
# Windows components the game needs and the desktop shortcut.
set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEST="${HOME}/Games/LockOn"
GAME_SRC=""
DRY_RUN=0
NO_SHORTCUT=0
FORCE=0
INSTALL_DEPS=0

WINE_VERSION="9.21"
WINE_SHA256="4e4697611a50b3b982609ed9f22f112f9e6dd3918f8acccb186f14172651c234"
WINE_URL="https://github.com/Kron4ek/Wine-Builds/releases/download/${WINE_VERSION}/wine-${WINE_VERSION}-staging-amd64-wow64.tar.xz"

DXVK_VERSION="2.7.1"
DXVK_SHA256="d85ce7c79f57ecd765aaa1b9e7007cb875e6fde9f6d331df799bce73d513ce87"
DXVK_URL="https://github.com/doitsujin/dxvk/releases/download/v${DXVK_VERSION}/dxvk-${DXVK_VERSION}.tar.gz"

WINETRICKS_VERSION="20260125"
WINETRICKS_SHA256="431f82fc74000e6c864409f1d8fb495d696c03928808e3e8acffc45179312a7b"
WINETRICKS_URL="https://raw.githubusercontent.com/Winetricks/winetricks/${WINETRICKS_VERSION}/src/winetricks"

info()  { printf '\033[1;36m==>\033[0m %s\n' "$*"; }
warn()  { printf '\033[1;33m!!\033[0m %s\n' "$*"; }
die()   { printf '\033[1;31mxx\033[0m %s\n' "$*" >&2; exit 1; }

usage() {
    cat <<EOF
Lock On: Flaming Cliffs 1.1 — Linux/Wine adapter

Usage:
  ./install.sh --game PATH [options]

The game directory must already contain Lock On: Горячие скалы 1.1 (1C),
the official 1.12b patch and a working No-CD.  The installer does not unpack
discs, run the 1C setup, apply the patch or install a No-CD.

Options:
  --game PATH     prepared game directory (contains LOCKON.EXE, Bazar/, Config/)
  --dest PATH     installation directory (default: ${HOME}/Games/LockOn)
  --dry-run       validate the game directory and print the plan
  --force         replace an already copied game directory
  --no-shortcut   do not create the desktop menu entry
  --install-deps  install missing system packages with the system package manager
  -h, --help      show this help

Examples:
  ./install.sh --game ~/Games/LockOn-Windows
  ./install.sh --game /mnt/games/LockOn --dest ~/Games/LockOn
  ./install.sh --game /mnt/games/LockOn --dry-run

Result:
  <dest>/lib/wine/          Wine ${WINE_VERSION} staging (Kron4ek, wow64)
  <dest>/lib/dxvk/          DXVK ${DXVK_VERSION}
  <dest>/prefix/            Wine prefix (Windows XP)
  <dest>/run.sh             launcher
  <dest>/icon.png           application icon
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --game)         [[ $# -ge 2 ]] || die "Missing value for --game"; GAME_SRC="$2"; shift 2 ;;
        --dest)         [[ $# -ge 2 ]] || die "Missing value for --dest"; DEST="$2"; shift 2 ;;
        --dry-run)      DRY_RUN=1; shift ;;
        --force)        FORCE=1; shift ;;
        --no-shortcut)  NO_SHORTCUT=1; shift ;;
        --install-deps) INSTALL_DEPS=1; shift ;;
        -h|--help)      usage; exit 0 ;;
        *) die "Unknown argument: $1 (see --help)" ;;
    esac
done

if [[ -z "$GAME_SRC" ]]; then
    [[ -t 0 ]] || die "Use --game PATH (see --help)"
    printf 'Path to the prepared Lock On directory: '
    read -r GAME_SRC
fi
[[ -n "$GAME_SRC" ]] || die "Empty game path"
GAME_SRC="$(realpath -e "$GAME_SRC" 2>/dev/null)" || die "No such directory: $GAME_SRC"
[[ -d "$GAME_SRC" ]] || die "Not a directory: $GAME_SRC"

find_ci() {
    # find_ci DIR NAME KIND — print the first case-insensitive match.
    local dir="$1" name="$2" kind="${3:-any}"
    local expr=(-maxdepth 1)
    case "$kind" in
        f) expr+=(-type f) ;;
        d) expr+=(-type d) ;;
    esac
    find "$dir" "${expr[@]}" -iname "$name" -print -quit 2>/dev/null || true
}

validate_game() {
    local dir="$1" exe bazar config missing=0
    exe="$(find_ci "$dir" 'lockon.exe' f)"
    bazar="$(find_ci "$dir" 'bazar' d)"
    config="$(find "$dir" -maxdepth 2 -ipath '*/config/graphics.cfg' -print -quit 2>/dev/null || true)"

    info "Game directory: $dir"
    if [[ -n "$exe" ]]; then
        echo "    LOCKON.EXE       yes  ($(basename "$exe"))"
    else
        echo "    LOCKON.EXE       MISSING"
        missing=1
    fi
    if [[ -n "$bazar" ]]; then
        echo "    Bazar/           yes  ($(basename "$bazar"))"
    else
        echo "    Bazar/           MISSING"
        missing=1
    fi
    if [[ -n "$config" ]]; then
        echo "    Config/          yes  ($(basename "$config"))"
    else
        echo "    Config/          MISSING (Config/Graphics.cfg)"
        missing=1
    fi

    if [[ "$missing" == 1 ]]; then
        die "This is not a prepared Lock On directory. Point --game at the folder that contains LOCKON.EXE and Bazar/."
    fi

    if find_ci "$dir" '1.12_readme.rtf' f | grep -q .; then
        echo "    patch            yes  (1.12_readme.rtf)"
    else
        warn "1.12b patch marker not found. The Linux fixes are tested with the official 1.12b patch."
    fi
}

install_deps() {
    local packages=(curl tar python3 cabextract)
    if command -v dnf >/dev/null 2>&1; then
        sudo dnf install -y "${packages[@]}"
    elif command -v apt-get >/dev/null 2>&1; then
        sudo apt-get update -qq
        sudo apt-get install -y "${packages[@]}"
    elif command -v pacman >/dev/null 2>&1; then
        sudo pacman -S --noconfirm curl tar python cabextract
    elif command -v zypper >/dev/null 2>&1; then
        sudo zypper install -y curl tar python3 cabextract
    else
        die "Unsupported package manager. Install curl, tar, python3 and cabextract manually."
    fi
}

missing_deps() {
    local missing=()
    for cmd in curl tar python3; do
        command -v "$cmd" >/dev/null 2>&1 || missing+=("$cmd")
    done
    command -v cabextract >/dev/null 2>&1 || missing+=("cabextract")
    printf '%s\n' "${missing[@]:-}"
}

if [[ "$INSTALL_DEPS" == 1 ]]; then
    install_deps
fi

MISSING="$(missing_deps)"
if [[ -n "$MISSING" ]]; then
    if [[ "$DRY_RUN" == 1 ]]; then
        warn "Missing packages: $(echo "$MISSING" | tr '\n' ' ')"
    else
        die "Missing packages: $(echo "$MISSING" | tr '\n' ' ')
Install them with your package manager, or rerun with --install-deps."
    fi
fi

validate_game "$GAME_SRC"

[[ -n "$DEST" ]] || die "Empty --dest"
DEST="$(realpath -m "$DEST")"
case "$DEST" in
    /|/home|"$HOME") die "Refusing to install into $DEST" ;;
esac
GAME_DIR="$DEST/prefix/drive_c/Games/LockOn"
SRC_REAL="$(realpath -e "$GAME_SRC")"
GAME_REAL="$(realpath -m "$GAME_DIR")"

if [[ "$SRC_REAL" == "$GAME_REAL" ]]; then
    COPY_GAME=0
elif [[ "$SRC_REAL" == "$GAME_REAL"/* ]]; then
    die "The source directory is inside the target game directory. Point --game at the original game folder."
elif [[ "$GAME_REAL" == "$SRC_REAL"/* ]]; then
    die "The target game directory is inside --game. Choose another --dest."
else
    COPY_GAME=1
fi

if [[ "$DRY_RUN" == 1 ]]; then
    info "Plan"
    echo "    install to:   $DEST"
    echo "    copy game:    $([[ "$COPY_GAME" == 1 ]] && echo yes || echo 'not needed (already in place)')"
    echo "    Wine:         $WINE_VERSION (Kron4ek staging, wow64)"
    echo "    DXVK:         $DXVK_VERSION"
    echo "    shortcut:     $([[ "$NO_SHORTCUT" == 1 ]] && echo no || echo yes)"
    echo "    force copy:   $([[ "$FORCE" == 1 ]] && echo yes || echo no)"
    info "Validation passed (--dry-run). Nothing was changed."
    exit 0
fi

info "Installing to $DEST"
mkdir -p "$DEST/lib"

fetch() {
    local url="$1" out="$2" sha="$3"
    info "Downloading $(basename "$out")"
    curl -fL --retry 3 --progress-bar "$url" -o "$out"
    if [[ -n "$sha" ]]; then
        printf '%s  %s\n' "$sha" "$out" | sha256sum -c - >/dev/null \
            || die "Checksum mismatch for $(basename "$out")"
    fi
}

# --- Wine -------------------------------------------------------------------
if [[ ! -x "$DEST/lib/wine/bin/wine" ]]; then
    fetch "$WINE_URL" "$DEST/lib/wine.tar.xz" "$WINE_SHA256"
    tar -xf "$DEST/lib/wine.tar.xz" -C "$DEST/lib"
    rm -f "$DEST/lib/wine.tar.xz"
    wine_dir="$(find "$DEST/lib" -maxdepth 1 -type d -name 'wine-*-amd64-wow64' -print -quit)"
    [[ -n "$wine_dir" ]] || die "Unexpected Wine archive layout"
    rm -rf "$DEST/lib/wine"
    mv "$wine_dir" "$DEST/lib/wine"
else
    info "Wine already present: $DEST/lib/wine"
fi
WINE="$DEST/lib/wine/bin/wine"
"$WINE" --version >/dev/null || die "Wine does not start"

# --- DXVK -------------------------------------------------------------------
if [[ ! -f "$DEST/lib/dxvk/.installed" ]]; then
    fetch "$DXVK_URL" "$DEST/lib/dxvk.tar.gz" "$DXVK_SHA256"
    mkdir -p "$DEST/lib/dxvk"
    tar -xzf "$DEST/lib/dxvk.tar.gz" -C "$DEST/lib/dxvk" --strip-components=1
    rm -f "$DEST/lib/dxvk.tar.gz"
    touch "$DEST/lib/dxvk/.installed"
fi

# --- Wine prefix ------------------------------------------------------------
export WINEPREFIX="$DEST/prefix"
if [[ ! -d "$WINEPREFIX/drive_c" ]]; then
    info "Creating Wine prefix (Windows XP)"
    "$WINE" wineboot -i >/dev/null 2>&1 || true
fi
"$WINE" reg add 'HKCU\Software\Wine' /v Version /d winxp /f >/dev/null

info "Installing DXVK into the prefix"
for pair in "x64:system32" "x32:syswow64"; do
    arch="${pair%%:*}"
    sysdir="${pair##*:}"
    for dll in d3d8 d3d9 dxgi d3d11; do
        rm -f "$WINEPREFIX/drive_c/windows/$sysdir/$dll.dll"
        cp -f "$DEST/lib/dxvk/$arch/$dll.dll" "$WINEPREFIX/drive_c/windows/$sysdir/$dll.dll"
    done
done
for dll in d3d8 d3d9 dxgi d3d11; do
    "$WINE" reg add 'HKCU\Software\Wine\DllOverrides' /v "$dll" /d native /f >/dev/null
done

# --- Game -------------------------------------------------------------------
if [[ "$COPY_GAME" == 1 ]]; then
    if [[ -e "$GAME_DIR/LOCKON.EXE" || -e "$GAME_DIR/lockon.exe" ]]; then
        if [[ "$FORCE" == 1 ]]; then
            info "Replacing the game directory (--force)"
            rm -rf "$GAME_DIR"
        else
            info "Game already copied: $GAME_DIR (use --force to replace)"
        fi
    fi
    if [[ ! -e "$GAME_DIR/LOCKON.EXE" && ! -e "$GAME_DIR/lockon.exe" ]]; then
        info "Copying the prepared game directory"
        mkdir -p "$GAME_DIR"
        cp -a "$GAME_SRC/." "$GAME_DIR/"
    fi
else
    info "Game is already in the target directory"
fi

info "Removing legacy case-symlinks, if any"
find "$GAME_DIR" -type l -delete 2>/dev/null || true

# --- Native Windows components ---------------------------------------------
if [[ -f "$DEST/lib/winetricks" ]] && \
   printf '%s  %s\n' "$WINETRICKS_SHA256" "$DEST/lib/winetricks" | sha256sum -c - >/dev/null 2>&1; then
    info "winetricks already present and verified"
else
    fetch "$WINETRICKS_URL" "$DEST/lib/winetricks" "$WINETRICKS_SHA256"
    chmod +x "$DEST/lib/winetricks"
fi

info "Installing native MSVC6 runtime and d3dxof from DirectX 9 (winetricks)"
PATH="$DEST/lib/wine/bin:$PATH" "$DEST/lib/winetricks" -q vcrun6 d3dxof >/dev/null 2>&1 || \
    warn "winetricks returned an error. Check: $DEST/lib/winetricks -q vcrun6 d3dxof"

info "Registering MOM.dll and the native MSXML.DLL"
( cd "$GAME_DIR" && "$WINE" regsvr32 /s MOM.dll ) >/dev/null 2>&1 || true
( cd "$GAME_DIR" && "$WINE" regsvr32 /s MSXML.DLL ) >/dev/null 2>&1 || true
"$WINE" reg add 'HKLM\Software\Classes\CLSID\{2933BF90-7B36-11D2-B20E-00C04F983E60}\InprocServer32' \
    /ve /d 'C:\Games\LockOn\MSXML.DLL' /f >/dev/null
"$WINE" reg add 'HKLM\Software\Classes\CLSID\{CFC399AF-D876-11D0-9C10-00C04FC99C8E}\InprocServer32' \
    /ve /d 'C:\Games\LockOn\MSXML.DLL' /f >/dev/null
"$WINE" reg add 'HKCU\Software\Wine\DllOverrides' /v msxml /d native /f >/dev/null
"$WINE" reg add 'HKLM\Software\Microsoft\DirectX' /v Version /d '4.09.00.0904' /f >/dev/null
"$WINE" reg add 'HKLM\Software\Microsoft\DirectX' /v InstalledVersion /d '4.09.00.0904' /f >/dev/null
"$WINE" reg add 'HKCU\Control Panel\International' /v sLanguage /d RUS /f >/dev/null
"$WINE" reg add 'HKCU\Control Panel\International' /v Locale /d 00000419 /f >/dev/null
"$WINE" reg add 'HKLM\System\CurrentControlSet\Control\Nls\CodePage' /v ACP /d 1251 /f >/dev/null

# --- Graphics and performance ----------------------------------------------
RES="${LOCKON_RESOLUTION:-}"
if [[ -z "$RES" ]]; then
    for status in /sys/class/drm/*/status; do
        [[ -r "$status" ]] || continue
        [[ "$(cat "$status" 2>/dev/null)" == "connected" ]] || continue
        modes="${status%status}modes"
        [[ -r "$modes" ]] || continue
        mode="$(head -n1 "$modes" 2>/dev/null)"
        if [[ "$mode" =~ ^[0-9]+x[0-9]+$ ]]; then
            RES="$mode"
            break
        fi
    done
fi
RES="${RES:-1920x1080}"
CONFIG_FILE="$(find "$GAME_DIR" -maxdepth 2 -ipath '*/config/graphics.cfg' -print -quit 2>/dev/null || true)"
[[ -n "$CONFIG_FILE" ]] || die "Config/Graphics.cfg not found in $GAME_DIR"
info "Setting game resolution to $RES (widescreen aspect, Hor+ FOV)"
python3 "$REPO_DIR/scripts/fix_graphics.py" \
    --game "$GAME_DIR" \
    --resolution "$RES" \
    --aspect "${LOCKON_ASPECT:-auto}" \
    --fov "${LOCKON_FOV:-hor+}"
cp -f "$REPO_DIR/scripts/fix_graphics.py" "$DEST/lib/fix_graphics.py"
printf 'dxvk.tearFree = True\ndxvk.numCompilerThreads = 4\n' > "$GAME_DIR/dxvk.conf"

info "Installing the file-operation cache (fs_cache.so)"
FS_CACHE="$DEST/lib/fs_cache.so"
if bash "$REPO_DIR/scripts/build_fs_cache.sh" "$FS_CACHE" >/dev/null 2>&1; then
    info "fs_cache.so built from source"
else
    info "Compiler not found or build failed; using the prebuilt fs_cache.so"
    cp -f "$REPO_DIR/scripts/fs_cache.so" "$FS_CACHE"
fi
chmod 644 "$FS_CACHE" 2>/dev/null || true
cp -f "$REPO_DIR/scripts/fs_cache.c" "$DEST/lib/fs_cache.c" 2>/dev/null || true

# --- Launcher and desktop entry --------------------------------------------
cp -f "$REPO_DIR/run.sh" "$DEST/run.sh"
chmod +x "$DEST/run.sh"
if [[ "$NO_SHORTCUT" == 1 ]]; then
    warn "Desktop entry not created (--no-shortcut)."
else
    bash "$REPO_DIR/scripts/make_shortcut.sh" "$DEST" "$REPO_DIR/assets/logo.png"
fi

cp -f "$REPO_DIR/docs/README-LINUX.txt" "$GAME_DIR/README-LINUX.txt" 2>/dev/null || true

info "Done"
echo
echo "  Run:     $DEST/run.sh"
echo "  Menu:    Lock On: Горячие скалы"
echo "  Folder:  $DEST"
