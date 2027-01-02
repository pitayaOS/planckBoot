#!/bin/bash
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
# native.sh: what planckBoot takes from the board's own firmware (board.c, settings.c), from made-up trees (fdt.py); the text on the screen (screen.c); the log of the last panic (panic.c); Recovery's disk from its partition (recovery.c)
# SCREEN=<file.ppm>: keeps a picture of the text
. "$(dirname "$0")/common.sh"; "${cc[@]}" -o "$T/b" "$H/board-test.c" "$H/../board.c" "$H/../machine.c" "$H/../settings.c" "$H/../screen.c"; "${cc[@]}" -Wno-unused-function -o "$T/r" "$H/recovery-test.c" "$H/../recovery.c" "$H/../apfs.c" "$H/../nvme.c"; "${cc[@]}" -o "$T/l" "$H/panic-test.c" "$H/../panic.c"

# ---- the volume for the page where FileVault asks for the password ----
{ sed -n '/^static u8 \*value(/,/^}/p; /^static u8 \*drop(/,/^}/p' "$H/../fetch.c"; sed -n '/^static void put64(/p; /^#define PAGE_MOST /p; /^static int page_file(/,/^}/p; /^static u8 \*password_page(/,/^}/p' "$H/../one.c"; } > "$T/page.h"
"${cc[@]}" -Wno-unused-function -DPAGE_PARTS="\"$T/page.h\"" -o "$T/page" "$H/page-test.c" "$H/../recovery.c"; head -c 5000192 /dev/urandom > "$T/volume"; python3 -B "$H/../recovery-part.py" make "$T/volume" "$T/password.img" > /dev/null; is "FileVault's page: its volume is loaded only for an encrypted macOS, whole, and nothing else changes" "$("$T/page" "$T/password.img" 2>&1 | head -5)" fine

# ---- a session of macOS that waits on the drive: when nothing may start any more ----
sed -n '/^static int mark_used(/,/^}/p; /^static u64 counter(/p; /^static void resume(/,/^}/p' "$H/../one.c" > "$T/resume.h"; "${cc[@]}" -Wno-unused-function -DRESUME_PARTS="\"$T/resume.h\"" -o "$T/resume" "$H/resume-test.c"
is "a saved session goes on, or is given up; and if it may still wait on the drive, nothing starts" "$("$T/resume" 2>&1 | head -5)" fine

