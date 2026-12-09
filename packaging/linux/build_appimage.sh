#!/usr/bin/env bash
# Build a self-contained Bucharest Lite AppImage.
#
# Unlike the Flatpak driver this does *not* compile the app: it packages an
# existing release build. Configure/build first with
#
#   cmake --preset linux-release
#   cmake --build --preset linux-release --parallel "$(nproc)"
#
# Requires linuxdeploy (with its Qt plugin) and appimagetool somewhere on
# PATH. Both are upstream AppImages:
#
#   linuxdeploy-x86_64.AppImage
#   linuxdeploy-plugin-qt-x86_64.AppImage   (name it linuxdeploy-plugin-qt)
#   appimagetool-x86_64.AppImage
#
# Environment:
#   BL_BUILD_DIR   release build tree (default: build/linux-release)
#   BL_OUT_DIR     output directory (default: repo root)
#   BL_VERSION     version used in the file name (default: 1.11.0)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD_DIR="${BL_BUILD_DIR:-$ROOT/build/linux-release}"
OUT_DIR="${BL_OUT_DIR:-$ROOT}"
VERSION="${BL_VERSION:-1.11.0}"
ARCH="${ARCH:-x86_64}"

EXE="$BUILD_DIR/src/ui/bucharest-lite"
PLUGINS="$BUILD_DIR/plugins"
DESKTOP="$ROOT/bucharest-lite.desktop"
ICON="$ROOT/resources/icons/hicolor/scalable/apps/bucharest-lite.svg"
OUT="$OUT_DIR/BucharestLite-$VERSION-$ARCH.AppImage"

for f in "$EXE" "$DESKTOP" "$ICON"; do
    [[ -e "$f" ]] || { echo "missing: $f" >&2; exit 1; }
done
command -v linuxdeploy >/dev/null || { echo 'linuxdeploy not on PATH' >&2; exit 1; }
command -v appimagetool >/dev/null || { echo 'appimagetool not on PATH' >&2; exit 1; }

WORK="$(mktemp -d "${TMPDIR:-/tmp}"/bl-appimage.XXXXXX)"
APPDIR="$WORK/AppDir"
trap 'rm -rf "$WORK"' EXIT

log() { echo "==> $*"; }

log "Staging app + codec plugins"
install -Dm755 "$EXE" "$APPDIR/usr/bin/bucharest-lite"
for kind in video audio; do
    install -d "$APPDIR/usr/lib/bucharest-lite/plugins/$kind"
    cp "$PLUGINS/$kind"/*.so "$APPDIR/usr/lib/bucharest-lite/plugins/$kind/"
done
install -Dm644 "$DESKTOP" "$APPDIR/usr/share/applications/bucharest-lite.desktop"
install -Dm644 "$ICON" \
    "$APPDIR/usr/share/icons/hicolor/scalable/apps/bucharest-lite.svg"

log "linuxdeploy (deps + Qt plugins)"
# The Qt plugin needs a qmake to extract the plugin set from; Debian/Ubuntu
# ship it as qmake6, which the plugin probes for.
ARCH="$ARCH" linuxdeploy \
    --appdir "$APPDIR" \
    --executable "$APPDIR/usr/bin/bucharest-lite" \
    --desktop-file "$APPDIR/usr/share/applications/bucharest-lite.desktop" \
    --icon-file "$APPDIR/usr/share/icons/hicolor/scalable/apps/bucharest-lite.svg" \
    --plugin qt

log "appimagetool"
mkdir -p "$OUT_DIR"
ARCH="$ARCH" appimagetool --no-appstream "$APPDIR" "$OUT"

log "Wrote $OUT"
