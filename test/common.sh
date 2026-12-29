# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
# common.sh: what the tests in the shell share: a folder of their own, $T, that goes away at the end, disk images in it, which are then detached, too, building a test program with the compiler's checks for bad accesses, and saying "right" or "WRONG"
set -eEuo pipefail; H=$(cd "$(dirname "$0")" && pwd); bad=0; dev=; raw=(-imagekey diskimage-class=CRawDiskImage)
# $T goes away at the end with all that is in it: so it has to be a folder that mktemp has just made, and nothing else; without one the test ends here
T=$(mktemp -d "${TMPDIR:-/tmp}/planckBoot-XXXXXX") || { echo "WRONG: no temporary folder"; exit 2; }; [ -n "$T" ] && [ -d "$T" ] || { echo "WRONG: no temporary folder"; exit 2; }
T=$(cd "$T" && pwd -P); case ${T##*/} in planckBoot-??????) ;; *) echo "WRONG: no temporary folder"; exit 2;; esac; mkdir "$T/m"
cc=(clang -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all); [ "$(uname -m)" != arm64 ] || cc+=(-march=armv8-a+crc)
below() { hdiutil info | awk -v t="$1/" '/^image-path/ {ours = index($0, t)} ours && $1 ~ /^\/dev\/disk[0-9]+$/ {print $1; ours = 0}'; } # <folder>: the devices of the disk images that lie in it, and of no other
detach_below() { # <folder>: until there is none any more, or for a while
    local d i none=0; for i in $(seq 20); do d=$(below "$1"); if [ -z "$d" ]; then none=$((none + 1)); [ $none -lt "${2:-1}" ] || return 0; else none=0; for d in $d; do hdiutil detach -quiet "$d" || [ "$i" -lt 3 ] || hdiutil detach -quiet -force "$d"; done; fi; sleep .5; done; }
leave() { # also when it was broken off: what still runs ends first, so that nothing is attached behind our back
    local r=$? p i; set +e; exec 2> /dev/null; trap - EXIT ERR; trap '' HUP INT TERM; for p in $(jobs -p); do kill -- "-$p" 2> /dev/null || kill "$p" 2> /dev/null; done
    for i in $(seq 40); do [ -n "$(jobs -pr)" ] || break; sleep .25; done; for p in $(jobs -pr); do kill -KILL -- "-$p" 2> /dev/null || kill -KILL "$p" 2> /dev/null; done
    detach_below "$T" $((r ? 3 : 1)); rm -rf "$T"; exit $r; }
trap leave EXIT; trap 'exit 1' HUP INT TERM; trap 'echo "WRONG: $(basename "$0"), line $LINENO: a command has failed"' ERR
is() { if [ "$2" = "$3" ]; then echo "right: $1"; else echo "WRONG: $1: $2, not $3"; bad=1; fi; } # <what> <what came> <what should have come>
same() { if cmp "$2" "$3"; then echo "right: $1"; else echo "WRONG: $1: not the same bytes"; bad=1; fi; } # <what> <file> <file>
attach() { # <image> [more for hdiutil]: its device into $dev. Other programs may be busy with disks at the same time, so it is tried again. Once begun it goes to its end, whatever breaks the test off: what is half attached, nobody finds
    local f=$1 i; shift; for i in 1 2 3; do dev=$(trap '' HUP INT TERM; hdiutil attach "${raw[@]}" "$@" "$f" 2> "$T/said" | awk 'NR == 1 {print $1}') || true; [ -z "$dev" ] || return 0; sleep "$i"; done; cat "$T/said"; echo "WRONG: macOS does not attach $f"; exit 1; }
detach() { sync; hdiutil detach -quiet "$dev" || { sleep 2; hdiutil detach -quiet "$dev"; } || { sleep 2; hdiutil detach -quiet -force "$dev"; }; dev=; }
harm() { # <what> <how many> <command>: for each seed from 1 on "<command> <seed>", eight at a time; it answers 1 if something is wrong, and has said so
    local n=$2 k s fine=1 p=(); for k in 1 2 3 4 5 6 7 8; do (trap - EXIT ERR; for ((s = k; s <= n; s += 8)); do "$3" "$s" || exit 1; done) & p+=($!); done
    for k in "${p[@]}"; do wait "$k" || fine=0; done; if [ $fine = 1 ]; then echo "right: $1 ($n)"; else bad=1; fi; }
end() { if [ $bad = 0 ]; then echo "ALL RIGHT"; else echo "NOT RIGHT"; fi; exit $bad; }
