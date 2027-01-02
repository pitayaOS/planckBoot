/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * fetch.c: what the kernel has to be told that Apple's own loader tells it, from the drive, the flash chip and the board. A part of one.c, which has chosen the settings and the stage before.
 * settings(): the settings in force, the number of their bank, and boot-args behind ours; the approval of the iBoot on the chip (sfr-manifest-hash), and the one-time number for which macOS's approval was given (com.apple.System.boot-nonce).
 * update(): the installer's second stage. Its RAM disk, which Apple's installer has left as the file "ramdisk" on the volume "Update", goes to where the tree says RAMDisk, and the fingerprint of the approval that hangs on it into the tree (boot-manifest-hash).
 * macos(): an installed macOS: its local policy, its approval, the fingerprints of the sealed system volumes and Apple's lists of trusted programs.
 * The board's own serial number and network address come from the firmware's tree. unique-chip-id, the machine's number for Apple, is made of the serial number (machine.h); an approval for another one is refused.
 * If anything fails, nothing is started, and one.c says why. Where the facts about macOS come from: CREDITS.md */
#define handoff settings_handoff                /* the name in launch.c's entry table stays, and is the function at the end of this file */
#include "launch.c"
#undef handoff
#include "apfs.h"
#include "before.h"
#include "boot.h"
#include "fat.h"
#include "im4p.h"
#include "machine.h"
#include "nvme.h"
#include "card.h"
#include "settings.h"
#include "nor.h"
#include "partition.h"
#include "pcie.h"
#ifndef VOLUME
#define VOLUME "Update"
#endif
#ifndef PATH
#define PATH "/ramdisk"
#endif
#ifndef TICKET
#define TICKET "/apticket.der"
#endif
#define SCRATCH_ROOM 0x200000ul                 /* for the parts below; the file goes behind it */
struct scratch { struct apfs apfs; u8 queues[NVME_MEMORY] __attribute__((aligned(4096))); struct nvme nvme; u8 bank[SETTINGS_BANK]; u8 card[CARD_MEMORY] __attribute__((aligned(4096))); };
_Static_assert(sizeof(struct scratch) <= SCRATCH_ROOM, "SCRATCH_ROOM");

static u64 clock_us(void) { u32 h, l; do { h = R32(0x107c003008); l = R32(0x107c003004); } while (h != R32(0x107c003008)); return (u64)h << 32 | l; }
static int drive(u64 *registers)
{
    const int e = pcie_start(clock_us, registers); if (!e) return 0;
    hex("[drive] link: error ", -e); hex(" ", pcie_said[0]); hex(" ", pcie_said[1]); hex(" tries ", pcie_said[2]); puts_("\n"); return e;
}
static void drive_off(void) { pcie_stop(); }
static int chip(void) { u32 id; const int e = nor_start(0x1c00000000, clock_us, &id); if (e) { hex("[chip] error ", -e); hex(" identity ", id); puts_("\n"); } return e; }
static int chip_read(u32 from, u8 *to, u32 bytes) { return (partition_contents ? partition_read : nor_read)(from, to, bytes); }     /* the one that planck.txt names (one.c) */

/* The contents of an IM4P begin anywhere, the RAM disk must begin at a page, and the MMU is off: aligned reads, put together. `to` is aligned to 16 */
static void move(u64 to, u64 from, u64 bytes)
{
    const u64 s = (from & 7) * 8, e = to + bytes; from &= ~7ul; u64 a, b, c, d, x;
    if (!s) { for (; to < e; to += 16, from += 16) { a = *(volatile u64 *)from; b = *(volatile u64 *)(from + 8); *(volatile u64 *)to = a; *(volatile u64 *)(to + 8) = b; } return; }
    for (x = *(volatile u64 *)from, from += 8; from & 15; from += 8, to += 8) { a = *(volatile u64 *)from; *(volatile u64 *)to = x >> s | a << (64 - s); x = a; }
    for (; to < e; to += 32, from += 32) {
        __asm__ volatile("ldp %0, %1, [%4]\n ldp %2, %3, [%4, #16]" : "=&r"(a), "=&r"(b), "=&r"(c), "=&r"(d) : "r"(from) : "memory");
        x = x >> s | a << (64 - s); a = a >> s | b << (64 - s); b = b >> s | c << (64 - s); c = c >> s | d << (64 - s);
        *(volatile u64 *)to = x; *(volatile u64 *)(to + 8) = a; *(volatile u64 *)(to + 16) = b; *(volatile u64 *)(to + 24) = c; x = d;
    }
}

static struct { const char *what, *why, *advice, *volume; char named[32]; u32 bank, generation, ours; int first, once, other, saves, trial; } one;
#define ADD "The pitayaOS app can add them. Nothing has to be erased."
static int failed(const char *what, const char *why) { one.what = what; one.why = why; one.advice = 0; puts_("[planckBoot] "); puts_(what); puts_(": "); puts_(why); puts_("\n"); return 0; }

