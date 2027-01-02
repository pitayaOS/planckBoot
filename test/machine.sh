#!/bin/bash
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
# machine.sh: the FAT reader (fat.c) on file systems that macOS makes, then on damaged ones; the unique-chip-id of a serial number (machine.c)
. "$(dirname "$0")/common.sh"; "${cc[@]}" -o "$T/t" "$H/machine-test.c" "$H/../fat.c" "$H/../machine.c"; t() { { "$T/t" "$@" 2>&1 || true; } | head -3; }
python3 -B - "$T/long" <<'P'
import sys; open(sys.argv[1], "wb").write(b"".join(b"%07d\n" % i for i in range(61 * 1024)) + b"end")
P
for kind in "32 64 1" "32 300 8" "16 64 4"; do # FAT, MB, sectors in a cluster
    read -r bits size per <<< "$kind"; f=$T/$bits-$size.img; what="FAT$bits, $size MB"; truncate -s "${size}m" "$f"; attach "$f" -nomount; newfs_msdos -F "$bits" -c "$per" -v FIRMWARE "$dev" > /dev/null 2>&1; detach; is "$what, empty" "$(t file "$f")" "no file"
    attach "$f" -nobrowse -mountpoint "$T/m"; for i in $(seq 1 $((bits == 16 ? 20 : 60))); do echo x > "$T/m/a long name to fill the folder $i.txt"; done; mkdir "$T/m/machine"; echo deleted > "$T/m/gone.txt"; rm "$T/m/gone.txt"; : > "$T/m/empty.txt"
    printf '# planckBoot\nsettings=chip\n' > "$T/planck.txt"; cp "$T/planck.txt" "$T/m/"
    printf 'the second file' > "$T/m/recovery.img"
    for l in s2 26C91 25B5062e; do mkdir "$T/m/$l"; printf "of $l" > "$T/m/$l/password.img"; echo "long of $l" > "$T/m/$l/a longer name.txt"; done; printf 'of none' > "$T/m/password.img"; : > "$T/m/nofolder"; mkdir "$T/m/s2/deep" "$T/m/s3"; echo x > "$T/m/s2/deep/inner.txt"; mkdir "$T/m/gone2"; rmdir "$T/m/gone2"
    for i in $(seq 1 $((bits == 16 ? 150 : 90))); do echo x > "$T/m/26C91/one of many names in a folder $i.txt"; done; printf 'the last one' > "$T/m/26C91/last.img"; cp "$T/long" "$T/m/26C91/long.bin"
    mkdir "$T/m/a-folder-of-a-long-name"; echo x > "$T/m/gone-for-good.long"; echo x > "$T/m/taken-away-and-made-again.x"; rm "$T/m/gone-for-good.long" "$T/m/taken-away-and-made-again.x"
    for l in brcmfmac43455-sdio.bin.old brcmfmac43455-sdio.bin brcmfmac43455-sdio.clm_blob brcmfmac43455-sdio.txt BCM4345C0.hcd thirteen-long of-twenty-six-letters-in-it taken-away-and-made-again.x; do tr 'A-Z' 'a-z' <<< "$l" > "$T/m/$l"; done
    python3 -B - "$T/long" "$T/m" <<'P'
import os, sys                                  # two files by turns, so that each lies in many pieces
b = open(sys.argv[1], "rb").read(); f, g = (open(f"{sys.argv[2]}/{n}", "wb", 0) for n in ("long.bin", "other.bin"))
for i in range(0, len(b), 16384):
    for x in (f, g): x.write(b[i:i + 16384]); os.fsync(x.fileno())
