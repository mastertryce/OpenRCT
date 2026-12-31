#!/usr/bin/env bash
set -euo pipefail

# Builds a self-contained, ad-hoc signed "OpenRCT.app" in dist/.
# Requires the Xcode Command Line Tools and Qt 6.7+ (brew install qtbase qtsvg).
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
BUILD_DIR="$ROOT_DIR/build/macos"
APP="$ROOT_DIR/dist/OpenRCT.app"

QMAKE="${QMAKE:-$(command -v qmake6 || command -v qmake || true)}"
if [[ -z "$QMAKE" ]]; then
    echo "Error: qmake not found. Install Qt 6 with: brew install qtbase qtsvg" >&2
    exit 1
fi
MACDEPLOYQT="$("$QMAKE" -query QT_HOST_BINS)/macdeployqt"
QT_LIBS="$("$QMAKE" -query QT_INSTALL_LIBS)"

echo "==> Compiling..."
mkdir -p "$BUILD_DIR"
(
    cd "$BUILD_DIR"
    "$QMAKE" "$ROOT_DIR/openrct.pro"
    make -j"$(sysctl -n hw.ncpu)"
)

echo "==> Bundling Qt..."
mkdir -p "$ROOT_DIR/dist"
rm -rf "$APP"
cp -R "$BUILD_DIR/openrct.app" "$APP"
"$MACDEPLOYQT" "$APP" -libpath="$QT_LIBS"
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"

echo "✅ $APP"
