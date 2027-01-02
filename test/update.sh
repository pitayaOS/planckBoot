#!/bin/bash
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
# update.sh: which start files belong to which macOS; an update of a macOS that is there already: what the installer has fetched, whether the macOS from before is still on the drive (before.c, on volumes that macOS makes), and whether a macOS and the image are for the same version (same_version() in fetch.c)
. "$(dirname "$0")/common.sh"
python3 -B - "$H/../fetch.c" "$T/parts.h" <<'P'
import re, sys
s = open(sys.argv[1]).read(); out = re.search(r"#define ADD .*\n", s)[0] + re.search(r"static int failed\(.*\n", s)[0] + re.search(r"static int same_text\(.*\n", s)[0] + re.search(r"static u32 text\(.*\n", s)[0]
i = s.index("static int same_version("); open(sys.argv[2], "w").write(out + s[i:s.index("\n}\n", i) + 3])
P
sed -n '/^static u8 \*value(/,/^}/p' "$H/../fetch.c" > "$T/sets.h"; sed -n '/^static int other(/,/^}/p; /^static const struct table \*table_in_file(/,/^}/p; /^static int set_for(/,/^}/p; /^static int named_(/p; /^static int suited(/,/^}/p; /^static int able(/,/^}/p' "$H/../one.c" >> "$T/sets.h"
"${cc[@]}" -Wno-unused-function -DSETS_PARTS="\"$T/sets.h\"" -o "$T/sets" "$H/sets-test.c" "$H/../boot.c" "$H/../settings.c"; is "which start files a start goes on with: this image's, another set's, or none" "$("$T/sets" 2>&1 | head -12)" fine
"${cc[@]}" -Wno-unused-function -DVERSION_PARTS="\"$T/parts.h\"" -o "$T/t" "$H/before-test.c" "$H"/../{before,apfs,nvme,boot,settings,stage}.c; t() { "$T/t" "$@" 2> /dev/null || echo "exit $?"; }

# ---- a macOS behind "Erase All Content and Settings", as it was seen on a Pi ----
{ sed -n '/^static u8 \*value(/,/^}/p; /^static const char \*unfit(/,/^}/p' "$H/../fetch.c"; sed -n '/^static int ready(/,/^}/p' "$H/../one.c"; } > "$T/erased.h"
"${cc[@]}" -Wno-unused-function -DERASED_PARTS="\"$T/erased.h\"" -o "$T/erased" "$H/erased-test.c" "$H"/../{boot,machine,settings,stage}.c; python3 -B - "$H" "$T" <<'P'
import sys
sys.path.insert(0, sys.argv[1]); import chip, img4
T = sys.argv[2]; more = [(k, img4.truth(True)) for k in ("CPRO", "CSEC")] + [("SDOM", img4.number(1))]; open(T + "/policy.img4", "wb").write(img4.policy(img4.VALUES, more)); open(T + "/policy-group", "w").write(img4.GROUP); C = chip.Chip
def one(name, c): open(f"{T}/erased-{name}", "wb").write(c.data)
one("installed", chip.installed(C())); one("wiped", chip.wiped(chip.installed(C()))); one("virtual", chip.erased(chip.installed(C()))); one("twice", chip.wiped(chip.wiped(chip.installed(C())).save(boop_storage_misc=b"\1\1\1" + bytes(21), boop_storage_nonces=chip.NUMBERS)))
one("gone", chip.wiped(chip.installed(C())).save(16)); c = chip.wiped(chip.installed(C())); one("strange", c.save(boop_storage_misc=chip.misc(1), boop_storage_nonces=b"x" * 16 + chip.NUMBERS[16:96] + b"y" * 16))
P
while read -r n want what; do is "the local policy of $what" "$("$T/erased" policy "$T/erased-$n" "$T/policy.img4" "$(cat "$T/policy-group")")" "${want//_/ }"; done <<'E'
installed 1_1_fits an installed macOS: handed on
wiped 1_1_fits one that Apple's eraser has been at: handed on, by the number that it has put aside
virtual 1_1_fits one that was erased in a virtual machine: handed on
twice 1_1_fits one that was erased twice: handed on
gone 1_no_numbers one whose numbers are overwritten: macOS all the same, as the drive decides
strange 1_1_it_is_for_another_number_of_the_recovery_system a macOS with other numbers: not handed on
E
is "whether Recovery can start, or macOS has to in its place" "$("$T/erased" ready)" fine
con=; container() { for _ in $(seq 40); do con=$(diskutil info -plist "$dev" 2> /dev/null | plutil -extract APFSContainerReference raw - 2> /dev/null) && [ -n "$con" ] && return 0; sleep .5; done; echo "WRONG: macOS finds no container on $dev"; exit 1; }
volume() { diskutil apfs list "$con" | awk -v n="$1" '/APFS Volume Disk/ {match($0, /disk[0-9]+s[0-9]+/); d = substr($0, RSTART, RLENGTH)} index($0, "Name:") && index($0, " " n " (") {print d; exit}'; }
open_() { local d i; for i in $(seq 40); do d=$(volume "$1"); [ -z "$d" ] || break; sleep .5; done; diskutil quiet mount nobrowse -mountPoint "$T/m" "$d"; }
close_() { sync; diskutil quiet unmount "$T/m" || { sleep 2; diskutil quiet unmount force "$T/m"; }; }
add() { diskutil quiet apfs addVolume "$con" APFS "$@" -nomount > /dev/null; }

