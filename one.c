/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * one.c: the loader of the image that is written once and serves every start: Apple's Recovery, the installer's second stage, the first start after the installation, and macOS. fetch.c is a part of it, and launch.c of that.
 * Each start chooses anew, by the settings on the flash chip, or in the partition in its place (partition.c), as planck.txt says (stage.c), and by what lies on the drive: settings that name a macOS which is not there are of an earlier life of the board, and lead to Recovery as on a new machine.
 * Of the board nothing is in the image: serial number, network address, memory, screen, stepping of the chip and random numbers come from its firmware or itself, and the machine's number for Apple (unique-chip-id) is always made of the serial number, the same in every stage.
 * NOTHING IS WRITTEN HERE, neither to the drive nor to the chip. What has to be remembered of a start for the next one stands in the memory below the kernel's, and travels in the settings that the kernel is handed, which saves them (stage.h).
 * There is no Linux behind this that would help, and a reset only repeats: so an error ends in a text on the screen and on the serial line, never in a reset. Before that, what can be read again is read again. */
#include "fetch.c"
#include "board.h"
#include "image.h"
#include "monitor.h"
#include "recovery.h"
#include "screen.h"
#include "stage.h"

/* In the page of the boot arguments, behind them: the three trees and what each stage's arguments have beside the common ones (pack.py, lay_out()) */
#define TABLE 0x800ul
struct table { char magic[8]; u64 tree[3][2]; char more[4][256]; char build[16]; u32 image; };
#define SCRATCH_AT 0xc0000000ul                 /* ours while this runs; the kernel does not get it before that. Recovery's disk and the RAM disk lie below it */
#define HIGHEST 0x200000000ul                   /* 8 GiB: of more memory this is what the kernel gets */
#define RAMDISK_ROOM 0x20000000ul               /* at most; macOS 26 takes some 210 MB of it, macOS 27 some 400 */
/* The record of the start before (stage.h), eight times: a few places do not outlive a restart on every board. The kernel's memory begins at 0x43000000 and its panic log at 0x42f80000, this loader ends below 0x41080000, and the firmware works below 1 GiB */
#define RECORDS 0x41800000ul
#define RECORDS_STEP 0x2a040ul
#define WAIT 15000000
#define LOW_MEMORY 0x3f000000ul                 /* as in launch.c: the firmware's tree is taken only from below this program */
/* The bar below the mark, of 65536: how far it is full when Recovery is in the memory, and how far the kernel may go on from there. Only if the kernel can take it over: then pack.py has put the two numbers into /chosen */
#define METER_LOADED 24576u
#define METER_KERNEL 32767u
#define PULL "Switch the power off and on to try again."
#define ANEW "If it says the same again, the drive has to be written anew, which erases it."

static struct { struct scratch *s; const u8 *board; u64 end, top, reading; u32 line, lost, final; u8 seed[256]; int card, store; u32 image; u8 owner[16]; struct partition part; u32 bar; } my;       /* card: the drive is the SD card, not the one at PCI Express; store: the settings are in the partition `part`, not on the chip */

/* The drive is left, for macOS's driver to start it anew. 0: it did not say that it has stopped */
static int drive_end(void)
{
    if (my.card) return card_stop();
    int r = 1; if (my.s->nvme.registers) { r = !nvme_stop(&my.s->nvme); drive_off(); } return r;
}
static __attribute__((noreturn)) void stop(const char *advice)
{
    puts_("[planckBoot] STOPPED, nothing started: "); puts_(one.what); puts_(": "); puts_(one.why); puts_(". "); puts_(advice); puts_("\n");
    screen_words(); screen_clear(); screen_say("planckBoot: this start has ended here.\n\n"); screen_say(one.what); screen_say(": "); screen_say(one.why); screen_say(".\n\nNothing was changed on the drive. "); screen_say(advice); screen_say("\n");
    if (my.s) (void)drive_end();                                                /* last: a drive that no longer answers takes its time */
    for (;;) __asm__ volatile("wfe");
}
/* Text on the screen: a word for developers in the boot arguments. Without it a start shows the mark, and the kernel its bar */
static int asks(const u8 *line)
{
    for (u32 i = 0; i < 1022 && line[i]; i++) if (line[i] == '-' && line[i + 1] == 'v' && (!i || line[i - 1] == ' ') && (!line[i + 2] || line[i + 2] == ' ')) return 1;
    return 0;
}
static void rest(u64 us) { const u64 t = clock_us(); while (clock_us() - t < us) ; }

/* ---- the drive: whatever does not come at the first time is asked for again, with a new start of the link and the drive ---- */
static int drive_begin(void)
{
    u64 registers; int r;
    if (my.card) {                                                              /* it asks again by itself (SDHost.hpp) */
        if (!card_start(my.s->card, clock_us)) return 1;
        hex("[drive] SD card: not found, ", card_said[0]); puts_("\n"); return failed("The SD card", "the Pi was started from it, but now it does not answer");
    }
    for (int i = 0; i < 3; i++) {
        if (i) { drive_off(); rest(200000); }
        if (drive(&registers)) { (void)failed("The NVMe drive", "it does not answer. Is its cable in place?"); continue; }
        if (!(r = nvme_start(&my.s->nvme, registers, my.s->queues, clock_us))) return 1;
        hex("[drive] start: error ", -r); hex(" status ", my.s->nvme.status); puts_("\n"); (void)failed("The NVMe drive", "it answers, but does not start");
    }
    return 0;
}
static int get_again(u64 byte, void *to, u64 bytes)
{
    for (int i = 0; my.card; i++) {
        const int r = card_read(byte, to, bytes); if (!r || (r == CARD_FORM && card_bytes())) return r;
        hex("[drive] SD card: not read: byte ", byte); hex(" error ", card_said[1]); hex(" status ", card_said[2]); hex(" try ", i + 1); puts_("\n");
        if (i || !drive_begin()) { my.lost = 1; return -1; }
    }
    for (int i = 0;; i++) {
        const int r = nvme_read(&my.s->nvme, byte, to, bytes); if (!r || r == NVME_FORM) return r;                 /* the latter: a place that is not on the drive; asking again does not help */
        hex("[drive] not read: byte ", byte); hex(" error ", -r); hex(" status ", my.s->nvme.status); hex(" try ", i + 1); puts_("\n");
        if (i == 3) break;
        if (i || r != NVME_FAILED) { drive_off(); rest(200000); if (!drive_begin()) break; }
    }
    my.lost = 1; return -1;
}
static int again(void *unused, u64 byte, void *to, u64 bytes) { (void)unused; const u64 t = clock_us(); const int r = get_again(byte, to, bytes); my.reading += clock_us() - t; return r; }       /* a struct disk's read() */

