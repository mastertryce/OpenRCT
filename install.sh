#!/usr/bin/env bash
set -euo pipefail

# OpenRCT - Linux Installer (build from source or install prebuilt binary/AppImage)
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PREFIX="${PREFIX:-$HOME/.local}"
BIN_DIR="$PREFIX/bin"
APP_DIR="$PREFIX/share/applications"
ICON_DIR="$PREFIX/share/icons/hicolor/scalable/apps"

echo "==> Installing OpenRCT to $PREFIX"
mkdir -p "$BIN_DIR" "$APP_DIR" "$ICON_DIR"

# 1. If a prebuilt AppImage exists next to this script, offer/use it with --appimage
if [[ "${1:-}" == "--appimage" ]]; then
    APPIMAGE="$(find "$SCRIPT_DIR/dist" "$SCRIPT_DIR" -maxdepth 2 -name "OpenRCT*.AppImage" 2>/dev/null | head -n 1 || true)"
    if [[ -z "$APPIMAGE" ]]; then
        echo "Error: No AppImage found. Run ./packaging/appimage/build-appimage.sh first." >&2
        exit 1
    fi
    install -m 755 "$APPIMAGE" "$BIN_DIR/openrct"
else
    # 2. Build natively with qmake6
    if ! command -v qmake6 >/dev/null 2>&1; then
        echo "Error: qmake6 not found. Install Qt6 dev packages (e.g. qt6-base qt6-svg on Arch, qt6-base-dev libqt6svg6-dev on Ubuntu/Debian) or run: ./install.sh --appimage" >&2
        exit 1
    fi
    BUILD_DIR="$SCRIPT_DIR/build/app"
    mkdir -p "$BUILD_DIR"
    (
        cd "$BUILD_DIR"
        qmake6 "$SCRIPT_DIR/openrct.pro"
        make -j"$(nproc)"
    )
    install -m 755 "$BUILD_DIR/openrct" "$BIN_DIR/openrct"
fi

# 3. Install icon and .desktop launcher
install -m 644 "$SCRIPT_DIR/resources/openrct.svg" "$ICON_DIR/openrct.svg"
cat > "$APP_DIR/openrct.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=OpenRCT
GenericName=Photovoltaik- & Speicher-Steuerung
Comment=OpenRCT – Native Qt6 Desktop-App für RCT Power Wechselrichter und Batteriespeicher
Exec=$BIN_DIR/openrct
Icon=openrct
Terminal=false
Categories=Utility;System;Monitor;Qt;KDE;
Keywords=OpenRCT;RCT;Power;PV;Solar;Photovoltaik;Batterie;Wechselrichter;
StartupWMClass=openrct
EOF

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$APP_DIR" 2>/dev/null || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -f -t "$PREFIX/share/icons/hicolor" 2>/dev/null || true
fi

echo "✅ OpenRCT installed!"
echo "   Binary:   $BIN_DIR/openrct"
echo "   Launcher: $APP_DIR/openrct.desktop"
