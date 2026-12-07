#!/usr/bin/env bash
# Builds the firmware with arduino-cli and writes, in build/:
#   catwalk_egg.ino.bin, .bootloader.bin, .partitions.bin  the parts
#   egg.bin                                                 all of them in one image for offset 0x0
#
#   tools/build.sh            from the with-the-app folder, or anywhere
#
# Needs arduino-cli with the esp32 core and the three libraries (README.md, "Flashing it").
set -euo pipefail
cd "$(dirname "$0")/.."

FQBN="esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PSRAM=opi,PartitionScheme=custom"
OUT=build
mkdir -p "$OUT"

# The size check is the app slot's, from the sketch's own partition table.
SLOT=$(awk -F, '$1 ~ /^app0/ {gsub(/ /, "", $5); print $5}' catwalk_egg/partitions.csv)
arduino-cli compile --fqbn "$FQBN" --build-property "tools.ctags.pattern=/usr/bin/true" \
  --build-property "upload.maximum_size=$((SLOT))" --output-dir "$OUT" catwalk_egg

DATA="$(arduino-cli config get directories.data)"
ESPTOOL="$(ls -d "$DATA"/packages/esp32/tools/esptool_py/*/esptool 2>/dev/null | sort -V | tail -1)"
BOOT_APP0="$(ls "$DATA"/packages/esp32/hardware/esp32/*/tools/partitions/boot_app0.bin 2>/dev/null | sort -V | tail -1)"
if [ -z "$ESPTOOL" ] || [ -z "$BOOT_APP0" ]; then
  echo "esptool or boot_app0.bin not found under $DATA/packages/esp32" >&2
  exit 1
fi
# boot_app0.bin goes where the table has otadata: it says to start from the first app slot.
"$ESPTOOL" --chip esp32s3 merge-bin -o "$OUT/egg.bin" --flash-mode keep --flash-freq keep --flash-size 16MB \
  0x0 "$OUT/catwalk_egg.ino.bootloader.bin" \
  0x8000 "$OUT/catwalk_egg.ino.partitions.bin" \
  0xe000 "$BOOT_APP0" \
  0x10000 "$OUT/catwalk_egg.ino.bin"
echo "Firmware $(sed -n 's/^#define FIRMWARE_VERSION "\(.*\)"/\1/p' catwalk_egg/config.h): $OUT/egg.bin"