/* 1: such a volume is on the drive; 0: it is not; -1: not known, as a container is damaged */
static int there(struct disk d, const char *volume, u32 role, const u8 *group)
{
    u64 start; int unsure = 0;
    for (u32 i = 0; (start = gpt_find(d, gpt_apfs, i, my.s->queues + 5 * BLOCK)); i++) { int r = apfs_open(&my.s->apfs, d, start); if (!r) r = apfs_look(&my.s->apfs, volume, role, group); if (!r) return 1; if (r != APFS_NO_VOLUME && r != APFS_NONE) unsure = 1; }
    return unsure ? -1 : 0;
}

static const char *the_drive(void) { return my.card ? "The SD card" : "The NVMe drive"; }
static int config(struct disk d, const char **advice)
{
    static const char *const whys[] = { "there is no macOS for this Pi on it", "there is no macOS for this Pi on it", "its list of partitions is damaged", "its sectors have 4096 bytes, and planckBoot needs a drive with 512", "it did not read, also when asked again" };
    u8 text[1024]; const u64 start = gpt_find(d, gpt_efi, 0, my.s->queues + 5 * BLOCK); *advice = PULL " " ANEW;
    if (!start) {
        int k = gpt_look(d, my.s->queues + 5 * BLOCK); if (my.lost) k = GPT_UNREAD;        /* a drive that did not read, if only once, is not called empty or damaged */
        *advice = k == GPT_UNREAD ? PULL : k == GPT_LARGE ? "Another drive is needed." : k == GPT_DAMAGED ? PULL " " ANEW : my.card ? "If macOS is on another drive, take the SD card out, then switch the power off and on." : "If macOS is on an SD card, the Pi has to be started from that.";
        return failed(the_drive(), whys[k]);
    }
    const int n = fat_file(d, start, gpt_bytes, "PLANCK  TXT", text, sizeof text, my.s->queues + 5 * BLOCK);
    if (n == FAT_NO_FILE) *advice = "Put it back there, with one line: settings=chip or settings=partition.";
    if (n < 0) return failed("planck.txt", n == FAT_NO_FILE ? "is not on FIRMWARE" : n == FAT_READ ? "the drive did not read" : n == FAT_TOO_LONG ? "is longer than 1024 bytes" : "FIRMWARE is damaged or not FAT32");
    const int c = stage_config(text, n); *advice = "It can be mended on any computer.";
    return c > 0 ? c : failed("planck.txt", "needs one line settings=chip or settings=partition, and besides it only lines with #");
}

/* settings=partition: a partition of this drive is in place of the flash chip. It goes behind the kernel, where the kernel leaves the memory alone, and its driver works on that copy. From then on chip_read() reads there. The chip is not even asked */
static int store(struct disk d, u8 *spare, struct stage *c, const char **advice)
{
    struct partition *const p = &my.part; const u64 t = clock_us(), to = (my.top + 0x3fff) & ~0x3ffful; int r = PARTITION_OWNER; for (int i = 0; i < 16; i++) if (my.owner[i]) r = 0;       /* zeros: it could not be made */
    if (!r) r = partition_find(d, my.s->queues + 5 * BLOCK, p);
    if (!r) r = partition_load(d, p, my.owner, (u8 *)to);
    if (!r && my.card) card_serial(p->drive); else if (!r) r = partition_drive(p, my.s->nvme.serial);
    if (!r) r = partition_settings(p, my.s->bank, spare, c);
    if (r) return failed("PitayaNOR, the partition for the settings", partition_error(r, advice));
    my.top = to + PARTITION_SIZE; my.lost = 0;                                  /* a block that does not read costs the last save, not the start */
    puts_("[partition] PitayaNOR, "); puts_(p->named ? "this Pi's" : "nobody's yet"); hex(": at byte ", p->start); hex(", in the memory at ", to); hex(", blocks that do not read ", p->unread); hex(", ms ", (clock_us() - t) / 1000); puts_("\n"); return 1;
}

/* Numbers from the chip's own generator (RNG200), set up as in launch.c, enter(), which does so again for the kernel. Registers and steps: NetBSD's rng200.c, OpenBSD's bcm2711_rng.c (CREDITS.md) */
static u32 generator(u32 *w)
{
    u32 n = 0; R32(RNG) &= ~0x1fffu; R32(RNG + 0x18) = ~0u; R32(RNG + 8) |= 1; R32(RNG + 4) |= 1; R32(RNG + 4) &= ~1u; R32(RNG + 8) &= ~1u; R32(RNG) = (R32(RNG) & ~0x1fffu) | 1;
    for (const u64 t = clock_us(); n < 64 && clock_us() - t < 400000 && !(R32(RNG + 0x18) & 0x80000020);) if (R32(RNG + 0x24) & 0xff) w[n++] = R32(RNG + 0x20);
    return n;
}

static void watchdog(void)
{
    if ((R32(0x107d20001c) & 0x30) == 0x20) { R32(0x107d20001c) = 0x5a000000 | 0x102; __asm__ volatile("dsb sy"); puts_("[planckBoot] the watchdog was running: off\n"); }
}

static void put64(u8 *to, u64 v) { for (int i = 0; i < 8; i++) *(volatile u8 *)(to + i) = v >> 8 * i; }

