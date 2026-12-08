#!/usr/bin/env bash
# Package what Velxio loads from prebuilt/qemu/: the two libraries (debug
# info stripped) and the ESP32 ROMs, with the commit they come from.
#
# The ROMs are Espressif's, not QEMU's: velxio-roms/ holds their copyright
# notice, what Espressif states of their licence (it gives one for the same
# ROMs as ELF files) and the notices of the third-party software inside them,
# which go into the archive next to the images. Those texts were written for
# the four images whose SHA-256 are in
# velxio-roms/ESP32-ROMS.sha256: an image that changed stops the build here,
# until someone has read its licence again and brought the texts up to date.
set -euo pipefail

ROMS=$(cd "$(dirname "$0")/velxio-roms" && pwd)
(cd pc-bios && sha256sum -c --quiet "$ROMS/ESP32-ROMS.sha256") || {
    echo "An ESP32 ROM image is not the one $ROMS/ESP32-ROMS.txt was written for." >&2
    exit 1
}

# A release is named after its tag; any other build after its commit.
if [[ ${GITHUB_REF_TYPE:-} == tag ]]; then VERSION=$GITHUB_REF_NAME; else VERSION=g$(git rev-parse --short=8 HEAD); fi
NAME=velxio-qemu-esp32-$VERSION-linux-x86_64
OUT=dist/$NAME
rm -rf dist && mkdir -p "$OUT"

for lib in libqemu-xtensa.so libqemu-riscv32.so; do
    strip --strip-debug -o "$OUT/$lib" "build/$lib"
done
cp pc-bios/esp32-v3-rom.bin pc-bios/esp32-v3-rom-app.bin \
   pc-bios/esp32c3-rom.bin pc-bios/esp32s3_rev0_rom.bin "$OUT/"
# Flat, next to the images: Velxio's scripts/fetch-prebuilt.sh copies the
# files of the archive's top directory, one by one.
cp "$ROMS"/ESP32-ROMS* "$OUT/"
cp COPYING "$OUT/"
{
    echo "Built from ${GITHUB_SERVER_URL:-https://github.com}/${GITHUB_REPOSITORY:-Copper-And-Code/qemu-picsimlab}"
    echo "commit $(git rev-parse HEAD) ($VERSION)"
    echo "The libraries: GPL-2.0 (COPYING)."
    echo "The ESP32 ROM images are Espressif's, as shipped in pc-bios/ of espressif/qemu:"
    echo "their copyright notice, and what Espressif states of their licence, are in"
    echo "ESP32-ROMS.txt, with ESP32-ROMS-Apache-2.0.txt, ESP32-ROMS-THIRD-PARTY.txt and"
    echo "ESP32-ROMS-COPYING.NEWLIB.txt."
    echo
    echo "Runtime libraries:"
    ldd "$OUT/libqemu-xtensa.so" | awk '{print "  " $1}'
} > "$OUT/SOURCE.txt"

tar -C dist -czf "dist/$NAME.tar.gz" "$NAME"
(cd dist && sha256sum "$NAME.tar.gz" > SHA256SUMS)
rm -rf "$OUT"
ls -la dist
cat dist/SHA256SUMS