# ---- a drive with a macOS, and an update of it that waits ----
truncate -s 3g "$T/mac.img"; attach "$T/mac.img" -nomount; newfs_apfs -v Update "$dev" > /dev/null; container; add Data -role D; add "Macintosh HD" -role S -groupWith "$(volume Data)"; group=$(diskutil info -plist "$(volume "Macintosh HD")" | plutil -extract APFSVolumeGroupID raw -)
open_ Update; cat > "$T/m/Info.plist" <<'X'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict><key>MobileAssetProperties</key><dict>
	<key>Build</key>
	<string>27A100</string>
	<key>ProductVersion</key>
	<string>28.0</string>
</dict></dict></plist>
X
close_; detach
python3 -B - "$H" "$T" "$group" <<'P'
import hashlib, sys
sys.path.insert(0, sys.argv[1]); import chip, img4
T, group = sys.argv[2:]; mine = chip.VOLUME.replace(chip.GROUP, group)
def bank(name, c, **more): open(f"{T}/{name}", "wb").write(c.save(**more).bank())
c = lambda: chip.updating(chip.installed(chip.Chip()))
bank("bank", c(), boot_volume=mine); bank("elsewhere", c()); bank("numbers", c(), boot_volume=mine, boop_storage_nonces=bytes(112)); bank("none", c(), boot_volume=mine, boop_storage_nonces=None); bank("rubbish", c(), boot_volume="rubbish"); bank("nothing", c(), boot_volume=None)
open(T + "/policy", "w").write(hashlib.sha384(chip.NUMBERS[16:32]).hexdigest().upper()); V = lambda v: [img4.prop("love", img4.octets(v))]
for n, p in (("love", V(b"26.3.91.0.0,0")), ("beta", V(b"26.3.91.5.0,0")), ("silent", [])): open(f"{T}/{n}", "wb").write(img4.manifest(img4.machine(img4.ID, *p)))
P
isc() { # <image> <name> <file, or ->: the container of Apple's firmware with one policy
    truncate -s 1g "$1"; attach "$1" -nomount; newfs_apfs -v Else "$dev" > /dev/null; container; add "$2" -role B; if [ "$3" != - ]; then open_ "$2"; mkdir -p "$(dirname "$T/m/$3")"; printf "${4-policy}" > "$T/m/$3"; close_; fi; detach; }