/* ---- the second file: Recovery and the installer's second stage have a kernel collection of their own in recovery.img, if pack.py made two files. It is looked at whole before anything of macos.img in the memory is given up for it ---- */
#define SECOND_AT 0xc4000000ul                  /* read to here; the kernel never sees it. Every board with 4 GB has this memory */
#define SECOND_MOST 0x10000000u
static int other(struct disk d, u64 *entry, u64 *args)
{
    static const char what[] = "recovery.img"; const u64 low = *(volatile u64 *)(*args + 16), t = clock_us(); struct image i; u32 shift;
    if (((const struct table *)(*args + TABLE))->tree[0][1]) return 1;          /* Recovery is in macos.img itself, or was laid over it already */
    my.final = 1; const u64 start = gpt_find(d, gpt_efi, 0, my.s->queues + 5 * BLOCK), room = gpt_bytes; if (!start) return failed(what, "the partition FIRMWARE is not there");
    const int n = fat_large(d, start, room, "RECOVERYIMG", (u8 *)SECOND_AT, SECOND_MOST, my.s->queues + 5 * BLOCK, &shift);
    if (n < 0) return failed(what, n == FAT_NO_FILE ? "is not on FIRMWARE. Recovery needs it; macOS does not" : n == FAT_READ ? "the drive did not read" : n == FAT_TOO_LONG ? "is too large" : "the file system FIRMWARE is damaged");
    const int r = image_look((const u8 *)SECOND_AT + shift, n, low, SCRATCH_AT - PARTITION_SIZE - 0x4000, &i);
    if (r) { hex("[recovery.img] error ", -r); hex(" bytes ", n); hex(" piece ", i.bad); puts_("\n"); }
    if (r) return failed(what, r == IMAGE_NONE ? "is something else" : r == IMAGE_OLDER ? "was made by an older pack.py: make both files anew" : r == IMAGE_NEWER ? "is newer than macos.img: make both files anew" : r == IMAGE_ROOM ? "is too large" : "is damaged");
    u64 screen_[6]; for (int k = 0; k < 6; k++) screen_[k] = ((volatile u64 *)(*args + 40))[k];
    u64 top = i.top; if (my.store) { top = (top + 0x3fff) & ~0x3ffful; partition_move((u8 *)top); top += PARTITION_SIZE; }     /* first: it lies where a piece may go */
    image_lay((const u8 *)SECOND_AT + shift, &i, 0); __asm__ volatile("dsb sy");
    *entry = i.entry; *args = i.args; my.top = top; for (int k = 0; k < 6; k++) ((volatile u64 *)(*args + 40))[k] = screen_[k];
    const u8 *const line = (const u8 *)*args + 108; my.line = 0; while (my.line < 1023 && line[my.line]) my.line++;
    const struct table *const own = (const struct table *)(*args + TABLE); for (int k = 0; k < 8; k++) if (own->magic[k] != "PISTAGES"[k]) return failed(what, "it was not packed for this loader");
    if (!own->tree[0][1] || !own->tree[1][1]) return failed(what, "it has no tree for Recovery");
    hex("[recovery.img] laid out: bytes ", n); hex(" pieces ", i.pieces); hex(" top ", i.top); hex(" ms ", (clock_us() - t) / 1000); puts_("\n"); my.final = 0; return 1;
}

/* ---- the stages ---- */
static u32 line_of;
static void shown(u32 scale) { screen_mark(scale); if (my.bar) screen_bar(my.bar = scale, 0); }
/* Where the kernel is told of the bar. 0: it does not know it */
static int meter(u8 *tree, u8 *e, u32 from)
{
    u8 *const chosen = node_end(tree, e, 0) ? child(tree, e, "chosen") : 0, *const a = chosen ? value(chosen, "progress-meter-start", 4) : 0, *const b = chosen ? value(chosen, "progress-meter-end", 4) : 0;
    if (!a || !b) return 0;
    wle(a, from); wle(b, METER_KERNEL); return 1;
}
static void loaded(u32 done, u32 all)
{
    if (my.bar) screen_bar(my.bar, (u64)METER_LOADED * done / all);
    if (done % 128 == 0) puts_(".");
    if (done % 32 && done != all) return;
    char t[8]; u32 p = done * 100 / all, n = 0; if (p >= 100) t[n++] = '0' + p / 100; if (p >= 10) t[n++] = '0' + p / 10 % 10; t[n++] = '0' + p % 10; t[n++] = ' '; t[n++] = '%'; t[n] = 0;
    screen_line(line_of); screen_say("Reading: "); screen_say(t);
}
static int recovery(struct disk d, u8 *chosen, u8 *map, u64 *top)
{
    static const char what[] = "Recovery"; u8 *const disk = value(map, "PiDisk", 16), *const uuid = value(chosen, "boot-uuid", 37), *const table = (u8 *)my.s + SCRATCH_ROOM; struct recovery r; char name[37]; u64 t = clock_us(); int e;
    if (!disk || !uuid) return failed("tree", "no room for Recovery's disk");
    const u64 start = gpt_find(d, gpt_recovery, 0, my.s->queues + 5 * BLOCK), size = gpt_bytes; if (!start) return failed(what, "its partition RecoveryImage is not on the drive");
    if ((e = recovery_head(d, start, size, table, &r))) return failed(what, e == RECOVERY_READ ? "the drive did not read" : e == RECOVERY_NONE ? "nothing was written into its partition" : "the head of its partition is damaged");
    line_of = screen_row(); my.reading = 0; e = recovery_load(d, start, table, &r, *top, SCRATCH_AT - *top, loaded); puts_("\n");
    if (e) { hex("[drive] Recovery: piece ", r.piece); hex(" of ", r.pieces); hex(" tries ", r.tries); puts_("\n"); return failed(what, e == RECOVERY_READ ? "the drive did not read" : e == RECOVERY_ROOM ? "it is larger than the place for it" : "a piece of it is damaged on the drive"); }
    hex("[drive] Recovery at ", *top); hex(" bytes ", r.bytes); hex(" pieces ", r.pieces); hex(" read again ", r.again); hex(" ms ", (clock_us() - t) / 1000); hex(", of them the drive ", my.reading / 1000); puts_("\n");
    if (recovery_volume(&my.s->apfs, *top, r.bytes, name)) return failed(what, "no volume in its disk");
    const u64 whole = (r.bytes + 0x3fff) & ~0x3ffful; put64(disk, *top); put64(disk + 8, whole); write(uuid, (const u8 *)name, 37); *top += whole; return 1;
}
static int second(struct disk d, const struct table *t, u8 *chosen, u8 *map, u64 *top, u64 id)
{
    u8 *const disk = value(map, "RAMDisk", 16); const u64 file = (u64)my.s + SCRATCH_ROOM; u32 n; char build[16]; if (!disk) return failed("tree", "no room for a RAM disk");
    /* Which macOS did Apple send? Its programs start only with the extensions of their own build, and those are in the image. This comes first: of another macOS nothing else has to fit */
    if (!update_volume(d, my.s)) return 0;
    const int r = load(&my.s->apfs, "/Info.plist", file, &n);
    if (r || stage_string((const u8 *)file, n, "Build", build, sizeof build) < 1) puts_("[drive] which build of macOS this is, is not said: not compared\n");
    else {
        puts_("[drive] macOS of the build "); puts_(build); puts_(", the image is for "); puts_(t->build); puts_("\n");
        if (t->build[0] && !same_text(build, t->build)) { my.final = 1; return failed("macOS", "Apple's installer has fetched another build than this drive's drivers are for. A newer image is needed"); }
    }
    if (*top >= SCRATCH_AT) return failed("RAM disk", "the kernel leaves no room for it");
    const u64 room = SCRATCH_AT - *top; put64(disk, *top); put64(disk + 8, room < RAMDISK_ROOM ? room & ~0x3ffful : RAMDISK_ROOM);
    if (!update(my.s, file, my.end < 1ull << 32 ? my.end : 1ull << 32, chosen, disk, id)) return 0;
    *top += (le64(disk + 8) + 0x3fff) & ~0x3ffful; return 1;
}

