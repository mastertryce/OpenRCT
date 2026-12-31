#!/usr/bin/env bash
set -euo pipefail

# Builds a maximally compatible x86_64 AppImage (glibc 2.35 / Ubuntu 22.04 base) using Docker.
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"

echo "==> Building Ubuntu 22.04 AppImage builder image..."
docker build --network=host -f "$SCRIPT_DIR/Dockerfile.appimage" -t openrct-appimage-builder "$ROOT_DIR"

echo "==> Compiling & packaging universal OpenRCT-x86_64.AppImage..."
mkdir -p "$ROOT_DIR/dist"
docker run --rm --network=host -v "$ROOT_DIR:/src" openrct-appimage-builder

echo "✅ Universal AppImage ready at: $ROOT_DIR/dist/OpenRCT-x86_64.AppImage"