# ---- the board ----
tree() { python3 -B "$H/fdt.py" "$T/tree" "$@"; { "$T/b" "$T/tree" 2>&1 || true; } | head -3; }; part() { local w=$1; shift; tree "$@" | sed -E "s/.*($w [^ ]*).*/\1/"; } # one word of the answer, and what stands behind it
N="serial 0123456789abcdef address 020304050607"; S="screen e9000000 1280 720 5120"
is "a board of 4 GB, D0" "$(tree)" "memory 100000000 $S stepping d starts 1 $N seed 1 2 1 good"; is "8 GB, C0, the 7th start" "$(tree end=0x200000000 stepping=c0 count=7)" "memory 200000000 $S stepping c starts 7 $N seed 1 2 1 good"
is "a screen with 16 bits is told from none, with 32, and one that is too small for its width" "$(for w in "format=r5g6b5 stride=3840 width=1920 height=1080" format=a8r8g8b8 without=framebuffer "format=r5g6b5 stride=2000 width=1280" format=r5g6b6 format=r5g6b; do NARROW=1 tree $w; done | tr '\n' ' ')" "2 1 0 0 0 0 "; is "a text on a screen with 16 bits" "$("$T/b" narrow 2>&1 | head -3)" "fine"
is "the kernel's slide: the word kaslr=0, and evenly spread" "$("$T/b" slide)" fine
config() { CONFIG=1 tree "$@"; }; is "where the bootloader's settings lie" "$(config)" "000000003fd237c00000000000000045"; is "up to the end of the firmware's memory, and the longest" "$(config config-at=0x3fff0000 config-size=65536)" "000000003fff00000000000000010000"
is "settings that are not taken: switched off, without a length, too long, over the end, elsewhere, so far that it runs over, other cells, no such node, no alias, a node that has another name" "$(for w in config-status=disabled config-size=0 config-size=65537 "config-at=0x3fffffff config-size=2" config-at=0x40000000 config-at=0x3bffffff config-at=0xffffffffffffffff config-size=0xffffffffffffffff config-cells=1 config-path=/reserved-memory/nvram@2 without=blconfig config-path=reserved-memory config-path=/ long=reg; do config $w; done | sort | uniq -c | tr -s ' ')" " 14 none"
for m in "6 0 the NVMe drive" "1 1 the SD card" "4 0 a USB drive" "0 0 nothing named" "257 0 another number"; do read -r mode want what <<< "$m"; is "started from $what: is the SD card the drive?" "$(CARD=1 tree boot-mode="$mode")" "$want"; done
is "a tree that no firmware has filled in" "$(tree without=all stepping=c0)" "memory 100000000 screen none stepping c starts 0 serial none address none seed 0 1 0 good"
while read -r arguments what want; do is "$what: $arguments" "$(part "$what" ${arguments//,/ })" "$what $want"; done <<'E'
end=0x80000000 memory 80000000
end=0x400000000 memory 400000000
end=0x200000000,hole=0x180000000 memory 180000000
end=0x40000000 memory 0
end=0x20000000000 memory 100000000
without=memory memory 0
without=#size-cells memory 0
stepping=e0 stepping -
without=pinctrl stepping -
count=255 starts 255
count=256 starts 0
serial=12345678 serial 12345678
serial=1234567 serial none
serial=01234567890123456789 serial 01234567890123456789
serial=012345678901234567890 serial none
serial=1234-5678 serial none
address=000000000000 address none
address=010304050607 address none
address=0203040506 address none
without=rng-seed seed 0
E
while read -r arguments want; do is "screen: $arguments" "$(tree ${arguments//,/ } | sed -E 's/.*(screen .*) stepping.*/\1/')" "screen ${want//,/ }"; done <<'E'
format=x8r8g8b8 e9000000,1280,720,5120
format=a8b8g8r8 e9000000,1280,720,5120
format=r5g6b5 none
cells=2,at=0x1e9000000 1e9000000,1280,720,5120
width=1366,stride=5504 e9000000,1366,720,5504
width=1366,stride=5460 none
width=1366,stride=5466 none
at=0 none
at=0xe9000004 none
width=300 none
height=100 none
without=stride none
E
[ "$(tree seed=a > /dev/null; SHOW=1 "$T/b" "$T/tree")" != "$(tree seed=b > /dev/null; SHOW=1 "$T/b" "$T/tree")" ] && echo "right: other random numbers of the firmware, other ones for the kernel" || { echo "WRONG: the firmware's random numbers do not count"; bad=1; }
trial() { TRIAL=1 tree "$@"; }; is "a start from tryboot.txt: yes, no, not said, another number, of another length" "$(trial tryboot=1) $(trial tryboot=0) $(trial) $(trial tryboot=0x01000000) $(trial tryboot=1 long=tryboot)" "1 0 0 0 0"
# the generation of PCI Express that config.txt asks for
link() { LINK=1 tree "$@"; }; is "PCI Express: 2 as shipped, 3 as asked for, and 1" "$(link) $(link link=3) $(link link=1)" "2 3 1"; is "values that are none" "$(link link=0) $(link link=4) $(link link=0x03000000) $(link link=0xffffffff)" "0 0 0 0"
is "no such property, of another length, no such node: never another lane's" "$(link without=max-link-speed) $(link link=3 long=max-link-speed) $(link link=3 link-node=pcie@1000110001) $(link link=3 link-node=pcie@100011000)" "0 0 0 0"
# the radio chip's addresses: by the aliases, never by a name alone
radio() { RADIO=1 tree "$@"; }; W=020304050608 B=090504030201
is "the radio's addresses" "$(radio)" "wifi $W bluetooth $B"; is "Bluetooth's lowest byte may be odd" "$(radio bluetooth=010000000000)" "wifi $W bluetooth 010000000000"
is "nobody has filled them in" "$(radio wifi=000000000000 bluetooth=000000000000)" "wifi none bluetooth none"; is "an address for everybody" "$(radio wifi=ffffffffffff)" "wifi none bluetooth $B"; is "a group's address" "$(radio wifi=030000000001)" "wifi none bluetooth $B"
is "no aliases" "$(radio without=aliases)" "wifi none bluetooth none"; is "only one of them" "$(radio without=wifi0)" "wifi none bluetooth $B"; is "no such property" "$(radio without=local-bd-address)" "wifi $W bluetooth none"; is "of another length" "$(radio long=local-bd-address)" "wifi $W bluetooth none"
while IFS='|' read -r what path want; do is "an alias that leads $what" "$(radio "wifi-path=$path")" "wifi $want bluetooth $B"; done <<'E'
to another node of that name|/axi/mmc@1000000/wifi@1|707172737475
to one nearer the root|/mmc@1100000/wifi@1|606162636465
to the root's own|/wifi@1|505152535455
nowhere|/axi/mmc@1200000/wifi@1|none
to a beginning of a name|/axi/mmc@1100000/wifi@|none
to a longer name|/axi/mmc@1100000/wifi@10|none
to the node above|/axi/mmc@1100000|none
to the root|/|none
to an empty name|/axi//wifi@1|none
with no stroke in front|axi/mmc@1100000/wifi@1|none
with a stroke behind|/axi/mmc@1100000/wifi@1/|020304050608
E
is "a path of 200 letters" "$(radio "wifi-path=/$(printf 'x%.0s' $(seq 199))")" "wifi none bluetooth $B"
python3 -B "$H/fdt.py" "$T/tree" end=0x200000000; one() { HARM=$1 "$T/b" "$T/tree" > "$T/o$1" 2>&1 && ! grep -q BAD "$T/o$1" || { echo "WRONG: damaged tree, seed $1"; head -5 "$T/o$1"; return 1; }; }; harm "damaged trees, no bad access" 600 one