/* Wi-Fi and Bluetooth: the radio chip keeps no firmware, its driver brings it. The files lie on FIRMWARE, go behind what is there in memory, and the tree says where; the addresses are the board's. If a file or the address is missing, the node goes away and no driver starts for it. Never an address on the serial line. The tree's new end */
/* The drivers read these files past the caches. The MMU is off here, so what is written lies in the memory; with caches on, it would have to be cleaned out of them first */
static u8 *wireless(struct disk d, u8 *tree, u8 *e, u64 *top)
{
    static const struct { const char *node, *address, *alias, *without; struct { const char *name; u32 most; } files[4]; } radio[] = {
        { "cyw43455", "local-mac-address", "wifi0", "without Wi-Fi", { { "brcmfmac43455-sdio.bin", 4 << 20 }, { "brcmfmac43455-sdio.clm_blob", 1 << 20 }, { "brcmfmac43455-sdio.txt", 64 << 10 }, { 0, 0 } } },
        { "bluetooth", "local-bd-address", "bluetooth", "without Bluetooth", { { "BCM4345C0.hcd", 256 << 10 }, { 0, 0 } } } };
    const u32 lost = my.lost;                                                   /* a file that does not read costs its radio, not the start */
    for (u32 i = 0; i < sizeof radio / sizeof *radio; i++) {
        u8 *const io = child(tree, e, "arm-io"), *const node = io ? child(io, e, radio[i].node) : 0; if (!node) continue;
        u32 count = 0; while (radio[i].files[count].name) count++;
        u8 *const to = value(node, radio[i].address, 6), *const places = value(node, "firmware", 16 * count); u8 address[6]; u64 at = *top; u32 k = 0; const char *why = 0;
        if (!to || !places) why = "no room in the tree"; else if (!board_radio(my.board, FDT_MAX, radio[i].alias, radio[i].address, address)) why = "the firmware names no address for it";
        const u64 start = why ? 0 : gpt_find(d, gpt_efi, 0, my.s->queues + 5 * BLOCK), room = gpt_bytes; if (!why && !start) why = "the partition table was not read";
        for (; !why && k < count; k++) {
            const int n = at + radio[i].files[k].most > SCRATCH_AT ? FAT_TOO_LONG : fat_file(d, start, room, radio[i].files[k].name, (u8 *)at, radio[i].files[k].most, my.s->queues + 5 * BLOCK);
            if (n <= 0) { why = n == FAT_NO_FILE ? "is not on FIRMWARE" : n == FAT_TOO_LONG ? "is too large" : n == 0 ? "is empty" : "was not read"; puts_("[radio] "); puts_(radio[i].files[k].name); puts_(" "); break; }
            u32 sum = ~0u; for (int b = 0; b < n; b++) __asm__("crc32b %w0, %w0, %w1" : "+r"(sum) : "r"(*(volatile u8 *)(at + b)));
            put64(places + 16 * k, at); put64(places + 16 * k + 8, n); puts_("[radio] "); puts_(radio[i].files[k].name); hex(": bytes ", n); hex(", CRC-32 ", (u32)~sum); puts_("\n"); at = (at + n + 0x3fff) & ~0x3ffful;
        }
        if (why) { if (k == 0 && (!to || !places || !start)) puts_("[radio] "); puts_(why); puts_(": "); puts_(radio[i].without); puts_("\n"); e = without(io, radio[i].node, e); continue; }
        write(to, address, 6); *top = at;
    }
    my.lost = lost; return e;
}