P
    detach; is "$what, a file in a full folder" "$(t file "$f")" "27 bytes"; is "$what, taken out" "$(t copy "$f" "PLANCK  TXT" 1024 "$T/out")" "27 bytes"; same "$what, the same bytes" "$T/out" "$T/planck.txt"
    for l in "brcmfmac43455-sdio.bin" "BRCMFMAC43455-SDIO.CLM_BLOB" "BCM4345C0.hcd" "thirteen-long" "of-twenty-six-letters-in-it" "taken-away-and-made-again.x"; do is "$what, a long name: $l" "$(t copy "$f" "$l" 99 "$T/out"), $(head -1 "$T/out")" "$((${#l} + 1)) bytes, $(tr 'A-Z' 'a-z' <<< "$l")"; done
    is "$what, long names that are not there" "$(for l in brcmfmac43455-sdio.bi brcmfmac43455-sdio.bin2 "$(printf 'x%.0s' {1..65})" gone-for-good.long a-folder-of-a-long-name; do t copy "$f" "$l" 99 "$T/out"; done | sort | uniq -c | tr -s ' ')" " 5 no file"
    is "$what, a file in a folder" "$(for l in s2 S2 26C91 26c91 25B5062e 25b5062E; do t copy "$f" "$l/PASSWORDIMG" 99 "$T/out" > /dev/null; printf '%s, ' "$(cat "$T/out")"; done)" "of s2, of s2, of 26C91, of 26C91, of 25B5062e, of 25B5062e, "
    is "$what, by its long name, and one behind many others" "$(t copy "$f" "s2/a longer name.txt" 99 "$T/out"), $(t copy "$f" "26C91/LAST    IMG" 99 "$T/out"), $(cat "$T/out")" "11 bytes, 12 bytes, the last one"; is "$what, a long one in a folder" "$(t large "$f" "26C91/LONG    BIN" 500000 "$T/out")" "$(stat -f %z "$T/long") bytes"; same "$what, the same bytes" "$T/out" "$T/long"
    is "$what, without the folder it is the one beside it" "$(t copy "$f" PASSWORDIMG 99 "$T/out"), $(cat "$T/out")" "7 bytes, of none"
    is "$what, no such folder, an empty one, a file in its place, a deleted one, one inside of another, no name, a name too long, no file's name, two folders" "$(for l in s4/PASSWORDIMG s3/PASSWORDIMG nofolder/PASSWORDIMG gone2/PASSWORDIMG deep/inner.txt /PASSWORDIMG 123456789/PASSWORDIMG s2/ s2/deep/inner.txt; do t copy "$f" "$l" 99 "$T/out"; done | sort | uniq -c | tr -s ' ')" " 9 no file"
    is "$what, recovery.img, for which macOS writes a short name alone" "$(t large "$f" RECOVERYIMG 99 "$T/out"), $(cat "$T/out")" "15 bytes, the second file"
    n=$(stat -f %z "$T/long"); is "$what, a long file in pieces" "$(t copy "$f" "LONG    BIN" "$n" "$T/out")" "$n bytes"; same "$what, the same bytes" "$T/out" "$T/long"; is "$what, room for one byte less" "$(t copy "$f" "LONG    BIN" $((n - 1)) "$T/out")" "too long"
    is "$what, the same in one go" "$(t large "$f" "LONG    BIN" "$n" "$T/out")" "$n bytes"; same "$what, the same bytes" "$T/out" "$T/long"; is "$what, small and empty files, none, and room for one byte less" "$(t large "$f" "PLANCK  TXT" 27 "$T/out"), $(t large "$f" "EMPTY   TXT" 0 "$T/out"), $(t large "$f" gone-for-good.long 99 "$T/out"), $(t large "$f" "LONG    BIN" $((n - 1)) "$T/out")" "27 bytes, 0 bytes, no file, too long"
    if [ "$per" = 8 ]; then is "$what, as a disk of its own" "$(t runs "$f" "LONG    BIN" "$n" "$T/out")" "$n bytes"; same "$what, the same bytes" "$T/out" "$T/long"; is "$what, small and empty files, and none" "$(t runs "$f" "PLANCK  TXT" 27 "$T/out"), $(t runs "$f" "EMPTY   TXT" 0 "$T/out"), $(t runs "$f" gone-for-good.long 99 "$T/out")" "27 bytes, 0 bytes, no file"
    else is "$what, as a disk of its own: not with such clusters" "$(t runs "$f" "LONG    BIN" "$n" "$T/out")" "small clusters"; fi
    is "$what, an empty file" "$(t copy "$f" "EMPTY   TXT" 0 "$T/out")" "0 bytes"; is "$what, a folder, a deleted file and the volume's own name are no files" "$(t copy "$f" "MACHINE    " 99 "$T/out"), $(t copy "$f" "GONE    TXT" 99 "$T/out"), $(t copy "$f" "FIRMWARE   " 99 "$T/out")" "no file, no file, no file"
