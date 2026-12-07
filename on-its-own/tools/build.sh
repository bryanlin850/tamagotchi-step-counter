#!/usr/bin/env bash
# Builds the firmware with arduino-cli and writes, in build/:
#   catwalk_egg.ino.bin, .bootloader.bin, .partitions.bin  the parts, for an update that keeps the cat
#   egg.bin                                                 all of them in one image for offset 0x0
#
#   tools/build.sh            from the on-its-own folder, or anywhere
#
# Needs arduino-cli with the esp32 core and the two libraries (README.md, "Build it").
set -euo pipefail
cd "$(dirname "$0")/.."

FQBN="esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PSRAM=opi,PartitionScheme=custom"
OUT=build
mkdir -p "$OUT"

arduino-cli compile --fqbn "$FQBN" --build-property "tools.ctags.pattern=/usr/bin/true" \
  --output-dir "$OUT" catwalk_egg

DATA="$(arduino-cli config get directories.data)"
ESPTOOL="$(ls -d "$DATA"/packages/esp32/tools/esptool_py/*/esptool 2>/dev/null | sort -V | tail -1)"
if [ -z "$ESPTOOL" ]; then
  echo "esptool not found under $DATA/packages/esp32/tools/esptool_py" >&2
  exit 1
fi
"$ESPTOOL" --chip esp32s3 merge-bin -o "$OUT/egg.bin" --flash-mode keep --flash-freq keep --flash-size 16MB \
  0x0 "$OUT/catwalk_egg.ino.bootloader.bin" \
  0x8000 "$OUT/catwalk_egg.ino.partitions.bin" \
  0x10000 "$OUT/catwalk_egg.ino.bin"
echo "Firmware $(sed -n 's/^#define FIRMWARE_VERSION "\(.*\)"/\1/p' catwalk_egg/config.h): $OUT/egg.bin"