/* A node vram at the root of the tree: memory in which pictures for the screen lie in one piece, for the display's driver. Its size is the tree's; its place is the end of the memory, which planckBoot fills in. Only on a chip of the stepping D0, whose display can show pictures from there. Answers where the kernel's own memory ends */
static u64 pictures(u8 *tree, u8 **e)
{
    u8 *const node = child(tree, *e, "vram"), *const reg = node ? value(node, "reg", 12) : 0; const u32 size = reg ? le32(reg + 8) : 0; if (!node) return my.end;
    const char *const why = board_stepping(my.board, FDT_MAX) != 'd' ? "this chip's display cannot use it" : size < 64u << 20 || size % 0x4000 || size > (my.end - (1ul << 30)) / 4 ? "its size is not possible here" : 0;
    if (why) { *e = without(tree, "vram", *e); puts_("[board] vram: left out, "); puts_(why); puts_("\n"); return my.end; }
    put64(reg, my.end - size); hex("[board] vram at ", my.end - size); hex(" bytes ", size); puts_("\n"); return my.end - size;
}
/* A node sound at the root: which channels of the DMA the sound driver uses, and by which requests. The tree has the numbers of the stepping D0; on another one they would name something else */
static u8 *sound(u8 *tree, u8 *e)
{
    if (!child(tree, e, "sound") || board_stepping(my.board, FDT_MAX) == 'd') return e;
    puts_("[board] sound: left out, its numbers are those of a D0\n"); return without(tree, "sound", e);
}
/* With FileVault on, macOS asks for the password before it can read its own volume with the graphics files. They are on FIRMWARE once more, in one file with the head of Recovery's partition; the kernel uses it for that page alone, and only with the sum that pack.py has written into the tree.
 * It is loaded only if the volume of the macOS that starts is encrypted. If anything is missing, the page comes without them. The tree's new end */
#define PAGE_MOST 0x8000000u
static u8 *password_page(struct disk d, u8 *tree, u8 *e, const char *volume, u64 *top)
{
    u8 *const chosen = child(tree, e, "chosen"), *const map = chosen ? child(chosen, e, "memory-map") : 0, *const told = map ? value(map, "PitayaPage", 16) : 0; if (!told) return e;
    const u32 lost = my.lost; const u64 t = clock_us(); char text_[37]; u8 group[16], *const table = (u8 *)my.s + SCRATCH_ROOM; u64 start; int locked = 0, found = 0, n = 0; const char *why = 0; u32 shift = 0; struct recovery r = { 0 };
    if (!boot_group(volume, text_, group)) for (u32 i = 0; !locked && (start = gpt_find(d, gpt_apfs, i, my.s->queues + 5 * BLOCK)); i++) { const int is = !apfs_open(&my.s->apfs, d, start) && !apfs_look(&my.s->apfs, 0, APFS_DATA, group); found |= is; locked = is && apfs_locked(&my.s->apfs); }
    if (!found) puts_("[page] the volume Data of this macOS was not found or did not read: if FileVault is on, its page comes without the graphics chip\n");
    if (locked) {
        start = gpt_find(d, gpt_efi, 0, my.s->queues + 5 * BLOCK); n = start ? fat_large(d, start, gpt_bytes, "PASSWORDIMG", (u8 *)SECOND_AT, PAGE_MOST, my.s->queues + 5 * BLOCK, &shift) : FAT_READ;
        struct recovery_memory m = { SECOND_AT + shift, n > 0 ? n : 0 }; const struct disk there = { recovery_from_memory, &m };
        if (n <= 0) why = n == FAT_NO_FILE ? "is not on FIRMWARE" : n == FAT_TOO_LONG ? "is too large" : "was not read"; else if (recovery_head(there, 0, n, table, &r)) why = "is something else"; else if (*top >= SCRATCH_AT || recovery_load(there, 0, table, &r, *top, SCRATCH_AT - *top, 0)) why = "is damaged or too large";
    }
    my.lost = lost;
    if (!locked || why) { if (why) { puts_("[page] password.img "); puts_(why); puts_(": FileVault's page comes without the graphics chip\n"); } return drop(map, "PitayaPage", e); }
    const u64 whole = (r.bytes + 0x3fff) & ~0x3ffful; put64(told, *top); put64(told + 8, whole); hex("[page] FileVault is on: password.img at ", *top); hex(" bytes ", r.bytes); hex(" ms ", (clock_us() - t) / 1000); puts_("\n"); *top += whole; return e;
}
/* Nobody shall see the pictures of the last start. Not inlined: among attempt()'s many values the address lay on the stack, and with the caches off each step then waited for the memory twice more, 3.6 s for 256 MiB */
static __attribute__((noinline)) void wipe(u64 from, u64 to) { for (; from < to; from += 32) __asm__ volatile("stp xzr, xzr, [%0]\n stp xzr, xzr, [%0, #16]" :: "r"(from) : "memory"); }

