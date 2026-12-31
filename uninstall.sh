#!/usr/bin/env bash
set -euo pipefail

PREFIX="${PREFIX:-$HOME/.local}"
BIN_DIR="$PREFIX/bin"
APP_DIR="$PREFIX/share/applications"
ICON_DIR="$PREFIX/share/icons/hicolor/scalable/apps"

echo "==> Uninstalling OpenRCT from $PREFIX"
rm -f "$BIN_DIR/openrct" "$BIN_DIR/rct-power-control"
rm -f "$APP_DIR/openrct.desktop" "$APP_DIR/rct-power-control.desktop"
rm -f "$ICON_DIR/openrct.svg" "$ICON_DIR/rct-power-control.svg"

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$APP_DIR" 2>/dev/null || true
fi

echo "✅ OpenRCT removed. (Your backups in ~/.local/share/OpenRCT/ were preserved.)"
