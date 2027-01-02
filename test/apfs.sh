#!/bin/bash
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
# apfs.sh: the APFS reader (apfs.c) and the partition table (gpt_find() in nvme.c): macOS makes a container with volumes and files of many kinds, gpt.py puts it onto a drive with other partitions, and what apfs.c reads there is compared with the same files here; then damaged ones
. "$(dirname "$0")/common.sh"; "${cc[@]}" -Wno-unused-function -o "$T/t" "$H/apfs-test.c" "$H/../apfs.c" "$H/../nvme.c"; mkdir "$T/want" "$T/exact"; t() { { "$T/t" "$@" 2>&1 || true; } | head -8; }
container() { # the APFS container on $dev, into $con
    con=; for _ in $(seq 40); do con=$(diskutil info -plist "$dev" 2> /dev/null | plutil -extract APFSContainerReference raw - 2> /dev/null) && [ -n "$con" ] && return 0; sleep .5; done; echo "WRONG: macOS finds no container on $dev"; exit 1; }
volume() { # <name>: its device
    diskutil apfs list "$con" | awk -v n="$1" '/APFS Volume Disk/ {match($0, /disk[0-9]+s[0-9]+/); d = substr($0, RSTART, RLENGTH)} index($0, "Name:") && index($0, " " n " (") {print d; exit}'; }
open_() { local d i; for i in $(seq 40); do d=$(volume "$1"); [ -z "$d" ] || break; sleep .5; done; diskutil quiet mount nobrowse -mountPoint "$T/m" "$d"; } # <name>: mounts it
close_() { sync; diskutil quiet unmount "$T/m" || { sleep 2; diskutil quiet unmount force "$T/m"; }; }

# ---- two containers: one with nothing but a volume of another name, and the one that is meant ----
truncate -s 64m "$T/other.img"; attach "$T/other.img" -nomount; newfs_apfs -v iSCPreboot "$dev" > /dev/null; detach; truncate -s 3g "$T/mac.img"; attach "$T/mac.img" -nomount; newfs_apfs -v Update "$dev" > /dev/null; container
newfs_apfs -A -e -v Exact "$con" > /dev/null; newfs_apfs -A -E -S "made up" -v Locked "$con" > /dev/null; add() { diskutil quiet apfs addVolume "$con" APFS "$@" -nomount > /dev/null; }; add Data -role D; add "Macintosh HD" -role S -groupWith "$(volume Data)"; add Preboot -role B
group=$(diskutil info -plist "$(volume "Macintosh HD")" | plutil -extract APFSVolumeGroupID raw -)