static u8 *value(u8 *node, const char *name, u32 size)
{ h32 n = 0; const u8 *v = prop(node, name, &n, 0); return v && n == size ? (u8 *)v : 0;
}
static void write(u8 *to, const u8 *from, u32 n) { while (n--) *(volatile u8 *)to++ = *from++; }

/* The settings in force. Without them nothing is started: the kernel would take what the tree has for them, and write it to the chip. */
static int settings(u8 *chosen, u8 *line, u8 *bank, u8 *e, char told[64])
{
    u8 *data = value(chosen, "nvram-proxy-data", SETTINGS_BANK), *number = value(chosen, "nvram-current-bank", 4);
    u32 index = 0, generation = 0; char text[1024]; const u64 t = clock_us();
    u8 *const once = value(chosen, "boot-nonce", 8);
    if (!data || !number || !once) return failed("tree", "no room for the settings");
    index = one.bank; generation = one.generation;
    write(data, bank, SETTINGS_BANK); wle(number, index);
    if (settings_text(bank, "boot-command", told, 64) < 1) write((u8 *)told, (const u8 *)"(none)", 7);
    const int more = settings_text(bank, "boot-args", text, sizeof text); int n = 0; while (n < 1023 && line[n]) n++;
    if (more > 0) { if (n + 1 + more > 1023) return failed("settings", "boot-args are too long"); line[n] = ' '; write(line + n + 1, (const u8 *)text, more + 1); }
    char nonce[20]; u64 v = 0; int k = settings_text(bank, "com.apple.System.boot-nonce", nonce, sizeof nonce);
    if (k != 18 || nonce[0] != '0' || nonce[1] != 'x') return failed("settings", "no one-time number (com.apple.System.boot-nonce)");
    for (k = 2; k < 18; k++) { const u8 c = nonce[k], low = c | 32; if (c >= '0' && c <= '9') v = v << 4 | (c - '0'); else if (low >= 'a' && low <= 'f') v = v << 4 | (low - 'a' + 10); else return failed("settings", "com.apple.System.boot-nonce is no number"); }
    for (k = 0; k < 8; k++) *(volatile u8 *)(once + k) = v >> 8 * k;
    u8 *const node = child(chosen, e, "secure-boot-hashes"), *const theirs = node ? value(node, "sfr-manifest-hash", 48) : 0; u8 hash[48]; u32 copy;
    if (!theirs) return failed("tree", "no room for the fingerprint of iBoot's approval");
    if (iboot_approval(chip_read, bank, hash, &copy)) return failed("iBoot", "no whole copy in the flash chip");
    write(theirs, hash, 48); hex("[chip] iBoot: copy number ", copy); hex(", approval ", (u64)hash[0] << 24 | hash[1] << 16 | hash[2] << 8 | hash[3]); puts_("...\n");
    hex("[chip] settings: bank ", index); hex(" generation ", generation); puts_(" boot-command ");
    puts_(told); hex(" ms ", (clock_us() - t) / 1000); puts_("\n"); return 1;
}

/* The property local-mac-address of the first node "ethernet" below `node` */
static u8 *connector(u8 *node, u8 *e, int depth)
{
    u8 *c, *found = 0; h32 n = le(node + 4), size = 0; const u8 *name = prop(node, "name", &size, &c);
    if (name && same(name, name + size, "ethernet")) return value(node, "local-mac-address", 6);
    for (; n-- && !found && depth < 8; c = node_end(c, e, 0)) found = connector(c, e, depth + 1);
    return found;
}

static int serial(u64 fdt, u8 *tree, u8 *e)
{
    u8 *const to = value(tree, "serial-number", 32); u8 number[32], address[6]; u8 *const line = connector(tree, e, 0);
    if (fdt >= 0x3f000000) fdt = 0;             /* as in launch.c: only below this program */
    if (!to) return failed("tree", "no room for the serial number");
    if (fdt < 0x1000 || (fdt & 7) || board_serial((const u8 *)fdt, FDT_MAX, number) < 0) return failed("serial number", "not in the firmware's tree");
    if (!line) return failed("tree", "no room for the network address");
    if (board_address((const u8 *)fdt, FDT_MAX, address)) return failed("network address", "not in the firmware's tree");
    write(to, number, 32); write(line, address, 6); puts_("[board] serial number and network address: from the firmware\n"); return 1;
}

