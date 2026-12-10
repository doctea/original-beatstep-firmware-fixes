#!/bin/sh
# Build the patched BeatStep firmware from Arturia's stock 1.2.0.3 update file.
#
#   ./build.sh path/to/BeatStep_Firmware_Update_1_2_0_3.led [out.led]
#
# Needs: clang, ld.lld, llvm-objcopy, llvm-readelf (LLVM 15+), python3.
# The repacker checks that the input is exactly stock 1.2.0.3 (it must round-trip
# byte-for-byte) and that the result decodes back to the intended image.
set -e
[ -n "$1" ] || { echo "usage: $0 stock_1_2_0_3.led [out.led]" >&2; exit 1; }
abspath() { case "$1" in /*) echo "$1" ;; *) echo "$PWD/$1" ;; esac; }
STOCK=$(abspath "$1")
OUT=$(abspath "${2:-BeatStep_1_2_0_3_patched.led}")
HERE=$(cd "$(dirname "$0")" && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

clang --target=thumbv7m-none-eabi -mcpu=cortex-m3 -mthumb -Os -ffreestanding -fno-builtin \
  -fno-pic -ffunction-sections -fno-unwind-tables -fno-asynchronous-unwind-tables \
  -mllvm -enable-machine-outliner=never -c "$HERE/src/bs_patch.c" -o "$TMP/bs_patch.o"
ld.lld -T "$HERE/src/bs_patch.ld" "$TMP/bs_patch.o" -o "$TMP/bs_patch.elf"

if llvm-readelf -r "$TMP/bs_patch.elf" | grep -q R_ARM; then
  echo "error: unresolved relocations in patch" >&2; exit 1
fi

cd "$HERE/src"
python3 repack2.py "$STOCK" "$TMP/bs_patch.elf" "$OUT"
echo "built $OUT"
