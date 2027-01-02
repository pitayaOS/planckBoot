#!/bin/bash
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
# run.sh [part]...: all tests, or only these, several at the same time; about a minute. At the end "ALL RIGHT", and the exit code 0, only if every check is right
# They need a Mac with Apple's Command Line Tools (xcode-select --install) and nothing else: no Raspberry Pi, no drive, no file of Apple's. What planckBoot reads on a board is made up here, or made by macOS: file systems in disk images, which are attached for a moment and detached again. All that is written lies in one temporary folder, which goes away at the end.
# They run the parts of planckBoot that take bytes and give an answer, on the Mac's own processor and with the compiler's checks for bad accesses. NOT tested here is what talks to the board itself: head.S, counter24.S, launch.c, secondary.S, pcie.c, nor.c, the drive's commands in nvme.c, and one.c and fetch.c, which put the parts together, but for contents() and same_version().
command -v xcode-select > /dev/null && xcode-select -p > /dev/null 2>&1 || { echo "run.sh needs a Mac with Apple's Command Line Tools: xcode-select --install"; exit 2; }
python3 -c 'import sys; sys.exit(sys.version_info < (3, 9))' || { echo "run.sh needs Python 3.9 or newer"; exit 2; }
. "$(dirname "$0")/common.sh"; set -m; export TMPDIR="$T" PYTHONDONTWRITEBYTECODE=1; parts=("$@"); [ $# -gt 0 ] || parts=(stage.py settings.py partition.py boot.py pack-test.py card.sh monitor.sh machine.sh native.sh hibernate.py apfs.sh update.sh)
for p in "${parts[@]}"; do [ -x "$H/$p" ] || { echo "there is no part $p"; exit 2; }; done
for p in "${parts[@]}"; do (SECONDS=0; r=0; "$H/$p" > "$T/$p.log" 2>&1 < /dev/null || r=$?; echo "$r $SECONDS" > "$T/$p.end") & done
for p in "${parts[@]}"; do
    while [ ! -s "$T/$p.end" ] && [ -n "$(jobs -pr)" ]; do sleep .2; done; read -r r seconds < "$T/$p.end" || { r=99; seconds=?; }; echo "== $p"; cat "$T/$p.log"; n=$(grep -c '^right: ' "$T/$p.log" || true); w=$(grep -c '^WRONG' "$T/$p.log" || true)
    if [ "$r" = 0 ] && [ "$w" = 0 ] && [ "$n" -gt 0 ] && [ "$(tail -1 "$T/$p.log")" = "ALL RIGHT" ]; then said="$n checks right"; else said="NOT RIGHT: $n right, $w WRONG, exit code $r"; bad=1; fi; printf '%-14s%s, %s s\n' "$p" "$said" "$seconds" >> "$T/table"
done
echo "== all"; cat "$T/table"; end
