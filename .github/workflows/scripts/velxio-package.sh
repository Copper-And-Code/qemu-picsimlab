#!/usr/bin/env bash
# Package what Velxio loads from prebuilt/qemu/: the two libraries (debug
# info stripped) and the ESP32 ROMs, with the commit they come from.
set -euo pipefail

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
cp COPYING "$OUT/"
{
    echo "Built from ${GITHUB_SERVER_URL:-https://github.com}/${GITHUB_REPOSITORY:-Copper-And-Code/qemu-picsimlab}"
    echo "commit $(git rev-parse HEAD) ($VERSION)"
    echo "GPL-2.0 (COPYING); the ESP32 ROMs are Espressif's, as shipped in pc-bios/."
    echo
    echo "Runtime libraries:"
    ldd "$OUT/libqemu-xtensa.so" | awk '{print "  " $1}'
} > "$OUT/SOURCE.txt"

tar -C dist -czf "dist/$NAME.tar.gz" "$NAME"
(cd dist && sha256sum "$NAME.tar.gz" > SHA256SUMS)
rm -rf "$OUT"
ls -la dist
cat dist/SHA256SUMS