isc "$T/isc.img" iSCPreboot "$group/LocalPolicy/$(cat "$T/policy").img4"; isc "$T/blank.img" iSCPreboot -; isc "$T/empty.img" iSCPreboot "$group/LocalPolicy/$(cat "$T/policy").img4" ""
truncate -s 1m "$T/none.img"; drive() { python3 -B "$H/gpt.py" "$T/$1" "${@:2}" > /dev/null; }; drive whole isc="$T/isc.img" apfs="$T/mac.img"; drive new isc="$T/blank.img" apfs="$T/mac.img"; drive zero isc="$T/empty.img" apfs="$T/mac.img"; drive without apfs="$T/mac.img"; drive fresh isc="$T/isc.img" apfs="$T/none.img"
is "the macOS from before, and what the installer has fetched" "$(t drive "$T/whole" "$T/bank")" "1 1 27A100 28.0"
while read -r b what; do is "no macOS from before: $what" "$(t drive "$T/whole" "$T/$b")" "0 1 27A100 28.0"; done <<'E'
elsewhere another volume group
numbers numbers that name no policy on this drive
none no numbers
rubbish a boot-volume that is none
nothing no boot-volume
E
while read -r d want what; do is "$what" "$(t drive "$T/$d" "$T/bank")" "${want//_/ }"; done <<'E'
new 0_1_27A100_28.0 a drive written anew, with the settings of the old one
zero 0_1_27A100_28.0 a policy without contents
without 0_1_27A100_28.0 no container of Apple's firmware
E
is "no volume of the installer" "$(t drive "$T/fresh" "$T/bank" | sed 's/ *$//')" "0 0"
bad_=0; n=0; for k in $(seq 1 60); do r=$(t drive "$T/whole" "$T/bank" fail=$k); case $r in "1 1 27A100 28.0"|"0 1 27A100 28.0"|"1 0"*|"0 0"*) n=$((n + 1)) ;; *) echo "read $k fails: $r"; bad_=1 ;; esac; done; is "a read that fails: never anything that is not so ($n)" $bad_ 0

# ---- which macOS is about to start: by the policy in force, or by the proposed one ----
truncate -s 3g "$T/two.img"; attach "$T/two.img" -nomount; newfs_apfs -v Else "$dev" > /dev/null; container; add Data -role D; add "Macintosh HD" -role S -groupWith "$(volume Data)"; add Preboot -role B; two=$(diskutil info -plist "$(volume "Macintosh HD")" | plutil -extract APFSVolumeGroupID raw -); mkdir "$T/pre" "$T/fw"
python3 -B - "$H" "$T" "$two" <<'P'
import hashlib, os, sys
sys.path.insert(0, sys.argv[1]); import chip, img4
T, group = sys.argv[2:]; V = lambda v: img4.manifest(img4.machine(img4.ID, img4.prop("love", img4.octets(v)))) if v else img4.manifest(img4.machine(img4.ID)); h = lambda b: hashlib.sha384(b).hexdigest().upper(); os.makedirs(f"{T}/fw/{group}/LocalPolicy")
proposed = hashlib.md5(b"proposed").digest()
for number, v in ((chip.NUMBERS[16:32], b"25.7.450.0.0,0"), (chip.NUMBERS[48:64], b"26.3.91.0.0,0"), (proposed, b"27.1.1.0.0,0"), (b"silent".ljust(16, b"\0"), b""), (b"no approval".ljust(16, b"\0"), None)):
    t = V(v); values = dict(img4.VALUES); values["nsih"] = img4.octets(hashlib.sha384(t if v is not None else b"none").digest()); open(f"{T}/fw/{group}/LocalPolicy/{h(number)}.img4", "wb").write(img4.policy(values))
    if v is not None: d = f"{T}/pre/{group}/boot/{h(t)}/System/Library/Caches"; os.makedirs(d); open(d + "/apticket.der", "wb").write(t)