# ---- the screen ----
for s in "1920 1080" "640 480" "3840 2160" "320 200" "1366 768"; do read -r w h <<< "$s"; is "text on a screen of $w by $h" "$({ "$T/b" screen "$w" "$h" "$T/s.ppm" 2>&1 || true; } | head -5)" "fine"; [ -z "${SCREEN:-}" ] || [ "$w" != 1920 ] || cp "$T/s.ppm" "$SCREEN"; done

mark=fine; [ -e "$H/../mark/mark.h" ] || mark=black
for s in "1920 1080" "640 480" "3840 2160" "320 200" "1366 768"; do read -r w h <<< "$s"; is "the mark on a screen of $w by $h" "$({ "$T/b" mark "$w" "$h" "$T/m.ppm" 2>&1 || true; } | head -5)" "$mark"; [ -z "${MARK:-}" ] || [ "$w" != 1920 ] || cp "$T/m.ppm" "$MARK"; done
for s in "1920 1080" "640 480" "3840 2160" "7680 4320"; do read -r w h <<< "$s"; is "twice as large, for Recovery, over the first one: $w by $h" "$({ SCALE=2 "$T/b" mark "$w" "$h" "$T/m.ppm" 2>&1 || true; } | head -5)" "$mark"; [ -z "${MARK2:-}" ] || [ "$w" != 1920 ] || cp "$T/m.ppm" "$MARK2"; done
sed 's,mark/mark.h,mark/none.h,' "$H/../screen.c" > "$H/../screen-$$.c"; "${cc[@]}" -o "$T/b0" "$H/board-test.c" "$H/../board.c" "$H/../machine.c" "$H/../settings.c" "$H/../screen-$$.c"; rm -f "$H/../screen-$$.c"; is "without a mark: black" "$({ "$T/b0" mark 1920 1080 "$T/m.ppm" 2>&1 || true; } | head -5)" "black"

# ---- the log of the last panic: every answer below "kept" also means that neither the memory nor the tree was changed ----
panic() { { "$T/l" "$@" 2>&1 || true; } | head -5; }
while IFS='|' read -r what want cases; do for c in $cases; do is "a panic's log, $what: $c" "$(panic "$c")" "$want"; done; done <<'E'
as XNU leaves it|kept|good text-to-the-end other-from-the-head only-text version-9 smaller
with a wrong sum|kept, damaged|sum text-damaged last-byte no-sum
taken before|none|twice
not there|none|zeros noise backwards console profile
of an older form|strange|version-0 version-7
with parts that are not in it|strange|no-text text-in-head text-too-long text-begins-outside text-wraps stackshot-too-long other-too-long ext-too-long initiator-outside
with a tree that has no room for its place|no room|no-place short-place no-map
with no room for the copy|no room|little-room over-the-log in-the-log larger
with a tree that names no memory for it|none|no-pram no-size no-address odd tiny crooked
with a tree that ends too early|none|cut
E
one() { [ "$(panic head "$1")" = fine ] || { echo "WRONG: a panic's log with a damaged head, seed $1: $(panic head "$1")"; return 1; }; }; harm "a panic's log with a damaged head: nothing beside it is touched" 400 one