static int attempt(struct disk d, u64 fdt, u64 args, int kind)
{
    const u64 virt = *(volatile u64 *)(args + 8), phys = *(volatile u64 *)(args + 16); const struct table *const t = (const struct table *)(args + TABLE); const int which = kind == STAGE_RECOVERY ? 0 : kind == STAGE_UPDATE ? 1 : 2;
    u8 *const line = (u8 *)args + 108; u64 top = my.top; for (u32 i = my.line; i < 1024; i++) *(volatile u8 *)(line + i) = 0;
    *(volatile u64 *)(args + 96) = t->tree[which][0] - phys + virt; R32(args + 104) = t->tree[which][1]; settings_handoff(fdt, args);
    u8 *const tree = (u8 *)t->tree[which][0], *e = tree + R32(args + 104), *chosen, *map, *io, *pins, *v; u8 zero = 0;
    if (!node_end(tree, e, 0) || !(chosen = child(tree, e, "chosen")) || !(map = child(chosen, e, "memory-map"))) return failed("tree", "not whole");
    if (t->more[kind][0] && !argument(line, t->more[kind])) return 0;
    if (!meter(tree, e, kind == STAGE_RECOVERY && my.bar ? METER_LOADED : 0) && my.bar) { const u32 scale = my.bar; my.bar = 0; screen_words(); screen_mark(scale); }

    if (!serial(fdt, tree, e)) return 0;
    const char *why; if (!(e = partition_tree(tree, e, my.store ? &my.part : 0, my.owner, &why))) return failed("tree", why);
    e = sound(tree, wireless(d, tree, e, &top)); const u64 end = pictures(tree, &e); if (!(chosen = child(tree, e, "chosen")) || !(map = child(chosen, e, "memory-map"))) return failed("tree", "not whole");     /* they may have moved */
    const u64 id = machine_own_id(value(tree, "serial-number", 32)); puts_("[board] unique-chip-id: of the serial number\n");
    if (!(v = value(chosen, "unique-chip-id", 8))) return failed("tree", "no room for unique-chip-id");
    put64(v, id); zero |= !le64(v);
    const u8 *const first = value(chosen, "dram-base", 8); if (!first || !(v = value(chosen, "dram-size", 8))) return failed("tree", "no room for the size of the memory");
    put64(v, my.end - le64(first)); *(volatile u64 *)(args + 24) = end - phys; *(volatile u64 *)(args + 1144) = my.end;
    if (!(v = value(chosen, "random-seed", 256))) return failed("tree", "no room for the random numbers");
    write(v, my.seed, 256); u32 any = 0; for (int i = 0; i < 256; i++) any |= v[i]; zero |= !any;
    const char step = board_stepping(my.board, FDT_MAX);
    if (step && (io = child(tree, e, "arm-io")) && (pins = child(io, e, "gpio")) && (v = value(pins, "pin-layout", 3))) *(volatile u8 *)v = step;
    if (zero) return failed("board", "one of its own numbers is missing");

    one.first = kind == STAGE_FIRST; char command[64];
    if (kind == STAGE_RECOVERY) {                                               /* neither an approval nor an iBoot has to be there yet, and boot-args of the settings are left out: they may be why macOS did not start */
        u8 *const data = value(chosen, "nvram-proxy-data", SETTINGS_BANK), *const number = value(chosen, "nvram-current-bank", 4); if (!data || !number) return failed("tree", "no room for the settings");
        write(data, my.s->bank, SETTINGS_BANK); wle(number, one.bank); if (!recovery(d, chosen, map, &top)) return 0;
    } else {
        if (my.store && !partition_iboot((u8 *)my.s + SCRATCH_ROOM)) return failed("iBoot", "no whole copy in the partition PitayaNOR");
        if (!settings(chosen, line, my.s->bank, e, command)) return 0;
        if (!(kind == STAGE_UPDATE ? second(d, t, chosen, map, &top, id) : macos(d, my.s, (u64)my.s + SCRATCH_ROOM, line, chosen, &e, id))) return 0;
        if (kind == STAGE_MACOS || kind == STAGE_FIRST) e = password_page(d, tree, e, one.volume, &top);
    }
    wipe(end, my.end); *(volatile u64 *)(args + 32) = top; R32(args + 104) = e - tree; return 1;
}

/* The contents that the kernel gets. For Recovery: those in force, if a macOS that they name is on this drive; else none, as on a new machine */
static void contents(const struct stage *c, int start, int keep, const char *note)
{
    u32 g; u8 *const bank = my.s->bank;
    if (start == STAGE_RECOVERY && (!keep || settings_bank(chip_read, c->newest, bank, &g) != 1)) { settings_fresh(bank); puts_("[chip] settings for Recovery: none, as on a new machine\n"); }
    else hex("[chip] settings: the contents of bank ", start == STAGE_RECOVERY ? c->newest : c->from), puts_("\n");
    char command[32]; if (start == STAGE_RECOVERY && settings_text(bank, "boot-command", command, sizeof command) >= 0 && same_text(command, "recover")) { (void)settings_drop(bank, "boot-command"); puts_("[chip] settings: boot-command = recover is done with this start\n"); }
    /* Also for the second stage, which goes first: else the word would come back behind a good installation, before its first start */
    if ((start == STAGE_RECOVERY || start == STAGE_UPDATE) && settings_drop(bank, "recovery-boot-mode")) puts_("[chip] settings: recovery-boot-mode is done with this start\n");
    if (note[0] && settings_put(bank, STAGE_NOTE, note)) puts_("[chip] settings: no room for the count of starts\n");
}

static void remember(const struct stage_past *now, u32 count, u32 generation, char note[32])
{
    struct stage_record r; stage_record(now, count, generation, my.image, &r); stage_note(now, count, my.image, note);
    for (int k = 0; k < 8; k++) for (u32 i = 0; i < sizeof r; i += 4) R32(RECORDS + k * RECORDS_STEP + i) = *(const u32 *)((const u8 *)&r + i);
}

static const char *const names[] = { "Recovery", "the installer's second stage", "the first start after the installation", "macOS" };
static const char *const greet[] = { "Starting Recovery.", "Installing macOS, second part. This takes some minutes. Do not switch the power off.", "Finishing the installation of macOS. Do not switch the power off.", "Starting macOS." };

/* Before the mark, or a monitor that waits for a scrambled signal shows neither that nor anything else until macOS has a picture of its own. In the log also what was left alone */
static void monitors(void)
{
    static const char *const what[] = { "off", "left alone, it is held", "left alone, its own signal is scrambled", "the monitor says nothing", "the monitor expects a plain signal", "THE MONITOR EXPECTED A SCRAMBLED SIGNAL and is told that this one is plain", "the monitor expects a scrambled signal and does not take that this one is plain" };
    if (board_stepping(my.board, FDT_MAX) != 'd') return;
    struct monitor_port port[2]; monitor_plain(clock_us, port);
    for (int i = 0; i < 2; i++) { hex("[screen] port ", i); puts_(": "); puts_(what[port[i].what]); hex(", ", port[i].state); hex(" us ", port[i].took); puts_("\n"); }
}

