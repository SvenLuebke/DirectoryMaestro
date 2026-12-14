#!/usr/bin/env bash
# Builds the Directory Maestro .deb package (Debian 13 or newer: needs Qt 6.5+; Ubuntu 24.04's Qt 6.4 is too old).
#   packaging/build-deb.sh [--deps] [--install]
#     --deps     first install the build packages with apt (asks for the sudo password)
#     --install  afterwards install the new package with apt (sudo)
#   DIRMAESTRO_7ZIP_SOURCE=<unpacked 7-Zip source>  use it instead of downloading the 7-Zip headers
# The build folder is ~/.cache/directorymaestro-deb (outside the source, fast also when the source is on
# /mnt/c or /mnt/d in WSL); the .deb is copied to <source>/packages/.
set -euo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${DIRMAESTRO_DEB_BUILD:-$HOME/.cache/directorymaestro-deb}"
OUT="$SRC/packages"
DEPS=0; INSTALL=0
for a in "$@"; do
    case "$a" in
        --deps) DEPS=1 ;;
        --install) INSTALL=1 ;;
        *) echo "usage: $0 [--deps] [--install]" >&2; exit 2 ;;
    esac
done

if [ "$DEPS" = 1 ]; then
    sudo apt-get update
    # the SVG image plugin: its own package on Debian 13, part of libqt6svg6 on Ubuntu 24.04
    SVG=qt6-svg-plugins
    apt-cache show "$SVG" >/dev/null 2>&1 || SVG=libqt6svg6
    # qt6-tools-dev + qt6-l10n-tools: the German translation (lrelease); dpkg-dev + file: cpack's Depends
    sudo apt-get install -y --no-install-recommends \
        build-essential cmake ninja-build pkg-config dpkg-dev file ca-certificates \
        qt6-base-dev qt6-declarative-dev qt6-tools-dev qt6-l10n-tools qt6-tools-dev-tools \
        libssh-dev "$SVG" 7zip
fi

for tool in cmake ninja g++ dpkg-shlibdeps file; do
    command -v "$tool" >/dev/null || { echo "missing: $tool  (run with --deps)" >&2; exit 1; }
done

cmake -S "$SRC" -B "$BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DDIRMAESTRO_BUILD_TESTS=OFF \
    -DDIRMAESTRO_DIST_DIR= \
    ${DIRMAESTRO_7ZIP_SOURCE:+"-DDIRMAESTRO_7ZIP_SOURCE=$DIRMAESTRO_7ZIP_SOURCE"}
cmake --build "$BUILD" --parallel
(cd "$BUILD" && cpack -G DEB)

mkdir -p "$OUT"
DEB="$(ls -t "$BUILD"/directorymaestro_*.deb | head -n1)"
cp -f "$DEB" "$OUT/"
echo
echo "Package: $OUT/$(basename "$DEB")"
dpkg-deb --info "$DEB" | sed -n '/Package:/,$p'

if [ "$INSTALL" = 1 ]; then
    sudo apt-get install -y --reinstall "$OUT/$(basename "$DEB")"
    echo "Installed: start it from the menu (Directory Maestro) or with: directorymaestro"
fi