# ---- the files: on the volume and, the same ones, in $T/want ----
cat > "$T/fill.py" <<'P'
import ctypes, os, shutil, struct, subprocess, sys, zlib
def data(name, n): b = b"".join(b"%s %07d\n" % (name.encode()[:20], i) for i in range(n // 9 + 1)); return b[:n]
def put(folder, path, b): os.makedirs(os.path.dirname(f"{folder}/{path}"), exist_ok=True); open(f"{folder}/{path}", "wb").write(b)
def pack(path, b):                              # a file that macOS keeps compressed, in an attribute: "fpmc", 3 for zlib, its size
    open(path, "wb").close(); a = b"fpmc" + struct.pack("<IQ", 3, len(b)) + zlib.compress(b); c = ctypes.CDLL(None); c.setxattr.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_size_t, ctypes.c_uint32, ctypes.c_int]
    if c.setxattr(path.encode(), b"com.apple.decmpfs", a, len(a), 0, 0x20): sys.exit("no attribute for a compressed file")
    os.chflags(path, 0x20)
    if open(path, "rb").read() != b: sys.exit("macOS does not read the compressed file")
turn, volume, want = sys.argv[1:]; both = lambda path, b: (put(volume, path, b), put(want, path, b)); there = lambda p: f"{volume}/{p}"
if turn == "first":
    for n in (0, 1, 4095, 4096, 4097, 100000): both(f"sizes/{n}", data(f"size {n}", n))
    both("Folder With Capitals/A long name with blanks and Capitals.TXT", b"capitals\n"); both("a/b/c/d/e/f/g/h/i/deep", b"deep\n"); both("a/b/c/deep", b"not so deep\n"); both("x" * 255, b"the longest name\n")
    for i in range(3000): both(f"many/file number {i}", b"%d\n" % i)
    b = data("large", 24 << 20); open(f"{want}/large", "wb").write(b); open(there("large"), "wb").write(b)      # every second part of a file that shares its blocks with another is written once more: macOS has to put each at a new place, so the file lies in many pieces
    subprocess.run(["cp", "-c", there("large"), there("other")], check=True)
    with open(there("large"), "r+b", 0) as big:
        for i in range(0, len(b), 131072): big.seek(i); big.write(b[i:i + 65536])
        os.fsync(big.fileno())
    os.unlink(there("other"))
    for f in (volume, want):                    # holes: at the beginning, in the middle, at the end
        with open(f"{f}/holes", "wb") as g: g.seek(1 << 20); g.write(b"one"); g.seek(5 << 20); g.write(b"two"); g.truncate(9 << 20)
        with open(f"{f}/nothing but a hole", "wb") as g: g.truncate(3 << 20)
    both("clone of", data("clone", 1 << 20)); subprocess.run(["cp", "-c", there("clone of"), there("clone")], check=True); shutil.copy(f"{want}/clone of", f"{want}/clone")
    for f in (volume, want):
        with open(f"{f}/clone", "r+b") as g: g.seek(300000); g.write(b"changed" * 3000)
    both("two names", b"one file\n"); os.link(there("two names"), there("a/second name")); shutil.copy(f"{want}/two names", f"{want}/a/second name")
    both("plain", data("plain", 200000)); pack(there("packed"), data("packed", 3000)); os.symlink("plain", there("link")); both("will go", b"gone\n"); both("will change", data("old", 50000)); both("will be renamed", b"renamed\n")
else:                                           # when it is mounted for the second time: the newest state counts
    os.unlink(there("will go")); both("will change", data("new", 70000)); os.rename(there("will be renamed"), there("renamed")); os.rename(f"{want}/will be renamed", f"{want}/renamed")
P
for turn in first second; do open_ Update; python3 -B "$T/fill.py" $turn "$T/m" "$T/want"; close_; done; open_ Exact; for f in "$T/m" "$T/exact"; do mkdir -p "$f"; done
printf 'small\n' > "$T/m/name"; printf 'LARGE\n' > "$T/m/NAME"; close_; mkdir "$T/exact/1" "$T/exact/2"; printf 'small\n' > "$T/exact/1/name"; printf 'LARGE\n' > "$T/exact/2/NAME"; detach

# ---- the drive ----
truncate -s 1m "$T/empty"; python3 -B "$H/gpt.py" "$T/drive" isc="$T/other.img" efi="$T/empty" recovery="$T/empty" apfs="$T/other.img" image="$T/empty" apfs="$T/empty" apfs="$T/mac.img" > "$T/rows"; rm "$T/mac.img"; row() { sed -n "$1p" "$T/rows" | cut -d' ' -f"$2"; }
want="efi $(row 2 1)+$(row 2 2)
isc $(row 1 1)+$(row 1 2)
image $(row 5 1)+$(row 5 2)
apfs $(row 4 1)+$(row 4 2) $(row 6 1) $(row 7 1)"; is "the partitions" "$(t parts "$T/drive")" "$want"; is "no partition table" "$(t parts "$T/empty" | tr -d '\n')" "efiiscimageapfs"
head -c 1048576 "$T/drive" > "$T/table"; is "the table alone" "$(t parts "$T/table")" "$want"
{ head -c 4096 /dev/zero; dd if="$T/table" bs=512 skip=1 count=128 2> /dev/null; } > "$T/large"; is "a drive with sectors of 4096 bytes" "$(t kind "$T/large") $(t parts "$T/large" | tr -d '\n')" "large efiiscimageapfs"
python3 -B "$H/gpt.py" "$T/others" apfs="$T/empty" > /dev/null
python3 -I - "$T" <<'E'
import sys
T = sys.argv[1]; row = lambda kind: bytes((0, 0, 2, 0, kind, 0, 0, 0)) + (2048).to_bytes(4, "little") + (1 << 20).to_bytes(4, "little"); mbr = lambda *kinds: b"\xfa" * 446 + b"".join(map(row, kinds)).ljust(64, b"\0") + b"\x55\xaa"
open(T + "/linux", "wb").write(mbr(0x0c, 0x83).ljust(1 << 20, b"\0")); open(T + "/promised", "wb").write(mbr(0xee).ljust(1 << 20, b"\0")); open(T + "/short", "wb").write(bytes(4096)); b = bytearray(open(T + "/table", "rb").read())
for name, at in (("head", 512 + 40), ("rows", 1024 + 60)): c = bytearray(b); c[at] ^= 1; open(f"{T}/{name}", "wb").write(c)
E
looks() { while read -r f want what; do is "$what" "$(t kind "$T/$f")" "$want"; done; }; looks <<'E'
table whole a drive of ours
others whole a sound table without our partition
linux none a card with Linux on it is not called damaged
empty none a blank drive
promised damaged a table that is gone, though the drive says that it has one
head damaged a wrong byte in its head
rows damaged a wrong byte in its rows
short unread a drive that does not read
E
while read -r at what; do cp "$T/table" "$T/bent"; python3 -I -c 'import sys; f = open(sys.argv[1], "r+b"); f.seek(int(sys.argv[2])); b = f.read(1)[0]; f.seek(-1, 1); f.write(bytes([b ^ 0x10]))' "$T/bent" "$at"; is "a wrong byte: $what" "$(t parts "$T/bent" | tr -d '\n')" "efiiscimageapfs"; done <<'E'
1057 where the first partition begins
1160 the kind of the second
17407 the last one of the table
512 the word at the head
528 the head's own sum
568 the drive's number, which nobody looks at
593 the number of rows
600 the table's sum
E
l() { t look "$T/drive" "$@"; }; is "a volume by its name" "$(l Update 0 -)" "partition 2, not sealed"; is "in the first container" "$(l iSCPreboot 0 -)" "partition 0, not sealed"; is "in any" "$(l - 0 -)" "partition 0, not sealed"; is "by its role" "$(l - 1 -)" "partition 2, not sealed"
is "by role and group" "$(l - 1 "$group")" "partition 2, not sealed"; is "by role and name" "$(l Preboot 16 -)" "partition 2, not sealed"; is "no such name" "$(l Updat 0 -)" NO_VOLUME; is "a name in other letters" "$(l update 0 -)" NO_VOLUME; is "the name of one, the role of another" "$(l Update 1 -)" NO_VOLUME; is "another group" "$(l - 1 "11111111-2222-4333-8444-555555555555")" NO_VOLUME

# ---- the files ----
f() { t files "$T/drive" Update "$T/want" "$1" | sed -E 's/, ([0-9]+) pieces$//'; }; r() { is "$1" "$(f "$1")" "$1: right, $(stat -f %z "$T/want/$1") bytes"; }
for p in sizes/0 sizes/1 sizes/4095 sizes/4096 sizes/4097 sizes/100000 "Folder With Capitals/A long name with blanks and Capitals.TXT" a/b/c/d/e/f/g/h/i/deep a/b/c/deep "many/file number 0" "many/file number 1234" "many/file number 2999" large holes "nothing but a hole" "clone of" clone "two names" "a/second name" plain "will change" renamed; do r "$p"; done; p=$(printf 'x%.0s' {1..255}); is "a name of 255 letters" "$(f "$p")" "$p: right, 17 bytes"
n=$(t files "$T/drive" Update "$T/want" large | sed -E 's/.*, ([0-9]+) pieces/\1/'); [ "$n" -ge 100 ] && echo "right: the large file really lies in many pieces ($n)" || { echo "WRONG: the large file lies in $n pieces only, so this proves little"; bad=1; }
is "in other letters" "$(f "FOLDER with capitals/a LONG name with BLANKS and capitals.txt")" "FOLDER with capitals/a LONG name with BLANKS and capitals.txt: right, 9 bytes"; is "with more strokes" "$(f //a//b/c/deep)" "//a//b/c/deep: right, 12 bytes"
while IFS='|' read -r what path want; do is "$what" "$(f "$path")" "$path: $want"; done <<'E'
a file that has gone|will go|NOT_FOUND
its old name|will be renamed|NOT_FOUND
one that never was|many/file number 3000|NOT_FOUND
the beginning of a name|many/file number|NOT_FOUND
a name and more|sizes/40960|NOT_FOUND
in a folder that is not there|b/c/deep|NOT_FOUND
below a file|plain/deep|NOT_FOUND
a letter beyond ASCII|pläin|NOT_FOUND
a folder|many|NO_FILE
the volume itself|/|NO_FILE
a link|link|NO_FILE
a compressed file|packed|COMPRESSED
E
e() { t files "$T/drive" Exact "$1" "$2"; }; is "small letters, where they are not the same" "$(e "$T/exact/1" name)" "name: right, 6 bytes, 1 pieces"; is "large ones" "$(e "$T/exact/2" NAME)" "NAME: right, 6 bytes, 1 pieces"; is "neither" "$(e "$T/exact/1" Name)" "Name: NOT_FOUND"
is "an encrypted volume" "$(t files "$T/drive" Locked "$T/want" plain)" ENCRYPTED; is "its mark is read without a password" "$(t look "$T/drive" Locked 0 - | sed 's/partition [0-9]*, //')" "not sealed, locked"; is "and one that is not has none" "$(t look "$T/drive" Exact 0 - | sed 's/partition [0-9]*, //')" "not sealed"; is "a volume that is not there" "$(t files "$T/drive" Nowhere "$T/want" plain)" NO_VOLUME

# ---- damaged ----
some=(sizes/100000 "many/file number 1234" a/b/c/d/e/f/g/h/i/deep clone holes "will go" packed link)
harmed() { HARM=$1 "$T/t" files "$T/drive" Update "$T/want" "${some[@]}" > "$T/o$1" 2>&1 || ! grep -qE 'Sanitizer|runtime error' "$T/o$1" && [ -s "$T/o$1" ] && HARM=$1 "$T/t" look "$T/drive" - 1 "$group" > "$T/o$1" 2>&1 || { echo "WRONG: seed $1"; head -5 "$T/o$1"; return 1; }; rm "$T/o$1"; }
rotten() { ROT=$1 "$T/t" files "$T/drive" Update "$T/want" "${some[@]}" > "$T/r$1" 2>&1 || { echo "WRONG: seed $1"; head -9 "$T/r$1"; return 1; }; ! grep -q DAMAGED "$T/r$1" || echo "$1" >> "$T/noticed"; rm "$T/r$1"; }
table() { HARM=$1 "$T/t" parts "$T/drive" > "$T/p$1" 2>&1 || { echo "WRONG: seed $1"; head -5 "$T/p$1"; return 1; }; while read -r kind first _; do [ -z "$first" ] || grep -qF "$kind $first" <<< "$whole" || { echo "WRONG: seed $1: $kind $first"; return 1; }; done < "$T/p$1"; rm "$T/p$1"; }
whole=$(t parts "$T/drive"); harm "damaged blocks with a right sum, no bad access" 400 harmed; harm "blocks with one wrong bit: each is noticed" 400 rotten; n=$(wc -l < "$T/noticed"); [ "$n" -ge 100 ] && echo "right: there was one in $((n)) of them" || { echo "WRONG: there was one in $((n)) of them only"; bad=1; }; harm "a damaged partition table: found right or not at all" 200 table; end