done
# ---- a file in more pieces than there is room for, and bad chains, for what reads a file as a disk ----
f=$T/32-300; python3 -B "$H/chain.py" "$f.img" "LONG    BIN" pieces > "$T/n"; for c in "5 0xfffffff" "5 0" "5 1" "5 0xffffff0"; do read -r which new <<< "$c"; cp "$f.img" "$T/x.img"; python3 -B "$H/chain.py" "$T/x.img" "LONG    BIN" "$which" "$new"; t runs "$T/x.img" "LONG    BIN" 1000000 "$T/out"; done | sort | uniq -c | tr -s ' ' > "$T/all"; is "as a disk: four bad chains" "$(cat "$T/all")" " 4 damaged"
"${cc[@]}" -DFEW -o "$T/few" "$H/machine-test.c" "$H/../fat.c" "$H/../machine.c"; is "as a disk: a file in more pieces than there is room for" "$("$T/few" runs "$f.img" "LONG    BIN" 1000000 "$T/out")" "in too many pieces"
# ---- chains that are not as they should be ----
for f in 32-64 16-64; do
    n=$(python3 -B "$H/chain.py" "$T/$f.img" "LONG    BIN" pieces); [ "$n" -ge 20 ] && echo "right: FAT${f%-*}: the long file really lies in many pieces ($n)" || { echo "WRONG: FAT${f%-*}: the long file lies in $n pieces only, so this proves little"; bad=1; }
    while read -r which new want what; do [ "$f" = 32-64 ] || [ "$which" != high ] || continue; cp "$T/$f.img" "$T/x.img"; python3 -B "$H/chain.py" "$T/x.img" "LONG    BIN" "$which" "$new"; is "FAT${f%-*}: $what" "$(t copy "$T/x.img" "LONG    BIN" 1000000 "$T/out"), $(t large "$T/x.img" "LONG    BIN" 1000000 "$T/out")" "${want/_/ }, ${want/_/ }"; done <<'E'
5 0xfffffff damaged a chain that ends before the file does
5 0 damaged a chain that goes on in an empty cluster
5 1 damaged a chain that goes on in no cluster
5 0xffffff0 damaged a chain that goes on behind the end
high 0 499715_bytes the four highest bits of a number do not count
E
done
is "a file system that says more than its partition holds" "$(PART=$((60 << 20)) t file "$T/32-64.img"), $(PART=$((60 << 20)) t copy "$T/32-64.img" "LONG    BIN" 500000 "$T/out")" "27 bytes, 499715 bytes"; is "a file behind the partition" "$(PART=1100000 t copy "$T/32-64.img" "LONG    BIN" 500000 "$T/out")" "damaged"; is "a partition that ends before the files begin" "$(PART=4096 t file "$T/32-64.img")" "damaged"
truncate -s 1m "$T/zero"; is "no file system" "$(t file "$T/zero")" "no FAT"; head -c 1000 "$T/zero" > "$T/short"; is "a drive that does not read" "$(t file "$T/short")" "not read"
# The way in which it is made may never change: a board would become another machine
for s in 0123456789abcdef 10000000ABCDEF01 12345678; do is "ID of the serial number $s" "$(t own "$s")" "$(python3 -I -c 'import hashlib, sys; print("%016x" % int.from_bytes(hashlib.sha256(b"unique-chip-id of a board, 1\0" + sys.argv[1].lower().encode()).digest()[:8], "little"))' "$s")"; done
one() { local f; for f in 32-64 16-64 32-300; do HARM=$1 "$T/t" copy "$T/$f.img" "LONG    BIN" 500000 "$T/out$1" > "$T/o$1" 2>&1 && HARM=$1 "$T/t" large "$T/$f.img" "LONG    BIN" 500000 "$T/out$1" > "$T/o$1" 2>&1 && HARM=$1 "$T/t" file "$T/$f.img" > "$T/o$1" 2>&1 && HARM=$1 "$T/t" copy "$T/$f.img" "26C91/LAST    IMG" 99 "$T/out$1" > "$T/o$1" 2>&1 || { echo "WRONG: damaged $f, seed $1"; head -5 "$T/o$1"; return 1; }; done; rm -f "$T/out$1" "$T/o$1"; }
harm "damaged file systems, no bad access" 400 one; end