mine = chip.VOLUME.replace(chip.GROUP, group); bank = lambda name, c, **w: open(f"{T}/{name}", "wb").write(c.save(**w).bank()); C = chip.Chip; N = lambda first: chip.NUMBERS[:16] + first + chip.NUMBERS[32:]
bank("w-macos", chip.installed(C()), boot_volume=mine); bank("w-erased", chip.erased(chip.installed(C())), boot_volume=mine); bank("w-first", chip.done(C()), alt_boot_volume=mine); bank("w-ready", chip.updating(chip.installed(C())), boot_volume=mine)
bank("w-only-one", chip.installed(C()), boot_volume=mine, boop_storage_misc=chip.misc(2), boop_storage_nonces=chip.NUMBERS[:48] + bytes(16) + chip.NUMBERS[64:]); bank("w-silent", chip.installed(C()), boot_volume=mine, boop_storage_nonces=N(b"silent".ljust(16, b"\0"))); bank("w-lost", chip.installed(C()), boot_volume=mine, boop_storage_nonces=N(b"no approval".ljust(16, b"\0")))
bank("w-unknown", chip.installed(C()), boot_volume=mine, boop_storage_nonces=N(bytes(16))); bank("w-other", chip.installed(C())); bank("w-none", chip.installed(C()), boot_volume=None)
P
open_ Preboot; cp -R "$T/pre/" "$T/m/"; close_; detach; truncate -s 1g "$T/fw.img"; attach "$T/fw.img" -nomount; newfs_apfs -v Else "$dev" > /dev/null; container; add iSCPreboot -role B; open_ iSCPreboot; cp -R "$T/fw/" "$T/m/"; close_; detach; drive both isc="$T/fw.img" apfs="$T/mac.img" apfs="$T/two.img"
while read -r b want what; do is "the version of $what" "$(t which "$T/both" "$T/w-$b")" "${want//_/ }"; done <<'E'
macos 14_25.7.450.0.0,0 an installed macOS
erased 14_25.7.450.0.0,0 one whose settings were erased
first 13_26.3.91.0.0,0 the first start: the proposed policy's
ready 12_27.1.1.0.0,0 a policy that is proposed, as macos() takes it
only-one 14_25.7.450.0.0,0 one that proposes a policy which is not there: the one in force
silent 0_ an approval that does not say it
lost 0_ an approval that is not there
unknown 0_ a policy that is not there
other 0_ another drive's macOS
none 0_ no macOS at all
E
bad_=0; for k in $(seq 1 70); do r=$(t which "$T/both" "$T/w-macos" fail=$k); case $r in "14 25.7.450.0.0,0"|"0 ") ;; *) echo "read $k fails: $r"; bad_=1 ;; esac; done; is "a read that fails: the right version, or none" $bad_ 0

# ---- the whole start of macOS, up to the kernel: with its local policy, and without one, as behind Apple's eraser ----
"$H/dry.sh" "$T/dry" "${cc[@]}" -Wno-unused-function; truncate -s 3g "$T/all.img"; attach "$T/all.img" -nomount; newfs_apfs -v Else "$dev" > /dev/null; container; add Data -role D; add "Macintosh HD" -role S -groupWith "$(volume Data)"; add Preboot -role B; three=$(diskutil info -plist "$(volume "Macintosh HD")" | plutil -extract APFSVolumeGroupID raw -)
python3 -B - "$H" "$T" "$three" <<'P'
import hashlib, os, sys, uuid
sys.path.insert(0, sys.argv[1]); import chip, img4
T, group = sys.argv[2:]; H = lambda b: hashlib.sha384(b).hexdigest().upper(); ticket = img4.files()[img4.TICKET]; boot = f"{T}/all/{group}/boot"; img4.write(f"{boot}/{H(ticket)}"); os.remove(f"{boot}/{H(ticket)}/policy.img4"); open(boot + "/active", "w").write(H(ticket))
os.makedirs(f"{T}/all/{group}/cryptex1/current"); [open(f"{T}/all/{group}/cryptex1/current/apticket.{n}.im4m", "wb").write(b"cryptexes of " + n.encode()) for n in ("j616cap", "vma2macosap", f"vma2macosap.{img4.ID:016X}", "vma2macosap.1122334455667789")]
more = [(k, img4.truth(True)) for k in ("CPRO", "CSEC")] + [("SDOM", img4.number(1))]; policy = img4.policy({**img4.VALUES, "vuid": img4.octets(uuid.UUID(group).bytes)}, more); os.makedirs(f"{T}/with/{group}/LocalPolicy"); open(f"{T}/with/{group}/LocalPolicy/{H(chip.NUMBERS[16:32])}.img4", "wb").write(policy)
os.makedirs(f"{T}/other/{group}/LocalPolicy"); open(f"{T}/other/{group}/LocalPolicy/{H(b'another number..')}.img4", "wb").write(policy); os.makedirs(f"{T}/gone/SFR")
mine = chip.VOLUME.replace(chip.GROUP, group); C = chip.Chip
def one(n, c): open(f"{T}/a-{n}", "wb").write(c.data)
at = lambda c: c.save(boot_volume=mine); one("macos", at(chip.installed(C()))); one("wiped", chip.wiped(at(chip.installed(C())))); one("counted", chip.wiped(at(chip.installed(C())).save(boop_storage_misc=b"\1" + bytes(11) + b"\2" + bytes(11)))); one("overwritten", chip.wiped(at(chip.installed(C()))).save(16)); one("first", chip.done(C()).save(alt_boot_volume=mine)); one("elsewhere", chip.wiped(chip.installed(C())))
import struct
def node(name, props, kids=()): all_ = [("name", name.encode() + b"\0"), *props]; return struct.pack("<2I", len(all_), len(kids)) + b"".join(k.encode().ljust(32, b"\0") + struct.pack("<I", len(v)) + v + bytes(-len(v) % 4) for k, v in all_) + b"".join(kids)
z = bytes; w = lambda n: struct.pack("<I", n); tree = node("device-tree", [("target-sub-type", b"VMA2MACOSAP\0")], [node("chosen", [("nvram-proxy-data", z(65536)), ("boot-manifest-hash", z(48)), ("boot-uuid", z(37)), ("apfs-preboot-uuid", z(37)), ("boot-objects-path", z(140)), ("root-snapshot-name", z(85)), ("chip-id", w(0xFE00)), ("board-id", w(0x20)), ("security-domain", w(1)), ("certificate-production-status", w(1)), ("certificate-security-mode", w(1))],
    [node("secure-boot-hashes", [("system-volume-auth-blob", z(208)), ("base-system-volume-auth-blob", z(208))]), node("asmb", [(f"lp-{k}", b"\xee" * n) for k, n in (("sip0", 8), ("nsih", 48), ("lpnh", 48), ("rpnh", 48), ("spih", 48), ("stng", 8), ("smb0", 4), ("smb1", 4), ("smb2", 4), ("hrlp", 1))]), node("memory-map", [("TrustCache", z(8) + struct.pack("<Q", 0x100000))]), node("boot-object-manifests", [("lpol", z(8) + struct.pack("<Q", 0x4000)), ("ibot", z(8) + struct.pack("<Q", 0x4000))])])])
