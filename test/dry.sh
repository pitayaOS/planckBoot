#!/bin/bash
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
# dry.sh <program to write> [compiler and its arguments]: builds dry.c, with the functions of fetch.c as they are
set -e; H=$(cd "$(dirname "$0")" && pwd); out=$1; shift; [ $# -gt 0 ] || set -- cc -O1 -march=armv8-a+crc; parts=$(mktemp)
sed -n '/^static int failed(/p; /^static u8 \*value(/,/^}/p; /^static void write(/p; /^static int load(/,/^}/p; /^static int same_text(/p; /^static u32 text(/p; /^static void short_hash(/p; /^static int argument(/,/^}/p; /^static u8 \*drop(/,/^}/p; /^static u8 \*without(/,/^}/p; /^#define OWN_ROOM/p; /^static int trust_lists(/,/^}/p; /^static int same_version(/,/^}/p; /^static int manifest(/,/^}/p; /^static const char \*unfit(/,/^}/p; /^static int macos(/,/^}/p' "$H/../fetch.c" > "$parts"
"$@" -w -DDRY_PARTS="\"$parts\"" -o "$out" "$H/dry.c" "$H"/../{apfs,before,boot,machine,nvme,settings,stage}.c; rm -f "$parts"
