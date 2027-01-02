#!/bin/bash
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
# build.sh <launch.bin to write>: planckBoot itself, for pack.py --loader. The compiler: CC=<another>, usually aarch64-none-elf-gcc (Arm's GNU toolchain; brew install --cask gcc-aarch64-embedded)
set -euo pipefail; H=$(cd "$(dirname "$0")" && pwd); [ $# = 1 ] || { sed -n 4p "$0"; exit 2; }
CC=${CC:-aarch64-none-elf-gcc}; command -v "$CC" > /dev/null || { echo "no $CC: see README.md, Building"; exit 1; }
mkdir -p "$(dirname "$1")"; OUT=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; T=${CC%gcc}
[ ! -d "$OUT" ] || { echo "$OUT is a folder: name the file to write"; exit 1; }
# general registers only and aligned accesses: the MMU is off. one.c has fetch.c in it, and that launch.c, whose entries come first
how=(-Os -ffreestanding -mgeneral-regs-only -mstrict-align -march=armv8-a+crc -fno-pic -Wall -Wextra -Werror -I"$H")
"$CC" "${how[@]}" -std=gnu++20 -fno-exceptions -fno-rtti -fno-threadsafe-statics -c -o "$W/card.o" "$H/card.cpp"
"$CC" "${how[@]}" -std=gnu++20 -fno-exceptions -fno-rtti -fno-threadsafe-statics -c -o "$W/monitor.o" "$H/monitor.cpp"
"$CC" "${how[@]}" -nostdlib -Wl,-T,"$H/launch.ld",--no-warn-rwx-segments,--build-id=none -o "$W/elf" \
    "$H"/{one,stage,board,recovery,hibernate,screen,nvme,apfs,settings,fat,image,machine,boot,before,bare,pcie,nor,partition,panic}.c "$H/secondary.S" "$H/leave.S" "$W/card.o" "$W/monitor.o"
"${T}nm" "$W/elf" | grep -q '^0000000041000000 T _start$' || { echo "_start is not first"; exit 1; }
# the variables have to be in the file, as nobody clears them; the stack ends at 0x41080000 (launch.c)
"${T}readelf" -SW "$W/elf" | awk '$3 ~ /^\.data$/ && $4 != "PROGBITS" {exit 1}' || { echo "its variables are not in the file"; exit 1; }
"${T}objcopy" -O binary "$W/elf" "$W/bin"; size=$(wc -c < "$W/bin" | tr -d ' '); [ "$size" -lt 458752 ] || { echo "too large: its stack ends at 0x41080000"; exit 1; }
mv "$W/bin" "$OUT"; echo "$OUT: $size bytes"