open(T + "/a-tree", "wb").write(tree); open(T + "/a-want", "w").write(" ".join(hashlib.sha384(x).hexdigest()[:8] for x in (ticket, f"cryptexes of vma2macosap.{img4.ID:016X}".encode(), b"cryptex", chip.NUMBERS[16:32], chip.NUMBERS[:16])) + "\n")
P
open_ Preboot; cp -R "$T/all/" "$T/m/"; close_; detach; for n in with other gone; do truncate -s 1g "$T/i-$n"; attach "$T/i-$n" -nomount; newfs_apfs -v Else "$dev" > /dev/null; container; add iSCPreboot -role B; open_ iSCPreboot; cp -R "$T/$n/" "$T/m/"; close_; detach; drive "d-$n" isc="$T/i-$n" apfs="$T/all.img"; done
read -r nsih spih old lpnh rpnh < "$T/a-want"; dry() { { "$T/dry" "$T/d-$1" "$T/a-$2" "$T/a-tree" - 2>&1 || true; } | grep "^the drive\|^macos()\|^the kernel\|STOPPED\|^\[planckBoot\]" | tr '\n' ' ' | sed 's/ $//'; }
bare="the drive: a macOS without a local policy macos(): starts the kernel gets: lp-nsih=$nsih lp-spih=$spih; lpol no, ibot yes; tree whole"; full="the drive: a macOS with the local policy in force macos(): starts the kernel gets: lp-nsih=$nsih lp-lpnh=$lpnh lp-rpnh=$rpnh lp-spih=$old lp-stng=03000000 lp-hrlp=01000000; lpol yes, ibot yes; tree whole"
is "macOS with its policy: all that it says" "$(dry with macos)" "$full"; is "the same when the settings were wiped and the policy was not" "$(dry with wiped)" "$full"
is "behind Apple's eraser: no policy, the same approval, the cryptexes of this kind of machine" "$(dry gone wiped)" "$bare"; is "the same, with the count of its cryptexes" "$(dry gone counted)" "${bare/; lpol/ lp-stng=02000000; lpol}"; is "the same when the numbers are overwritten" "$(dry gone overwritten)" "$bare"; is "the same when a policy of another number is there" "$(dry other wiped)" "$bare"
is "the first start after an installation does not go without its policy" "$(dry gone first)" "the drive: no macOS that can start"; is "another drive's settings" "$(dry gone elsewhere)" "the drive: no macOS that can start"