/* What head.S starts then: the kernel of macos.img, or that of recovery.img */
struct begin { u64 entry, args; };
struct begin handoff(u64 fdt, u64 args, u64 entry)
{
    struct board_screen screen; struct stage c; u32 words[64]; const u64 t = clock_us(); int r;
    my.s = 0; my.lost = my.final = 0; one.what = one.why = ""; one.volume = ""; one.first = one.once = one.other = one.saves = 0; my.store = 0; my.bar = 0; partition_contents = 0;   /* nothing has cleared them: the image brings zeros, but this must not hang on that */
    my.board = fdt >= 0x1000 && fdt < LOW_MEMORY && !(fdt & 7) && be((const u8 *)fdt) == 0xd00dfeed ? (const u8 *)fdt : 0;
    r = my.board ? board_screen(my.board, FDT_MAX, &screen) : 0;
    if (r && (screen.at < 0x3c000000 || screen.at + (u64)screen.stride * screen.height > 0x40000000)) r = 0;    /* where the firmware's own memory lies */
    if (r) monitors();                                                          /* only behind a picture of the firmware's: without a monitor the picture unit may have no clock, and a read of it would never end */
    const int text = args >= 0x1000 && asks((const u8 *)args + 108); screen_begin(r ? &screen : 0); if (text) { screen_clear(); screen_say("planckBoot\n\n"); } else screen_mark(1);
    watchdog();
    if (args < 0x1000) { (void)failed("macos.img", args ? "the board's counter does not run as fast as it was told" : "it did not come whole from the drive into the memory"); stop(PULL " " ANEW); }
    const struct table *const table = (const struct table *)(args + TABLE); u8 *const line = (u8 *)args + 108;
    static const char magic[] = "PISTAGES"; for (int i = 0; i < 8; i++) if (table->magic[i] != magic[i]) { (void)failed("macos.img", "it was not packed for this loader"); stop(ANEW); }
    my.image = table->image; const u32 large = recovery_scale((u8 *)table->tree[2][0], table->tree[2][1]);     /* the mark and the kernel's bar before Recovery are as large as its first page. macOS's tree, as Recovery's is perhaps in the other file */
    if (!text) { u8 *const macos = (u8 *)table->tree[2][0]; my.bar = meter(macos, macos + table->tree[2][1], 0); shown(1); }
    if (r == 2) { (void)failed("config.txt", "the screen has 16 bits for a point, and macOS needs 32"); stop("Add the line framebuffer_depth=32 to config.txt on FIRMWARE."); }
    if (!my.board) { (void)failed("the board's firmware", "it handed over no device tree. Is bcm2712-rpi-5-b.dtb on FIRMWARE?"); stop(ANEW); }
    my.end = board_memory(my.board, FDT_MAX); if (my.end > HIGHEST) my.end = HIGHEST;
    my.top = *(volatile u64 *)(args + 32); my.line = 0; while (my.line < 1023 && line[my.line]) my.line++;
    if (my.end < 1ull << 32) { (void)failed("memory", my.end ? "this board has less than the 4 GB that are needed" : "the board's firmware does not say how much there is"); stop(my.end ? "This cannot be mended." : ANEW); }
    if (r) { u64 *const video = (u64 *)(args + 40); const u64 told[6] = { screen.at, 0, screen.stride, screen.width, screen.height, 32 }; for (int i = 0; i < 6; i++) ((volatile u64 *)video)[i] = told[i]; }
    hex("[planckBoot] begins, ms since the power came on or the restart ", t / 1000); puts_("\n");
    puts_(r ? "[board] screen: from the firmware" : "[board] screen: the firmware has none, the image's own is taken"); if (r) { hex(" at ", screen.at); hex(" width ", screen.width); hex(" height ", screen.height); } hex(", memory to ", my.end); const char step = board_stepping(my.board, FDT_MAX); puts_(step == 'd' ? ", stepping D0" : step == 'c' ? ", stepping C1" : ", stepping not known"); const u32 count = board_starts(my.board, FDT_MAX); hex(", starts since the power came on: ", count); puts_(count ? "\n" : " (the firmware does not count)\n");
    if (!board_seed(words, generator(words), my.board, FDT_MAX, clock_us() ^ RD(cntpct_el0), my.seed)) { (void)failed("board", "no random numbers, neither from the chip nor from the firmware"); stop(PULL); }
    for (int i = 0; i < 64; i++) ((volatile u32 *)words)[i] = 0;

    my.s = (struct scratch *)SCRATCH_AT; my.s->nvme.registers = 0; my.card = board_from_card(my.board, FDT_MAX); if (!drive_begin()) stop(PULL);
    hex(my.card ? "[drive] SD card up, ms " : "[drive] up, ms ", (clock_us() - t) / 1000); puts_("\n"); const struct disk d = { again, 0 };
    const char *config_advice; const int where = config(d, &config_advice); if (!where) stop(config_advice);
    u8 *const spare = (u8 *)my.s + SCRATCH_ROOM; u8 number[32] = { 0 }; (void)board_serial(my.board, FDT_MAX, number); if (partition_owner(number, my.owner)) puts_("[board] the serial number has not 16 digits: a partition could not be told to be this Pi's\n");
    if ((my.store = where == 2)) {
        const char *advice; if (!store(d, spare, &c, &advice)) stop(advice);
        r = 0;
        if (my.part.settings + my.part.firmware) { screen_words(); screen_say("Blocks of the partition PitayaNOR do not read. The settings that were saved last may be lost, and the drive may be failing.\n\n"); rest(WAIT); if (!text) shown(1); }
    }
    for (int i = 0; !my.store && i < 3; i++) {                                  /* a chip that does not answer is never taken for a blank one: it has said who it is, before and after */
        if (i) rest(300000);
        if (chip()) { r = -3; continue; }
        if ((r = stage_choose(chip_read, my.s->bank, spare, &c)) >= 0 && c.fresh && chip()) r = -3;
        if (r != -2 && r != -3) break;
    }
    if (r) { (void)failed("settings", r == -3 ? "the flash chip on the pins 19 to 24 does not answer" : r == -2 ? "the flash chip does not read" : "the flash chip holds something that is not a Mac's settings. It is not written over"); stop(r == -1 ? "The chip has to be emptied first." : "Look at its wires, then switch the power off and on."); }