# ---- Recovery: a disk as Apple's is, with a partition table, one container that begins at the sector 34, and a volume. 23 MiB and a half, so that its last piece is short ----
truncate -s $((48148 * 512)) "$T/disk"
python3 -B - "$T/disk" <<'P'
import struct, sys, uuid, zlib
n = 48148; e = (uuid.UUID("7C3457EF-0000-11AA-AA11-00306543ECAC").bytes_le + uuid.uuid4().bytes_le + struct.pack("<3Q", 34, n - 35, 0)).ljust(16384, b"\0")
h = bytearray(struct.pack("<8s4I4Q16sQ3I", b"EFI PART", 0x10000, 92, 0, 0, 1, n - 1, 34, n - 34, uuid.uuid4().bytes_le, 2, 128, 128, zlib.crc32(e))); h[16:20] = struct.pack("<I", zlib.crc32(h))
with open(sys.argv[1], "r+b") as f: f.write(bytes(446) + bytes([0, 0, 2, 0, 0xEE, 255, 255, 255]) + struct.pack("<2I", 1, n - 1) + bytes(48) + b"\x55\xaa" + h.ljust(512, b"\0") + e)
P
attach "$T/disk" -nomount; newfs_apfs -v "macOS Base System" "${dev}s1" > /dev/null; con=; for _ in $(seq 40); do con=$(diskutil info -plist "${dev}s1" | plutil -extract APFSContainerReference raw - 2> /dev/null) && break; sleep .5; done
want=$(diskutil info -plist "${con}s1" | plutil -extract VolumeUUID raw -); detach; P=$((26 << 20)); is "Recovery's partition" "$(python3 -B "$H/../recovery-part.py" make "$T/disk" "$T/p" $P)" "24651776 bytes in 24 pieces, right"
python3 -B -c 'import sys; f = open(sys.argv[1], "r+b"); f.seek((1 << 20) + 24651776); f.write(b"\xff" * 2048)' "$T/p"        # something else behind the disk, which may not come along
t() { { "$T/r" "${2:-$T/p}" "${3:-$P}" "$T/out" $1 2>&1 || true; } | tail -3; }
is "its disk" "$(t "")" "right, read again 0, volume 0 $want"; same "the same bytes in the memory" "$T/out" "$T/disk"
is "a piece arrives damaged once" "$(t flip:5:1)" "right, read again 1, volume 0 $want"; same "and is right in the end" "$T/out" "$T/disk"; is "three times, the last one" "$(t flip:23:3)" "right, read again 3, volume 0 $want"; same "and is right in the end" "$T/out" "$T/disk"; is "it always arrives damaged" "$(t flip:5:99)" "load -5 piece 5 tries 4"
is "a read fails twice" "$(t fail:0:2)" "right, read again 2, volume 0 $want"; is "it always fails" "$(t fail:7:99)" "load -1 piece 7 tries 4"; is "the drive says yes and brings nothing" "$(t stale:3:1)" "right, read again 1, volume 0 $want"; is "more than there is room for" "$(t room:24641536)" "load -4 piece 0 tries 0"
is "a partition that is too small" "$(t "" "$T/p" $((24 << 20)))" "head -3"; truncate -s $P "$T/z"; is "nothing written into it" "$(t "" "$T/z")" "head -2"
for x in "8 9:the number of bytes" "16 1:the size of a piece" "20 99:the number of pieces"; do read -r at v <<< "${x%%:*}"; cp "$T/p" "$T/q"; printf "\\x$(printf %02x "$v")" | dd of="$T/q" bs=1 seek="$at" conv=notrunc 2> /dev/null; is "${x#*:} is wrong" "$(t "" "$T/q")" "head -3"; done
cp "$T/p" "$T/q"; printf '\x5a\x5a' | dd of="$T/q" bs=1 seek=$((24 + 4 * 9)) conv=notrunc 2> /dev/null; is "a sum in the table is wrong" "$(t "" "$T/q")" "load -5 piece 9 tries 4"
is "no volume in the disk" "$(head -c 3145728 /dev/zero > "$T/empty"; rm "$T/q"; python3 -B "$H/../recovery-part.py" make "$T/empty" "$T/q" > /dev/null; t "" "$T/q" 4194304)" "right, read again 0, volume -6 -"; end