cat > "$T/c.c" <<'X'
#include <stdio.h>
#include <string.h>
#include "before.h"
#include "settings.h"
static const char *there; static char asked[600];
int apfs_find(struct apfs *a, const char *path, struct apfs_file *f) { (void)a; strcat(strcat(asked, strrchr(path, '/') + 1), " "); f->size = 5; return !there || strcmp(strrchr(path, '/') + 1, there); }
int apfs_read(struct apfs *a, const struct apfs_file *f, u64 o, void *to, u64 n) { (void)a; (void)f; (void)o; (void)n; memcpy(to, "hello", 5); return 0; }
int apfs_open(struct apfs *a, struct disk d, u64 s) { (void)a; (void)d; (void)s; return 1; } int apfs_look(struct apfs *a, const char *v, u32 r, const u8 *g) { (void)a; (void)v; (void)r; (void)g; return 1; } int apfs_mount(struct apfs *a, const char *v, u32 r) { (void)a; (void)v; (void)r; return 1; }
int main(void)
{
    static u8 room[1 << 20]; u8 h[48]; const char group[37] = "11111111-2222-4333-8444-555555555555"; static const struct { const char *kind; u64 id; } q[] = { { "VMA2MACOSAP", 0xfedcba9876543210 }, { "VMA2MACOSAP", 0xabc }, { "a/b", 1 }, { "", 1 }, { "abcdefghijklmnopqrstuvwxyz", 1 } };
    for (u32 i = 0; i < 5; i++) { asked[0] = 0; there = 0; const int r = before_cryptexes(0, group, q[i].kind, q[i].id, room, h); printf("%d %s\n", r, asked); }
    there = "apticket.vma2macosap.ABC.im4m"; printf("%d\n", before_cryptexes(0, group, "VMA2MACOSAP", 0xabc, room, h)); return 0;
}
X
"${cc[@]}" -I"$H/.." -o "$T/c" "$T/c.c" "$H"/../{before,boot,nvme,settings,stage}.c; is "which approval of the cryptexes is looked for: this machine's, then its kind's" "$("$T/c")" "0 apticket.vma2macosap.FEDCBA9876543210.im4m apticket.vma2macosap.im4m 
0 apticket.vma2macosap.0000000000000ABC.im4m apticket.vma2macosap.ABC.im4m apticket.vma2macosap.im4m 
0 
0 
0 
1"

# ---- the version of the macOS that starts, and that of the image ----
mkdir -p "$T/p/11111111-2222-4333-8444-555555555555/restore" "$T/q"; sv() { printf '<plist><dict><key>ProductBuildVersion</key><string>%s</string><key>ProductVersion</key><string>%s</string></dict></plist>' "$1" "$2" > "$T/p/11111111-2222-4333-8444-555555555555/restore/SystemVersion.plist"; }
why="it is on this drive, but its start files are not on FIRMWARE. The pitayaOS app can add them. Nothing has to be erased."; sv 26C91 27.3.1
is "the same version" "$(t version "$T/love" 26.3.91.0.0,0 "$T/p")" 1; is "the approval does not say it" "$(t version "$T/silent" 26.3.91.0.0,0 "$T/p")" 1; is "the image does not say it" "$(t version "$T/love" - "$T/p")" 1
is "another one, by its name" "$(t version "$T/love" 25.7.450.0.0,0 "$T/p")" "0 macOS 27.3.1: $why"; is "a little longer" "$(t version "$T/love" 26.3.91.0.0,01 "$T/p")" "0 macOS 27.3.1: $why"; is "a beta" "$(t version "$T/beta" 26.3.91.0.0,0 "$T/p")" "0 macOS: $why"
is "no file with its name" "$(t version "$T/love" 25.7.450.0.0,0 "$T/q")" "0 macOS: $why"; sv 25G450 26.7.5; is "a file that speaks of another macOS" "$(t version "$T/love" 25.7.450.0.0,0 "$T/p")" "0 macOS: $why"; end