/* A whole small file to `to`, where there is room for 1 MiB */
static int load(struct apfs *a, const char *path, u64 to, u32 *size)
{
    struct apfs_file f; const int r = apfs_find(a, path, &f); if (r) return r;
    if (!f.size || f.size > 0x100000 - BLOCK) return APFS_UNKNOWN;
    *size = f.size; return apfs_read(a, &f, 0, (void *)to, f.size);
}
static int same_text(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static u32 text(char *to, u32 at, const char *from) { while (*from) to[at++] = *from++; to[at] = 0; return at; }
static void short_hash(const char *what, const u8 *hash) { hex(what, (u64)hash[0] << 24 | hash[1] << 16 | hash[2] << 8 | hash[3]); puts_("..."); }

/* Behind the kernel's arguments, whose room is 1024 bytes */
static int argument(u8 *line, const char *more)
{
    u32 n = 0, k = 0; while (n < 1023 && line[n]) n++;
    while (more[k]) k++;
    if (n + 1 + k > 1023) return failed("arguments", "too long");
    line[n] = ' '; write(line + n + 1, (const u8 *)more, k + 1); return 1;
}

/* Takes a property out of a node; the rest of the tree moves up. Answers the tree's new end */
static u8 *drop(u8 *node, const char *name, u8 *e)
{
    h32 n = 0; const u8 *v = prop(node, name, &n, 0); if (!v) return e;
    volatile u8 *to = (volatile u8 *)v - 36; const u8 *from = v + ((n + 3) & ~3u); u8 *const end = (u8 *)to + (e - from);
    while (from < e) *to++ = *from++;
    while (to < e) *to++ = 0;
    wle(node, le(node) - 1); return end;
}

/* Takes a node out of its parent. Answers the tree's new end */
static u8 *without(u8 *parent, const char *name, u8 *e)
{
    u8 *const node = child(parent, e, name); if (!node) return e;
    const u8 *from = node_end(node, e, 0); volatile u8 *to = node; u8 *const end = node + (e - from);
    while (from < e) *to++ = *from++;
    while (to < e) *to++ = 0;
    wle(parent + 4, le(parent + 4) - 1); return end;
}

/* The lists of programs that count as Apple's, as one region for the kernel (load_static_trust_cache): how many, where each begins, then the lists: Apple's for macOS, Apple's for the small system, and, if the image brings one at the end of the room,
 * ours: the graphics chip's bundle. The kernel panics over a wrong list, before anything could restart the machine: so all is looked at here. Apple's are compared with the approval; ours is part of our image, as the kernel is */
#define OWN_ROOM 0x1000
static int trust_lists(struct scratch *s, u8 *chosen, u8 *e, char *path, u32 n, u64 file, const u8 *ticket, u32 ticket_size)
{
    static const struct { const char *name, *type; } apples[2] = { { "/usr/standalone/firmware/FUD/StaticTrustCache.img4", "trst" }, { "/usr/standalone/firmware/FUD/BaseSystemTrustCache.img4", "bstc" } };
    u8 *const map = child(chosen, e, "memory-map"), *const told = map ? value(map, "TrustCache", 16) : 0;       /* looked for only here: what drop() took out before has moved it */
    if (!told) return failed("tree", "no room for the lists of programs");
    const u64 to = le64(told), room = le64(told + 8); u64 place = 16, begin[3], at, length; u32 size, number[3] = { 0, 0, 0 }; int r;
    if (!to || to & 0x3fff || room & 0x3fff || room < 0x80000 || room > 0x400000) return failed("tree", "the room for the lists of programs is not as expected");
    const u64 own = to + room - OWN_ROOM;
    for (int i = 0; i < 2; i++) {
        text(path, n, apples[i].name); if ((r = load(&s->apfs, path, file, &size))) return failed(apples[i].name + 29, apfs_error(r));
        if ((r = approved((const u8 *)file, size, apples[i].type, ticket, ticket_size))) return failed(apples[i].name + 29, r == -1 ? "of an unknown form" : "is not the one that the approval names");
        if (!im4p((const u8 *)file, size, size, apples[i].type, &at, &length) || !(number[i] = trust_module((const u8 *)file + at, length))) return failed(apples[i].name + 29, "no list that the kernel would take");
        if (place + length + 64 > room - OWN_ROOM) return failed(apples[i].name + 29, "more than there is room for");
        move(to + place, file + at, length); begin[i] = place; place = (place + length + 15) & ~15ul;      /* move() writes up to 31 bytes more; the next list or nothing lies there */
    }
    const u32 mine = le32((const u8 *)own) ? le32((const u8 *)own + 20) : 0;
    if (le32((const u8 *)own)) { if (mine > (OWN_ROOM - 24) / 24 || !(number[2] = trust_module((const u8 *)own, 24 + 24 * (u64)mine))) return failed("our list", "no list that the kernel would take"); begin[2] = room - OWN_ROOM; }
    const u32 lists = number[2] ? 3 : 2; one.ours = number[2];
    for (u32 i = 0; i < lists; i++) {
        if (i < 2 && trust_module((const u8 *)to + begin[i], 24 + 24 * (u64)number[i]) != number[i]) return failed(apples[i].name + 29, "was not copied right");
        for (u32 k = 0; k < i; k++) { int same = 1; for (int b = 4; b < 20; b++) same &= *(volatile u8 *)(to + begin[i] + b) == *(volatile u8 *)(to + begin[k] + b); if (same) return failed("lists of programs", "two with one name"); }
        wle((u8 *)to + 4 + 4 * i, begin[i]);
    }
    wle((u8 *)to, lists); const u64 end = number[2] ? room : (place + 0x3fff) & ~0x3ffful; for (int i = 0; i < 8; i++) *(volatile u8 *)(told + 8 + i) = end >> 8 * i;
    hex("[drive] programs that count as Apple's: ", number[0]); hex(" for macOS, ", number[1]); hex(" for the small system, ours ", number[2]);
    if (number[2]) { u32 sum = ~0u; for (u32 i = 0; i < 24 + 24 * number[2]; i++) __asm__("crc32b %w0, %w0, %w1" : "+r"(sum) : "r"(*(volatile u8 *)(own + i))); hex(", CRC-32 ", (u32)~sum); }
    puts_("\n"); return 1;
}

/* Do the macOS that starts and the kernel with its drivers belong together? Both say the long version: macOS in its approval, which the local policy names, so that it is right in the middle of an update, too; the image in the tree, where pack.py puts it (--restore-version). An older kernel under a newer macOS comes to no desktop.
 * If one of them does not say it, this is not compared. Preboot is mounted in s->apfs; `room`: for a small file */
static int same_version(struct scratch *s, u8 *chosen, u8 *e, char *path, const char *group, u64 room, const u8 *ticket, u32 size)
{
    char its[32], ours[32], build[16], there[16]; u32 n; u8 *const properties = child(chosen, e, "manifest-properties"); h32 have = 0; const u8 *const love = properties ? prop(properties, "love", &have, 0) : 0;
    const int known = manifest_text(ticket, size, "love", its, sizeof its); u32 k = 0; for (; love && k < have && k < sizeof ours - 1 && love[k] > 32 && love[k] < 127; k++) ours[k] = love[k];
    ours[k] = 0; if (known < 1 || !k) { puts_(known < 1 ? "[drive] the approval does not say the version of this macOS: not compared\n" : "[drive] the image does not say for which version of macOS it is: not compared\n"); return 1; }
    puts_("[drive] macOS "); puts_(its); puts_(", the image is for "); puts_(ours); puts_("\n"); if (same_text(its, ours)) return 1;
    n = text(one.named, 0, "macOS"); char version[16];                          /* a name for people, if the file that has it speaks of the same macOS */
    (void)text(path, text(path, text(path, 0, "/"), group), "/restore/SystemVersion.plist");
    if (!boot_build(its, build) && !load(&s->apfs, path, room, &have) && stage_string((const u8 *)room, have, "ProductBuildVersion", there, sizeof there) > 0 && same_text(there, build) && stage_string((const u8 *)room, have, "ProductVersion", version, sizeof version) > 0) (void)text(one.named, text(one.named, n, " "), version);
    (void)failed(one.named, "it is on this drive, but its start files are not on FIRMWARE"); one.advice = ADD; return 0;
}

/* A manifest for AppleVPBootPolicy, as Apple's loader leaves it: in /chosen/boot-object-manifests a name with eight bytes of address and eight of length, there the bare manifest (IM4M), not the file around it. Only these two are read from there: the local
 * policy ("lpol") and the approval of this macOS, by the name of the iBoot that lies in the same folder ("ibot"). From a wrong lpol the extension makes a panic, so the copy is compared. Without the node or the name nothing is handed on */
static int manifest(u8 *chosen, u8 *e, const char *name, const u8 *from, u32 size)
{
    u8 *const node = child(chosen, e, "boot-object-manifests"), *const told = node ? value(node, name, 16) : 0, hash[48];       /* looked for only here, as in trust_lists() */
    if (!told) return 1;
    const u64 to = le64(told), room = le64(told + 8);
    if (!to || to & 0x3fff || room != 0x4000) return failed(name, "the room for it is not as expected");
    if (!size || size > room) return failed(name, "more than there is room for");
    write((u8 *)to, from, size); for (u32 i = 0; i < size; i++) if (*(volatile u8 *)(to + i) != from[i]) return failed(name, "was not copied right");
    for (int i = 0; i < 8; i++) *(volatile u8 *)(told + 8 + i) = (u64)size >> 8 * i;
    sha384((const u8 *)to, size, hash); puts_("[drive] handed on: "); puts_(name); hex(", bytes ", size); short_hash(", ", hash); puts_("\n"); return 1;
}

/* AppleVPBootPolicy makes a panic, early in the kernel's start, of nearly everything that does not fit in a local policy; and one that is bound to a number not yet in force loses that number, if this is not the start after the installation. So what can be known here is
 * looked at first: 0, or why the policy is not handed on; the start is then as without it. The signature is not looked at: only Apple's extension knows whose it takes */
static const char *unfit(u8 *chosen, const u8 *m, u32 size, const u8 *numbers, const u8 *misc, int kept, int post, const u8 *group, u64 id)
{
    static const u8 payload[22] = "\x30\x14\x16\x04IM4P\x16\x04lpol\x16\x03" "1.0\x04\x01"; u8 v[48], first[48], other[48]; int a = 0, b = 0;      /* the same in every local policy; its last byte is 0 */
    static const struct { const char *tag, *name; } same[] = { { "CHIP", "chip-id" }, { "BORD", "board-id" }, { "SDOM", "security-domain" }, { "CPRO", "certificate-production-status" }, { "CSEC", "certificate-security-mode" } };
    if (!size || size > 0x4000) return "longer than the 16 KiB that it may have";
    if (kept != 24) return "the settings do not say how far its numbers are (boop-storage-misc)";
    if (misc[1] == 2 || (misc[0] == 2 && !post)) return "its numbers are being changed, and this is not the start for that";
    if (policy_value(m, size, "ECID", v, 8) != 1 || le64(v) != id) return "it is not for this unique-chip-id";
    for (u32 i = 0; i < sizeof same / sizeof *same; i++) {
        const u8 *const ours = value(chosen, same[i].name, 4); if (!ours || policy_value(m, size, same[i].tag, v, 4) != 1) return "it does not say for which kind of machine it is";
        for (int k = 0; k < 4; k++) if (v[k] != ours[k]) return "it is for another kind of machine";
    }
    if (policy_value(m, size, "vuid", v, 16) != 1) return "it names no volume group";
    for (int i = 0; i < 16; i++) if (v[i] != group[i]) return "it is for another volume group";
    if (policy_value(m, size, "rpnh", v, 48) != 1) return "it does not say the number of the recovery system";
    sha384(numbers, 16, first); sha384(numbers + 16 * 6, 16, other); for (int i = 0; i < 48; i++) { a |= v[i] ^ first[i]; b |= v[i] ^ other[i]; }
    if (a && b) return "it is for another number of the recovery system";
    if (policy_value(m, size, "DGST", v, 48) != 1) return "it does not say what it signs";
    sha384(payload, sizeof payload, first); for (int i = 0; i < 48; i++) if (v[i] != first[i]) return "it signs something else than a local policy";
    return 0;
}

/* The installed macOS, told what Apple's own loader tells it (boot.h). Which one: the settings' boot-volume names its volume group. For how it may start there is a local policy on the boot container (ISC), found by a number in the settings; it
 * names the approval of this macOS by its fingerprint, and that is also the name of the folder on Preboot with its boot files. From there: the fingerprint of the sealed system volume, which the kernel compares with the one on the drive.
 * The kernel itself is ours, from the image. After an installation the settings say one-time-boot-command = post-upgrade: Apple's small system (BaseSystem) then starts first, puts the last things in their place and restarts. Like Apple's loader
 * this takes that word out of the settings, but only in memory: if nothing comes of the start, the chip still has it. Nothing is ever written to the drive or the chip here.
 * Behind "Erase All Content and Settings" there is no local policy, and macOS starts without one (before.h): the same approval as before, with none of what a policy can allow */
static int macos(struct disk d, struct scratch *s, u64 file, u8 *line, const u8 *root_, u8 *chosen, u8 **end, u64 id)
{
    static const struct { const char *name, *tag; u32 width; } told[] = { { "lp-nsih", "nsih", 48 }, { "lp-lpnh", "lpnh", 48 }, { "lp-rpnh", "rpnh", 48 }, { "lp-spih", "spih", 48 }, { "lp-stng", "stng", 8 },
        { "lp-smb0", "smb0", 4 }, { "lp-smb1", "smb1", 4 }, { "lp-smb2", "smb2", 4 }, { "lp-hrlp", "hrlp", 1 } };
    u8 *e = *end, *const bank = value(chosen, "nvram-proxy-data", SETTINGS_BANK), *const hashes = child(chosen, e, "secure-boot-hashes"), *const asmb = child(chosen, e, "asmb"), *const approval = value(chosen, "boot-manifest-hash", 48);
    u8 *const uuid = value(chosen, "boot-uuid", 37), *const preboot = value(chosen, "apfs-preboot-uuid", 37), *const place = value(chosen, "boot-objects-path", 140), *const snapshot = value(chosen, "root-snapshot-name", 85);
    u8 *const system = hashes ? value(hashes, "system-volume-auth-blob", ROOT_HASH) : 0, *const base = hashes ? value(hashes, "base-system-volume-auth-blob", ROOT_HASH) : 0;
    if (!asmb || !approval || !uuid || !preboot || !place || !snapshot || !system || !base) return failed("tree", "no room for what macOS is told");
    char setting[128], once[32], group[37], hex96[97], path[256], name[85]; u8 bytes[16], numbers[112] = { 0 }, misc[24], hash[48], nsih[48], v[48], blob[ROOT_HASH]; u32 size = 0, at = 0, length = 0, n; u64 theirs, start; int r;

    if (!one.volume[0]) return failed("settings", "no boot-volume");
    text(setting, 0, one.volume);                                               /* of 127 letters at most (stage.h) */
    if (boot_group(setting, group, bytes)) return failed("settings", "boot-volume names no volume group");
    const int numbered = settings_bytes(bank, "boop-storage-nonces", numbers, sizeof numbers) == sizeof numbers; if (!numbered && (one.first || settings_there(bank, "boop-storage-nonces"))) return failed("settings", "no numbers for a local policy (boop-storage-nonces)");
    if (!(start = gpt_find(d, gpt_isc, 0, s->queues + 5 * BLOCK))) return failed("boot container", "no such partition");
    if ((r = apfs_open(&s->apfs, d, start)) || (r = apfs_mount(&s->apfs, "iSCPreboot", APFS_PREBOOT))) return failed("iSCPreboot", apfs_error(r));
    const int kept = boot_policy_state(bank, misc); r = APFS_NOT_FOUND;
    for (int slot = boot_policy_slot(misc, kept); numbered; slot = 1) {
        sha384(numbers + 16 * slot, 16, hash); (void)boot_policy_path(group, numbers + 16 * slot, path);
        r = load(&s->apfs, path, file, &size);
        if (r != APFS_NOT_FOUND || slot == 1) { puts_("[drive] local policy: "); puts_(slot == 1 ? "the one in force" : "the proposed one"); short_hash(", ", hash); puts_(r == APFS_NOT_FOUND ? ", is not there\n" : "\n"); break; }
    }
    const int bare = r == APFS_NOT_FOUND && !one.first; if (r && !bare) return failed("local policy", apfs_error(r));
    const u8 *const policy = (const u8 *)file;
    if (!bare) {
    if (img4_manifest(policy, size, &at, &length)) return failed("local policy", "not an IMG4 with a manifest");
    if (!ticket_id(policy + at, length, &theirs) && theirs != id) return failed("local policy", "is for another unique-chip-id");
    if (policy_value(policy + at, length, "lpnh", v, 48) != 1) return failed("local policy", "does not say its own number");
    for (int i = 0; i < 48; i++) if (v[i] != hash[i]) return failed("local policy", "is for another number than its name says");
    if (policy_value(policy + at, length, "nsih", nsih, 48) != 1) return failed("local policy", "names no macOS");
    for (u32 i = 0; i < sizeof told / sizeof *told; i++) {
        u8 *const to = value(asmb, told[i].name, told[i].width); if (!to) return failed(told[i].name, "no room in the tree");
        if ((r = policy_value(policy + at, length, told[i].tag, v, told[i].width)) < 0) return failed(told[i].name, "the local policy has it in another form");
        if (r) write(to, v, told[i].width); else e = drop(asmb, told[i].name, e);                      /* one that is not said must not be there: 0 would say something else */
    }
    }

    for (u32 i = 0; (start = gpt_find(d, gpt_apfs, i, s->queues + 5 * BLOCK)); i++) if (!apfs_open(&s->apfs, d, start) && !apfs_look(&s->apfs, 0, APFS_SYSTEM, bytes)) break;
    if (!start) return failed("macOS", "no drive with a system volume of that group");
    const int sealed = apfs_sealed(&s->apfs);
    if ((r = apfs_mount(&s->apfs, 0, APFS_PREBOOT))) return failed("Preboot", apfs_error(r));
    if (bare) {
        if (!before_active(&s->apfs, group, s->queues + 5 * BLOCK, nsih)) return failed("local policy", "there is none, and the volume Preboot does not say with which approval this macOS started last");
        h32 letters = 0; const u8 *const kind = prop((u8 *)root_, "target-sub-type", &letters, 0); const int cryptexes = kind && letters && !kind[letters - 1] && before_cryptexes(&s->apfs, group, (const char *)kind, id, (u8 *)file, v);
        const int counted = kept == 24 && le64(misc + 12);                      /* the cryptexes' count of the last policy, which AppleVPBootPolicy keeps there */
        for (u32 i = 0; i < sizeof told / sizeof *told; i++) {
            u8 *const to = value(asmb, told[i].name, told[i].width); const int which = same_text(told[i].tag, "nsih") ? 1 : cryptexes && same_text(told[i].tag, "spih") ? 2 : cryptexes && counted && same_text(told[i].tag, "stng") ? 3 : 0; if (!to) return failed(told[i].name, "no room in the tree");
            if (which) write(to, which == 1 ? nsih : which == 2 ? v : misc + 12, told[i].width); else e = drop(asmb, told[i].name, e);
        }
        puts_("[drive] no local policy, as behind an erase: macOS starts as it was approved, and nothing that a policy could allow is allowed"); if (cryptexes) short_hash(", cryptexes ", v); puts_(cryptexes ? "\n" : ", no approval for its cryptexes\n");
    }
    upper_hex(nsih, 48, hex96); n = text(path, text(path, text(path, text(path, 0, "/"), group), "/boot/"), hex96);
    if (n != 139) return failed("boot files", "their path has another length");
    write(place, (const u8 *)path, 140);
    const u64 ticket = file + 0x100000, root = file + 0x200000; u32 long_;
    text(path, n, "/System/Library/Caches/apticket.der"); if ((r = load(&s->apfs, path, ticket, &size))) return failed("apticket.der", apfs_error(r));
    sha384((const u8 *)ticket, size, hash); for (int i = 0; i < 48; i++) if (hash[i] != nsih[i]) return failed("apticket.der", bare ? "is not the one that its folder names" : "is not the one that the local policy names");
    if (ticket_id((const u8 *)ticket, size, &theirs)) return failed("apticket.der", "names no machine");
    if (theirs != id) return failed("apticket.der", "was given for another unique-chip-id");
    write(approval, hash, 48); if (!same_version(s, chosen, e, path, group, file + 0x200000, (const u8 *)ticket, size)) return 0;
    text(path, n, "/usr/standalone/firmware/root_hash.img4"); if ((r = load(&s->apfs, path, root, &long_))) return failed("root_hash.img4", apfs_error(r));
    if ((r = root_hash((const u8 *)root, long_, "isys", (const u8 *)ticket, size, blob))) return failed("root_hash.img4", r == -1 ? "of an unknown form" : "is not the one that the approval names");
    write(system, blob, ROOT_HASH); root_snapshot(blob, name); write(snapshot, (const u8 *)name, 85);

    const int post = one.first; (void)once;                                     /* also when the word is gone because such a start did not end */
    text(path, n, "/usr/standalone/firmware/base_system_root_hash.img4"); r = load(&s->apfs, path, root, &long_);
    if (!r && !root_hash((const u8 *)root, long_, "csys", (const u8 *)ticket, size, blob)) write(base, blob, ROOT_HASH);
    else return failed("base_system_root_hash.img4", r ? apfs_error(r) : "of an unknown form, or not the one that the approval names");
    if (!trust_lists(s, chosen, e, path, n, file + 0x300000, (const u8 *)ticket, size)) return 0;
    u8 *const job = value(chosen, "pitaya-setup", 4), *const protection = value(asmb, "lp-sip0", 8); char done[8], word[22]; boot_named("pitaya-setup-", group, word);
    const u32 ready = settings_text(bank, word, done, sizeof done) > 0 ? boot_job(done) : 0;
    if (one.trial && job && !ready) return failed("The new version", "PitayaSetup has still to do its work in the one that is there");      /* as after an erase: it would begin it in a start that is for one time */
    if (one.trial && job) wle(job, ready);                                      /* so it is told the number that it has done: it installs nothing in such a start, and its folders are closed. Here, as later the tree may move */
    if (!post && job && protection && ready) {
        const u32 now = le32(protection), then = boot_protection(now, one.ours, one.trial ? ready : le32(job), done); for (int i = 0; i < 4; i++) *(volatile u8 *)(protection + i) = then >> 8 * i;
        if (then != now) puts_("[drive] what PitayaSetup installs is in its place: protected folders are closed\n");
    }
    if (one.other) (void)settings_drop(bank, "alt-boot-volume");                /* the choice is done with, whichever of the two starts: macOS saves the settings without it */
    /* A login in text in place of the desktop. What it takes goes together: the arguments, and the word in the tree by which the kernel lets launchd leave the window system out. Not if the tree has no place for that word, if there is no room for the arguments,
     * or if what macOS saves may be lost: then the start would come again and again */
    const int understood = !post && one.saves && value(chosen, "text-start", 4) && boot_text_words(line, 0), asked = post ? 0 : boot_text(bank, group, understood), console = asked > 0 && boot_text_words(line, 1);
    if (asked) puts_(console ? "[drive] macOS: a login in text in place of the desktop, for this start\n" : "[drive] macOS: the setting for a login in text does not count in this start: the desktop\n");
    if (settings_drop(bank, "one-time-boot-command") && !post) puts_("[chip] settings: an unknown one-time-boot-command, left out\n");
    /* Every start of an installed macOS on Apple silicon goes through the small system (the kernel's bsdmgroot_bootable): there launchd looks for work that waits, as a data volume still to be filled (.com.apple.templatemigration), and then changes to
     * the system volume. No argument for that; with -nobsdmgroot the data volume stayed empty. Only after an installation or update Apple's loader has two: from memory, and what to do */
    if (post && !argument(line, "-bsdmgroot-ramdisk -post-upgrade")) return 0;
    write(uuid, (const u8 *)group, 37); write(preboot, (const u8 *)group, 37);
    puts_("[drive] macOS: group "); puts_(group); short_hash(", approval ", nsih); short_hash(", system volume ", system + 16); puts_(sealed ? " (sealed)" : " (NOT sealed)"); puts_(post ? ", first start after the installation\n" : "\n");
    /* last of all, as this may move the tree behind it. The first is a promise: 2, all that a login in text takes is given in one start for the word, and what macOS saves in this start is there at the next one. An older planckBoot, which gives the keyboard alone, says 1 */
    u8 *const knows = value(chosen, "pitaya-text", 4); if (knows && understood) wle(knows, 2); else e = drop(chosen, "pitaya-text", e);
    u8 *const says = value(chosen, "text-start", 4); if (says && console) wle(says, 1); else e = drop(chosen, "text-start", e);
    if (post) { *end = without(chosen, "boot-object-manifests", e); puts_("[drive] the local policy is not handed on: it is only proposed at this start\n"); return 1; }
    u8 *const manifests = child(chosen, e, "boot-object-manifests");
    if (manifests && value(manifests, "lpol", 16)) {
        u8 volumes[16]; const char *const why = bare ? "there is none" : boot_group(setting, group, volumes) ? "the settings name no volume group" : unfit(chosen, policy + at, length, numbers, misc, kept, post, volumes, id);
        if (why) { puts_("[drive] the local policy is not handed on: "); puts_(why); puts_("\n"); e = drop(manifests, "lpol", e); }
        else if (!manifest(chosen, e, "lpol", policy + at, length)) return 0;
        if (size > 0x4000) { puts_("[drive] the approval is not handed on: longer than 16 KiB\n"); if (value(manifests, "ibot", 16)) e = drop(manifests, "ibot", e); }
        else if (!manifest(chosen, e, "ibot", (const u8 *)ticket, size)) return 0;
    }
    *end = e; return 1;
}

/* The volume on which Apple's installer leaves what its second stage takes. It stays open for update() */
static int update_volume(struct disk d, struct scratch *s)
{
    u64 start; for (u32 i = 0; (start = gpt_find(d, gpt_apfs, i, s->queues + 5 * BLOCK)); i++) if (!apfs_open(&s->apfs, d, start) && !apfs_mount(&s->apfs, VOLUME, 0)) return 1;
    return failed("volume " VOLUME, apfs_error(APFS_NO_VOLUME));
}

/* The installer's second stage: its RAM disk from the volume Update, with the approval that it was given. That hangs on the RAM disk itself, and only that one counts: an installation from Recovery leaves the same beside it, as apticket.der,
 * but one that began in the running macOS does not, and an older apticket.der may still lie there. That file counts only for a RAM disk on which nothing hangs. The one-time number has to fit in either case */
static int update(struct scratch *s, u64 file, u64 end, u8 *chosen, u8 *disk, u64 id)
{
    const u64 to = le64(disk), room = le64(disk + 8); struct apfs_file f; u64 theirs, at, size, ticket, t = clock_us(); u32 from = 0, bytes = 0; int r;
    u8 *const named = value(chosen, "boot-manifest-hash", 48); if (!named) return failed("tree", "no room for the approval's fingerprint");
    if ((r = apfs_find(&s->apfs, PATH, &f))) return failed(PATH, apfs_error(r));
    if (f.size < BLOCK || f.size > room + 2 * BLOCK || file + f.size + BLOCK > end) return failed(PATH, "of another size than there is room for");
    if ((r = apfs_read(&s->apfs, &f, 0, (void *)file, f.size))) { hex("[drive] status ", s->nvme.status); puts_("\n"); return failed(PATH, apfs_error(r)); }
    hex("[drive] " VOLUME PATH ": ", f.size); hex(" bytes, ms ", (clock_us() - t) / 1000); puts_("\n");
    const int own = img4_approval((const u8 *)file, f.size, &from, &bytes); const char *const what = own ? PATH : TICKET; if (own < 0) return failed(PATH, "no whole approval hangs on it");
    if (own) ticket = file + from;
    else {
        struct apfs_file g; ticket = (file + f.size + BLOCK - 1) & ~(u64)(BLOCK - 1);
        if ((r = apfs_find(&s->apfs, TICKET, &g)) || (r = g.size && g.size <= 0x100000 && ticket + g.size + BLOCK <= end ? APFS_OK : APFS_UNKNOWN) || (r = apfs_read(&s->apfs, &g, 0, (void *)ticket, g.size))) return failed(TICKET, apfs_error(r));
        if (*(volatile u8 *)ticket != 0x30) return failed(TICKET, "not DER");
        bytes = g.size;
    }
    if (bytes > 0x100000) return failed(what, "its approval is too long");
    if (ticket_id((const u8 *)ticket, bytes, &theirs)) return failed(what, "its approval names no machine");
    if (theirs != id) return failed(what, "its approval was given for another unique-chip-id");
    u8 hash[48]; sha384(value(chosen, "boot-nonce", 8), 8, hash);
    if (ticket_nonce((const u8 *)ticket, bytes, hash)) return failed(what, "its approval was given for another one-time number than the one in the settings");
    sha384((const u8 *)ticket, bytes, hash); write(named, hash, 48);
    short_hash(own ? "[drive] " VOLUME PATH ": the approval that hangs on it: " : "[drive] " VOLUME TICKET ": ", hash); puts_("\n"); t = clock_us();
    if (!im4p((const u8 *)file, BLOCK, f.size, "rdsk", &at, &size)) return failed(PATH, "not an IM4P with a RAM disk");
    if (!size || size > room || size % BLOCK || le32((const u8 *)file + at) == 0x32787662) return failed(PATH, "its contents do not fit, or are compressed");
    move(to, file + at, size);
    if (*(volatile u32 *)(to + 32) != 0x4253584e) return failed(PATH, "no APFS container in it");
    for (int i = 0; i < 8; i++) *(volatile u8 *)(disk + 8 + i) = size >> 8 * i;
    hex("[drive] RAM disk at ", to); hex(" size ", size); hex(" ms ", (clock_us() - t) / 1000); puts_("\n"); return 1;
}

