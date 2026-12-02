#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Create a desktop entry and a ~/.local/bin wrapper.
set -euo pipefail

DEST="${1:?missing installation directory}"
ICON_SRC="${2:-$DEST/icon.png}"

APPS_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
BIN_DIR="${XDG_BIN_HOME:-$HOME/.local/bin}"
mkdir -p "$APPS_DIR" "$BIN_DIR"

if [[ -f "$ICON_SRC" ]]; then
    cp -f "$ICON_SRC" "$DEST/icon.png"
fi
ICON_PATH="$DEST/icon.png"
[[ -f "$ICON_PATH" ]] || ICON_PATH="applications-games"

cat > "$APPS_DIR/lockon-flaming-cliffs.desktop" <<EOF
[Desktop Entry]
Name=Lock On: Горячие скалы
Name[en]=Lock On: Flaming Cliffs
GenericName=Авиасимулятор
GenericName[en]=Flight simulator
Comment=Lock On: Горячие скалы 1.1 через Wine и DXVK
Comment[en]=Lock On: Flaming Cliffs 1.1 through Wine and DXVK
Exec=$DEST/run.sh
TryExec=$DEST/run.sh
Path=$DEST
Type=Application
Categories=Game
Keywords=flight;simulator;aviation;LockOn;Flaming Cliffs;
StartupNotify=true
Icon=$ICON_PATH
EOF

cat > "$BIN_DIR/lockon-flaming-cliffs" <<EOF
#!/usr/bin/env bash
exec "$DEST/run.sh" "\$@"
EOF
chmod +x "$BIN_DIR/lockon-flaming-cliffs"

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$APPS_DIR" >/dev/null 2>&1 || true
fi

echo "  desktop entry: $APPS_DIR/lockon-flaming-cliffs.desktop"
echo "  command:       $BIN_DIR/lockon-flaming-cliffs"
