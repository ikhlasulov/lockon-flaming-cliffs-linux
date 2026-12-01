#!/usr/bin/env bash
# Удаляет ярлык и (по желанию) всю установку.
set -euo pipefail

DEST="${1:-$HOME/Games/LockOn}"

rm -f "$HOME/.local/share/applications/lockon-flaming-cliffs.desktop"
rm -f "$HOME/.local/bin/lockon-flaming-cliffs"
command -v update-desktop-database >/dev/null && update-desktop-database "$HOME/.local/share/applications" >/dev/null 2>&1 || true
echo "Ярлыки удалены."

if [[ "${2:-}" == "--purge" ]]; then
    if [[ -d "$DEST" ]]; then
        rm -rf "$DEST"
        echo "Удалено: $DEST"
    fi
else
    echo "Папка установки оставлена: $DEST (удалить: $0 $DEST --purge)"
fi
