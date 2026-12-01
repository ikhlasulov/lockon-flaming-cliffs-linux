#!/usr/bin/env bash
# Создаёт ярлык в меню приложений и команду ~/.local/bin/lockon-flaming-cliffs.
set -euo pipefail

DEST="${1:?Укажите каталог установки}"
ICON_SRC="${2:-$DEST/icon.png}"
APPS_DIR="${HOME}/.local/share/applications"
BIN_DIR="${HOME}/.local/bin"
mkdir -p "$APPS_DIR" "$BIN_DIR"

[[ -f "$ICON_SRC" ]] && cp -f "$ICON_SRC" "$DEST/icon.png" || true
ICON_PATH="$DEST/icon.png"
[[ -f "$ICON_PATH" ]] || ICON_PATH="ru.linux_gaming.PortProton"

cat > "$APPS_DIR/lockon-flaming-cliffs.desktop" <<EOF
[Desktop Entry]
Name=Lock On: Горячие скалы
Name[en]=Lock On: Flaming Cliffs
GenericName=Авиасимулятор
GenericName[en]=Flight simulator
Comment=Авиасимулятор (Flaming Cliffs 1.1, 1C) — Wine 9.21 + DXVK
Comment[en]=Flight simulator (Flaming Cliffs 1.1, 1C) — Wine 9.21 + DXVK
Exec=$DEST/run.sh
Type=Application
Categories=Game
StartupNotify=true
Icon=$ICON_PATH
EOF

cat > "$BIN_DIR/lockon-flaming-cliffs" <<EOF
#!/usr/bin/env bash
exec "$DEST/run.sh" "\$@"
EOF
chmod +x "$BIN_DIR/lockon-flaming-cliffs" "$APPS_DIR/lockon-flaming-cliffs.desktop"

command -v update-desktop-database >/dev/null && update-desktop-database "$APPS_DIR" >/dev/null 2>&1 || true
echo "  ярлык: $APPS_DIR/lockon-flaming-cliffs.desktop"
echo "  команда: $BIN_DIR/lockon-flaming-cliffs"