    struct stage_past past, now; struct stage_record record; char note[32]; u32 came; int from = 0;
    for (; from < 8; from++) { for (u32 i = 0; i < sizeof record; i += 4) *(u32 *)((u8 *)&record + i) = R32(RECORDS + from * RECORDS_STEP + i); if (stage_recall(&record, count, c.generation, my.image, &past)) break; }
    if (from == 8) stage_read_note(c.mark, count, my.image, &past);

    /* Do they belong to this drive? */
    int kind = c.kind, found; const char *why = c.why; char text_[37]; u8 group[16]; one.other = kind == STAGE_MACOS && boot_other(c.boot, c.alt, group);
    one.once = one.other && stage_next(&past) && there(d, 0, APFS_SYSTEM, group) == 1;       /* else the usual one: a macOS that was chosen and does not start is tried twice at most, and not again after the power was off */
    if (one.other) why = one.once ? "chosen for this start, in place of the usual one" : "the usual one: another was chosen, but not in the start before this one, or it is not on this drive";
    const char *const name = one.once ? c.alt : c.boot[0] || (kind != STAGE_FIRST && kind != STAGE_MACOS) ? c.boot : c.alt;
    const int here = name[0] && !boot_group(name, text_, group) ? there(d, 0, APFS_SYSTEM, group) : 0;
    if (kind == STAGE_UPDATE) { found = there(d, VOLUME, 0, 0); if (!found) { kind = STAGE_RECOVERY; why = "no second part of an installation waits on this drive: the settings are from before it"; } }
    else if (kind != STAGE_RECOVERY && !here) { kind = STAGE_RECOVERY; why = "the macOS that the settings name is not on this drive: they are from before it"; }
    if (my.lost) { (void)failed(the_drive(), "it did not read, also when asked again"); stop(PULL); }
    int start = stage_limit(&past, kind, kind == c.kind ? c.failed : 0, &came, &now); if (start != STAGE_STOP) remember(&now, count, c.generation, note);
    puts_(from < 8 ? "[stage] the start before this one: " : past.meant < 0 ? "[stage] no start before this one is known" : "[stage] by the settings, the last start that was saved: "); if (past.meant >= 0) { puts_(names[past.started]); if (past.started != past.meant) { puts_(" in place of "); puts_(names[past.meant]); } hex("; of this kind ", past.times); hex(", saved nothing ", past.dead); } puts_("\n");
    hex("[stage] settings: bank ", c.newest); hex(" generation ", c.generation); puts_(", "); puts_(names[kind]); puts_(": "); puts_(why); hex("; came to nothing: ", came); puts_("\n");
    if (start == STAGE_STOP) { (void)failed(names[kind], "it was started again and again since the power came on, and never got further"); stop(PULL " " ANEW); }
    one.bank = c.newest; one.generation = c.generation; one.volume = name; one.saves = (past.meant < 0 || stage_next(&past)) && !(my.store && my.part.unread);        /* no sign that what a kernel saves is lost */
    if (start != kind) { puts_("[stage] Recovery in place of "); puts_(names[kind]); puts_("\n"); screen_words(); screen_say(kind == STAGE_MACOS ? "macOS did not start three times.\n" : "The installation did not get to its end, also not when it was tried again.\n"); screen_say("Recovery comes now. " ANEW "\n\n"); rest(WAIT); }
    if (start == STAGE_RECOVERY && c.asked[0]) {
        puts_("[stage] macOS asks for Recovery: "); puts_(c.asked); puts_("\n");
        if (same_text(c.asked, "ignition-failure")) { screen_words(); screen_say("macOS could not start. Recovery comes now.\n\n"); rest(WAIT); }
    }
    for (;;) {
        contents(&c, start, here, note); puts_("[stage] starting: "); puts_(names[start]); puts_("\n"); screen_say(greet[start]); screen_say("\n");
        if (start == STAGE_RECOVERY && !text) shown(large);
        if ((start == STAGE_FIRST || start == STAGE_MACOS || other(d, &entry, &args)) && attempt(d, fdt, args, start)) break;
        if (my.lost) stop(PULL " " ANEW);
        if (start == STAGE_RECOVERY || my.final) stop(ANEW);
        if (start == STAGE_FIRST || start == STAGE_MACOS) { screen_say("\n"); screen_say(one.what); screen_say(": "); screen_say(one.why); screen_say(".\n"); stop(PULL); }      /* there is a macOS: Recovery comes only if the settings ask for it */
        /* The drive reads, but the parts of this stage are not there or do not belong together: that does not change by itself */
        screen_words(); screen_say("\nThis is not possible. "); screen_say(one.what); screen_say(": "); screen_say(one.why); screen_say(".\nRecovery comes in its place. " ANEW "\n\n"); puts_("[stage] Recovery in place of "); puts_(names[start]); puts_("\n");
        rest(WAIT); start = now.started = STAGE_RECOVERY; now.times = 0; remember(&now, count, c.generation, note);
    }
    ((volatile u64 *)(args + 40))[5] = 32 | (start == STAGE_RECOVERY ? (large - 1) << 16 : 0);     /* v_depth: 32 bits; above them the scale less 1, by which the kernel draws its bar */
    ((volatile u64 *)(args + 40))[1] = asks((const u8 *)args + 108) ? 0 : 1;                     /* v_display: 0, the kernel writes its text on the screen; 1, it leaves what is there and draws its bar */
    if (!drive_end()) puts_(my.card ? "[drive] the SD card is not as after the power came on\n" : "[drive] it did not say that it has stopped; the reset of its link stops it\n");
    for (int i = 0; i < 256; i++) ((volatile u8 *)my.seed)[i] = 0;
    hex("[drive] done, top ", *(volatile u64 *)(args + 32)); hex(" ms ", (clock_us() - t) / 1000); puts_("\n"); __asm__ volatile("dsb sy");
    return (struct begin){ entry, args };
}
