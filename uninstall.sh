#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Remove the desktop entry and, optionally, the whole installation.
set -euo pipefail

DEST="${HOME}/Games/LockOn"
PURGE=0
YES=0

usage() {
    cat <<EOF
Usage: ./uninstall.sh [--dest PATH] [--purge] [--yes]

  --dest PATH   installation directory (default: ${HOME}/Games/LockOn)
  --purge       also delete the installation directory
  --yes         do not ask for confirmation with --purge
  -h, --help    show this help
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --dest)   [[ $# -ge 2 ]] || { echo "Missing value for --dest" >&2; exit 2; }; DEST="$2"; shift 2 ;;
        --purge)  PURGE=1; shift ;;
        --yes|-y) YES=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) echo "Unknown argument: $1 (see --help)" >&2; exit 2 ;;
    esac
done

[[ -n "$DEST" ]] || { echo "Empty --dest" >&2; exit 2; }
DEST="$(realpath -m "$DEST")"
case "$DEST" in
    /|/home|"$HOME") echo "Refusing to remove $DEST" >&2; exit 2 ;;
esac

APPS_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
BIN_DIR="${XDG_BIN_HOME:-$HOME/.local/bin}"

rm -f "$APPS_DIR/lockon-flaming-cliffs.desktop"
rm -f "$BIN_DIR/lockon-flaming-cliffs"

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$APPS_DIR" >/dev/null 2>&1 || true
fi
echo "Desktop entry and command removed."

if [[ "$PURGE" == 1 ]]; then
    [[ -d "$DEST" ]] || { echo "Installation directory not found: $DEST"; exit 0; }
    if [[ "$YES" != 1 ]]; then
        printf 'Delete %s and all game files? [y/N] ' "$DEST"
        read -r answer
        [[ "$answer" =~ ^[Yy]$ ]] || { echo "Cancelled."; exit 0; }
    fi
    rm -rf -- "$DEST"
    echo "Removed: $DEST"
else
    echo "Installation kept: $DEST"
    echo "Delete it with: ./uninstall.sh --dest '$DEST' --purge"
fi
