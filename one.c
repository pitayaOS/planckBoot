/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * one.c: the loader of the image that is written once and serves every start: Apple's Recovery, the installer's second stage, the first start after the installation, and macOS. fetch.c is a part of it, and launch.c of that.
 * Each start chooses anew, by the settings on the flash chip, or in the partition in its place (partition.c), as planck.txt says (stage.c), and by what lies on the drive: settings that name a macOS which is not there are of an earlier life of the board, and lead to Recovery as on a new machine.
 * Of the board nothing is in the image: serial number, network address, memory, screen, stepping of the chip and random numbers come from its firmware or itself, and the machine's number for Apple (unique-chip-id) is always made of the serial number, the same in every stage.
 * NOTHING IS WRITTEN HERE, neither to the drive nor to the chip, with one exception: a saved session of macOS is marked as used on the drive before it goes on (resume(), hibernate.h). What has to be remembered of a start for the next one stands in the memory below the kernel's, and travels in the settings that the kernel is handed, which saves them (stage.h).
 * There is no Linux behind this that would help, and a reset only repeats: so an error ends in a text on the screen and on the serial line, never in a reset; but for a start on trial (tryboot.txt), behind which the version from before comes. Before that, what can be read again is read again. */
#include "fetch.c"
#include "before.h"
#include "board.h"
#include "hibernate.h"
#include "image.h"
#include "monitor.h"
#include "panic.h"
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
/* The copy of the last panic's log (panic.h), which stays there while the kernel runs. From the end of this program's stack, 0x41080000 (launch.c), up to 0x42f80000, where the kernel leaves such a log (pack.py, PRAM), the memory is nobody's */
#define PANIC_AT 0x42f00000ul
#define PANIC_MOST 0x80000u
/* The bar below the mark, of 65536: how far it is full when Recovery is in the memory, and how far the kernel may go on from there. Only if the kernel can take it over: then pack.py has put the two numbers into /chosen */
#define METER_LOADED 24576u
#define METER_KERNEL 32767u
#define PULL "Switch the power off and on to try again."
#define ANEW "If it says the same again, the drive has to be written anew, which erases it."

static struct { struct scratch *s; const u8 *board; u64 end, top, reading; u32 line, lost, final; u8 seed[256]; int card, store; u32 image; u8 owner[16]; struct partition part; u32 bar; struct image file; u32 bytes, shift; int marked, is_set; char set[24]; } my;       /* card: the drive is the SD card, not the one at PCI Express; store: the settings are in the partition `part`, not on the chip; file, bytes, shift: recovery.img or another set's macos.img, once it was read; is_set: it is such a set, and `set` its name; marked: the drive has another word on it than before */

/* The drive is left, for macOS's driver to start it anew. 0: it did not say that it has stopped */
static int drive_end(void)
{
    if (my.card) return card_stop();
    int r = 1; if (my.s->nvme.registers) { r = !nvme_stop(&my.s->nvme); drive_off(); } return r;
}
static void rest(u64 us);
/* The board's watchdog: it starts the board anew when this time is over, in 1/65536 s, at most 16 s. Registers and values: Linux's bcm2835_wdt.c */
#define WATCHDOG_MOST 0xfffffu
static void watched(u32 time) { R32(0x107d200024) = 0x5a000000 | time; __asm__ volatile("dsb sy"); R32(0x107d20001c) = 0x5a000000 | (R32(0x107d20001c) & 0xffffcf) | 0x20; __asm__ volatile("dsb sy"); }
/* The board starts anew. The firmware has forgotten tryboot.txt by now and takes config.txt */
static __attribute__((noreturn)) void restart(void)
{
    puts_("[planckBoot] restart\n"); rest(20000); watched(10); for (;;) __asm__ volatile("wfe");
}
static __attribute__((noreturn)) void stop(const char *advice)
{
    if (one.trial) advice = "This was a start on trial. The version from before comes now.";
    puts_("[planckBoot] STOPPED, nothing started: "); puts_(one.what); puts_(": "); puts_(one.why); puts_(". "); puts_(advice); puts_("\n");
    screen_words(); screen_clear(); screen_say("planckBoot: this start has ended here.\n\n"); screen_say(one.what); screen_say(": "); screen_say(one.why); screen_say(my.marked ? ".\n\n" : ".\n\nNothing was changed on the drive. "); screen_say(advice); screen_say("\n");
    if (my.s) (void)drive_end();                                                /* last: a drive that no longer answers takes its time */
    if (one.trial) { rest(30000000); restart(); }                              /* only here: this start was for one time, so a restart does not repeat it */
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
static int look(struct disk d, u64 args)
{
    static const char what[] = "recovery.img"; const u64 low = *(volatile u64 *)(args + 16); struct image i; u32 shift; my.bytes = 0;
    const u64 start = gpt_find(d, gpt_efi, 0, my.s->queues + 5 * BLOCK), room = gpt_bytes; if (!start) return failed(what, "the partition FIRMWARE is not there");
    const int n = fat_large(d, start, room, "RECOVERYIMG", (u8 *)SECOND_AT, SECOND_MOST, my.s->queues + 5 * BLOCK, &shift);
    if (n < 0) return failed(what, n == FAT_NO_FILE ? "is not on FIRMWARE. Recovery needs it; macOS does not" : n == FAT_READ ? "the drive did not read" : n == FAT_TOO_LONG ? "is too large" : "the file system FIRMWARE is damaged");
    const int r = image_look((const u8 *)SECOND_AT + shift, n, low, SCRATCH_AT - PARTITION_SIZE - 0x4000, &i);
    if (r) { hex("[recovery.img] error ", -r); hex(" bytes ", n); hex(" piece ", i.bad); puts_("\n"); }
    if (r) return failed(what, r == IMAGE_NONE ? "is something else" : r == IMAGE_OLDER ? "was made by an older pack.py: make both files anew" : r == IMAGE_NEWER ? "is newer than macos.img: make both files anew" : r == IMAGE_ROOM ? "is too large" : "is damaged");
    my.file = i; my.bytes = n; my.shift = shift; my.is_set = 0; return 1;
}
/* What was read and looked at goes over macos.img in the memory, and the start goes on with its kernel. What the board's screen is stays as it was */
static int laid(u64 *entry, u64 *args, const char *what)
{
    const u64 t = clock_us(); const struct image i = my.file; const u32 n = my.bytes, shift = my.shift; my.bytes = 0;
    u64 screen_[6]; for (int k = 0; k < 6; k++) screen_[k] = ((volatile u64 *)(*args + 40))[k];
    u64 top = i.top; if (my.store) { top = (top + 0x3fff) & ~0x3ffful; partition_move((u8 *)top); top += PARTITION_SIZE; }     /* first: it lies where a piece may go */
    image_lay((const u8 *)SECOND_AT + shift, &i, 0); __asm__ volatile("dsb sy");
    *entry = i.entry; *args = i.args; my.top = top; for (int k = 0; k < 6; k++) ((volatile u64 *)(*args + 40))[k] = screen_[k];
    const u8 *const line = (const u8 *)*args + 108; my.line = 0; while (my.line < 1023 && line[my.line]) my.line++;
    const struct table *const own = (const struct table *)(*args + TABLE); for (int k = 0; k < 8; k++) if (own->magic[k] != "PISTAGES"[k]) return failed(what, "it was not packed for this loader");
    puts_("["); puts_(what); hex("] laid out: bytes ", n); hex(" pieces ", i.pieces); hex(" top ", i.top); hex(" ms ", (clock_us() - t) / 1000); puts_("\n"); return 1;
}
/* For Recovery (`kind`) or the second stage: recovery.img, if their trees are not in the memory already; for the second stage perhaps the set that able() has found */
static int other(struct disk d, u64 *entry, u64 *args, int kind)
{
    const int which = kind == STAGE_UPDATE && my.is_set; const char *const what = which ? my.set : "recovery.img";
    if (!which && ((const struct table *)(*args + TABLE))->tree[kind == STAGE_UPDATE][1]) return 1;
    my.final = 1; if ((!my.bytes || my.is_set != which) && !look(d, *args)) return 0;
    if (!laid(entry, args, what)) return 0;
    const struct table *const own = (const struct table *)(*args + TABLE); if (!own->tree[kind == STAGE_UPDATE][1]) return failed(what, kind == STAGE_UPDATE ? "it has no tree for the installation's second part" : "it has no tree for Recovery");
    my.final = 0; return 1;
}

/* ---- another set: the start files for another version of macOS, in a folder on FIRMWARE with the name of its build, such as 26C91/macos.img ---- */
static const struct table *table_in_file(void)
{
    const struct table *const t = (const struct table *)image_at((const u8 *)SECOND_AT + my.shift, &my.file, my.file.args + TABLE, sizeof *t); if (!t) return 0;
    for (int k = 0; k < 8; k++) if (t->magic[k] != "PISTAGES"[k]) return 0;
    return t;
}
/* 1: that set is there, whole, and for that build, with a tree for this start (`which`); it waits behind SECOND_AT. 0: there is none. -1: there is one, but it cannot be used, and failed() has said why */
static int set_for(struct disk d, u64 args, const char *build, int which)
{
    static const char file[] = "/MACOS   IMG"; char name[32]; u32 n = 0, shift; struct image i; const u64 low = *(volatile u64 *)(args + 16); my.bytes = 0; my.is_set = 0;
    while (build[n] && n < 9) { name[n] = my.set[n] = build[n]; n++; }
    if (!n || n > 8) return 0;
    for (u32 k = 0; k < sizeof file; k++) name[n + k] = file[k];
    (void)text(my.set, n, "/macos.img"); const u64 start = gpt_find(d, gpt_efi, 0, my.s->queues + 5 * BLOCK), room = gpt_bytes; if (!start) return 0;
    const int r = fat_large(d, start, room, name, (u8 *)SECOND_AT, SECOND_MOST, my.s->queues + 5 * BLOCK, &shift); if (r == FAT_NO_FILE) return 0;
    if (r < 0) { (void)failed(my.set, r == FAT_READ ? "the drive did not read" : r == FAT_TOO_LONG ? "is too large" : "the file system FIRMWARE is damaged"); return -1; }
    const int k = image_whole((const u8 *)SECOND_AT + shift, r, low, SCRATCH_AT - PARTITION_SIZE - 0x4000, &i); if (k) { puts_("["); puts_(my.set); hex("] error ", -k); hex(" bytes ", r); hex(" piece ", i.bad); puts_("\n"); }
    if (k) { (void)failed(my.set, k == IMAGE_NONE ? "is something else" : k == IMAGE_OLDER ? "was made for another planckBoot than the one that runs" : k == IMAGE_ROOM ? "is too large" : "is damaged"); return -1; }
    my.file = i; my.bytes = r; my.shift = shift; const struct table *const t = table_in_file(); const int right = t && same_text(t->build, build) && t->tree[which][1]; if (right) return my.is_set = 1;
    my.bytes = 0; (void)failed(my.set, !t ? "it was not packed for this loader" : same_text(t->build, build) ? "it has no tree for this start" : "it is for another macOS than its folder says"); return -1;
}
/* The start files that fit the macOS of `volume`. Those of this image, if they are for its version, or if nobody knows better. Else, or if they lie in no folder of their own, the set in the folder of its build. 0: there is one, but it cannot be used */
static int named_(const u8 *set) { return set && set[0]; }
static int suited(struct disk d, u64 *entry, u64 *args, const char *volume)
{
    char its[32], build[16]; const struct table *const t = (const struct table *)(*args + TABLE);
    if (one.trial || !before_version(&my.s->apfs, d, my.s->queues + 5 * BLOCK, my.s->bank, volume, (u8 *)my.s + SCRATCH_ROOM, its) || boot_build(its, build)) return 1;       /* a start on trial is for these files; and macos() says what is wrong with the rest */
    u8 *const tree = (u8 *)t->tree[2][0], *const e = tree + t->tree[2][1], *const chosen = node_end(tree, e, 0) ? child(tree, e, "chosen") : 0; const u8 *const named = chosen ? value(chosen, "pitaya-set", 16) : 0;
    const int same = same_text(t->build, build); if (same && named_(named)) return 1;
    const int r = set_for(d, *args, build, 2); if (!r) return 1;
    if (r < 0) { if (same) puts_("[stage] so this image's own start files\n"); return same; }
    puts_("[stage] the start files for this macOS, "); puts_(its); puts_(": "); puts_(my.set); puts_("\n"); if (!laid(entry, args, my.set)) return 0;
    const struct table *const now = (const struct table *)(*args + TABLE); u8 *const its_tree = (u8 *)now->tree[2][0], *const end = its_tree + now->tree[2][1], *const its_chosen = node_end(its_tree, end, 0) ? child(its_tree, end, "chosen") : 0, *const folder = its_chosen ? value(its_chosen, "pitaya-set", 16) : 0;
    const int empty = folder && !named_(folder); for (u32 i = 0, in = 1; empty && i < 16; i++) { in = in && build[i]; folder[i] = in ? build[i] : 0; }
    return 1;       /* for its own password.img, if it does not say itself where it lies */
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
/* Where Recovery's disk is: the file RECOVERY.DSK on FIRMWARE, which stays there when Apple's eraser removes what it does not know; else, as on older drives, a partition of its own. What is in them is the same */
static int recovery_place(struct disk d, struct disk *from, u64 *start, u64 *size)
{
    static const char what[] = "RECOVERY.DSK"; const u64 firmware = gpt_find(d, gpt_efi, 0, my.s->queues + 5 * BLOCK), room = gpt_bytes; struct fat_runs *const f = (struct fat_runs *)((u8 *)my.s + SCRATCH_ROOM + 4 * BLOCK);
    const int r = firmware ? fat_runs(d, firmware, room, "RECOVERYDSK", my.s->queues + 5 * BLOCK, f) : FAT_NO_FILE;
    if (!r) { *from = (struct disk){ fat_part, f }; *start = 0; *size = f->bytes; return 1; }
    if (r != FAT_NO_FILE) return failed(what, r == FAT_READ ? "the drive did not read" : r == FAT_SCATTERED ? "lies on FIRMWARE in too many pieces: delete it and copy it there again" : r == FAT_SMALL ? "the clusters of FIRMWARE are smaller than 4096 bytes" : "the file system FIRMWARE is damaged");
    *from = d; *start = gpt_find(d, gpt_recovery, 0, my.s->queues + 5 * BLOCK); *size = gpt_bytes; return *start ? 1 : failed("Recovery", "its disk is not on this drive");
}
static int recovery(struct disk d, u8 *chosen, u8 *map, u64 *top)
{
    static const char what[] = "Recovery"; u8 *const disk = value(map, "PiDisk", 16), *const uuid = value(chosen, "boot-uuid", 37), *const table = (u8 *)my.s + SCRATCH_ROOM; struct recovery r; char name[37]; u64 t = clock_us(); int e;
    if (!disk || !uuid) return failed("tree", "no room for Recovery's disk");
    struct disk from; u64 start, size; if (!recovery_place(d, &from, &start, &size)) return 0;
    if ((e = recovery_head(from, start, size, table, &r))) return failed(what, e == RECOVERY_READ ? "the drive did not read" : e == RECOVERY_NONE ? "its disk was not written" : "the head of its disk is damaged");
    line_of = screen_row(); my.reading = 0; e = recovery_load(from, start, table, &r, *top, SCRATCH_AT - *top, loaded); puts_("\n");
    if (e) { hex("[drive] Recovery: piece ", r.piece); hex(" of ", r.pieces); hex(" tries ", r.tries); puts_("\n"); return failed(what, e == RECOVERY_READ ? "the drive did not read" : e == RECOVERY_ROOM ? "it is larger than the place for it" : "a piece of it is damaged on the drive"); }
    hex("[drive] Recovery at ", *top); hex(" bytes ", r.bytes); hex(" pieces ", r.pieces); hex(" read again ", r.again); hex(" ms ", (clock_us() - t) / 1000); hex(", of them the drive ", my.reading / 1000); puts_("\n");
    if (recovery_volume(&my.s->apfs, *top, r.bytes, name)) return failed(what, "no volume in its disk");
    const u64 whole = (r.bytes + 0x3fff) & ~0x3ffful; put64(disk, *top); put64(disk + 8, whole); write(uuid, (const u8 *)name, 37); *top += whole; return 1;
}
/* Whether Recovery can start: its disk and its files. Asked while macos.img is still in the memory, as macOS can then start in its place. A drive that does not read is not judged here */
static int ready(struct disk d, u64 args)
{
    struct recovery r; struct disk from; u64 start, size; if (!recovery_place(d, &from, &start, &size)) return my.lost;
    const int e = recovery_head(from, start, size, (u8 *)my.s + SCRATCH_ROOM, &r); if (e && e != RECOVERY_READ) return failed("Recovery", e == RECOVERY_NONE ? "its disk was not written" : "the head of its disk is damaged");
    return e || ((const struct table *)(args + TABLE))->tree[0][1] || look(d, args) || my.lost;
}
/* Is all there for the installer's second stage? Which macOS did Apple send: its programs start only with the extensions of their own build, and those are in the image. Asked before recovery.img is laid over macos.img, as the kernel for the macOS from before an update is in that */
static int able(struct disk d, u64 args)
{
    char build[16], version[16]; const struct table *t = (const struct table *)(args + TABLE); int set = 0; const int known = before_fetched(&my.s->apfs, d, my.s->queues + 5 * BLOCK, VOLUME, (u8 *)my.s + SCRATCH_ROOM, build, version);
    if (known && !(t->tree[1][1] && same_text(build, t->build)) && (set = set_for(d, args, build, 1)) > 0) { puts_("[drive] macOS of the build "); puts_(build); puts_(", with the start files "); puts_(my.set); puts_("\n"); return 1; }
    const char *const what = one.what, *const why = one.why;                    /* of a set that is there and cannot be used */
    if (!t->tree[1][1]) { if (!look(d, args)) return 0; if (!(t = table_in_file())) return failed("recovery.img", "it was not packed for this loader"); }
    if (!known) { puts_("[drive] which build of macOS this is, is not said: not compared\n"); return 1; }
    puts_("[drive] macOS of the build "); puts_(build); puts_(", the image is for "); puts_(t->build); puts_("\n"); if (!t->build[0] || same_text(build, t->build)) return 1;
    if (set < 0) return failed(what, why);
    const u32 n = text(one.named, 0, "macOS"); if (version[0]) (void)text(one.named, text(one.named, n, " "), version);
    (void)failed(one.named, "it cannot be installed yet: its start files are not on FIRMWARE"); one.advice = ADD; return 0;
}
static int second(struct disk d, u8 *chosen, u8 *map, u64 *top, u64 id)
{
    u8 *const disk = value(map, "RAMDisk", 16); const u64 file = (u64)my.s + SCRATCH_ROOM; if (!disk) return failed("tree", "no room for a RAM disk");
    if (!update_volume(d, my.s)) return 0;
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
/* password.img of this image's own set: in the folder that /chosen/pitaya-set names (pack.py, --set), else beside macos.img. The kernel takes only the one that belongs to it, so the other set's does no harm */
static int page_file(struct disk d, u64 start, u64 room, u8 *chosen, u32 *shift)
{
    static const char file[] = "PASSWORDIMG"; const u8 *const set = value(chosen, "pitaya-set", 16); char name[24]; u32 n = 0; int r = FAT_NO_FILE;
    while (set && n < 8 && ((set[n] >= '0' && set[n] <= '9') || ((set[n] | 32) >= 'a' && (set[n] | 32) <= 'z'))) { name[n] = set[n]; n++; }
    if (n && !set[n]) { name[n] = '/'; for (u32 i = 0; i < sizeof file; i++) name[n + 1 + i] = file[i]; r = fat_large(d, start, room, name, (u8 *)SECOND_AT, PAGE_MOST, my.s->queues + 5 * BLOCK, shift); }
    return r == FAT_NO_FILE ? fat_large(d, start, room, file, (u8 *)SECOND_AT, PAGE_MOST, my.s->queues + 5 * BLOCK, shift) : r;
}
static u8 *password_page(struct disk d, u8 *tree, u8 *e, const char *volume, u64 *top)
{
    u8 *const chosen = child(tree, e, "chosen"), *const map = chosen ? child(chosen, e, "memory-map") : 0, *const told = map ? value(map, "PitayaPage", 16) : 0; if (!told) return e;
    const u32 lost = my.lost; const u64 t = clock_us(); char text_[37]; u8 group[16], *const table = (u8 *)my.s + SCRATCH_ROOM; u64 start; int locked = 0, found = 0, n = 0; const char *why = 0; u32 shift = 0; struct recovery r = { 0 };
    if (!boot_group(volume, text_, group)) for (u32 i = 0; !locked && (start = gpt_find(d, gpt_apfs, i, my.s->queues + 5 * BLOCK)); i++) { const int is = !apfs_open(&my.s->apfs, d, start) && !apfs_look(&my.s->apfs, 0, APFS_DATA, group); found |= is; locked = is && apfs_locked(&my.s->apfs); }
    if (!found) puts_("[page] the volume Data of this macOS was not found or did not read: if FileVault is on, its page comes without the graphics chip\n");
    if (locked) {
        start = gpt_find(d, gpt_efi, 0, my.s->queues + 5 * BLOCK); n = start ? page_file(d, start, gpt_bytes, chosen, &shift) : FAT_READ;
        struct recovery_memory m = { SECOND_AT + shift, n > 0 ? n : 0 }; const struct disk there = { recovery_from_memory, &m };
        if (n <= 0) why = n == FAT_NO_FILE ? "is not on FIRMWARE" : n == FAT_TOO_LONG ? "is too large" : "was not read"; else if (recovery_head(there, 0, n, table, &r)) why = "is something else"; else if (*top >= SCRATCH_AT || recovery_load(there, 0, table, &r, *top, SCRATCH_AT - *top, 0)) why = "is damaged or too large";
    }
    my.lost = lost;
    if (!locked || why) { if (why) { puts_("[page] password.img "); puts_(why); puts_(": FileVault's page comes without the graphics chip\n"); } return drop(map, "PitayaPage", e); }
    const u64 whole = (r.bytes + 0x3fff) & ~0x3ffful; put64(told, *top); put64(told + 8, whole); hex("[page] FileVault is on: password.img at ", *top); hex(" bytes ", r.bytes); hex(" ms ", (clock_us() - t) / 1000); puts_("\n"); *top += whole; return e;
}
/* Nobody shall see the pictures of the last start. Not inlined: among attempt()'s many values the address lay on the stack, and with the caches off each step then waited for the memory twice more, 3.6 s for 256 MiB */
static __attribute__((noinline)) void wipe(u64 from, u64 to) { for (; from < to; from += 32) __asm__ volatile("stp xzr, xzr, [%0]\n stp xzr, xzr, [%0, #16]" :: "r"(from) : "memory"); }

/* Generation 3 of PCI Express, for which the board is not specified: only if config.txt asks for it, and only for macOS's own start. planckBoot, Recovery and both parts of an installation stay at 2, which is what the image's tree says */
static void express(u8 *tree, u8 *e)
{
    u8 *const node = child(tree, e, "pcie1"), *const speed = node ? value(node, "max-link-speed", 4) : 0; if (board_link(my.board, FDT_MAX) != 3) return;
    if (speed) wle(speed, 3);
    puts_(speed ? "[board] PCI Express: generation 3 for macOS, as config.txt says\n" : "[board] PCI Express: config.txt asks for generation 3, but the image's tree has no place for it\n");
}

/* The log of the last panic, for macOS (panic.h). Asked for only when nothing can end the start any more, so that a log which is taken is handed on, and one of a start that ended here waits for the next. Nothing before that writes to its memory */
static void last_panic(u8 *tree, u8 *e)
{
    struct panic p; const int r = panic_log(tree, e, (u8 *)PANIC_AT, PANIC_MOST, &p); if (r == PANIC_NONE) return;
    puts_("[panic] the last kernel has left a log, "); if (r < 0) { puts_(r == PANIC_ROOM ? "and there is no room for it: not kept\n" : "and its head is damaged: not kept\n"); return; }
    hex("kept for macOS at ", PANIC_AT); hex(", bytes ", p.size); hex(", of them text ", p.text); puts_(r == PANIC_DAMAGED ? ", its sum is wrong\n" : "\n");
}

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

    if (kind == STAGE_MACOS) express(tree, e);
    one.first = kind == STAGE_FIRST; char command[64];
    if (kind == STAGE_RECOVERY) {                                               /* neither an approval nor an iBoot has to be there yet, and boot-args of the settings are left out: they may be why macOS did not start */
        u8 *const data = value(chosen, "nvram-proxy-data", SETTINGS_BANK), *const number = value(chosen, "nvram-current-bank", 4); if (!data || !number) return failed("tree", "no room for the settings");
        write(data, my.s->bank, SETTINGS_BANK); wle(number, one.bank); if (!recovery(d, chosen, map, &top)) return 0;
    } else {
        if (my.store && !partition_iboot((u8 *)my.s + SCRATCH_ROOM)) return failed("iBoot", "no whole copy in the partition PitayaNOR");
        if (!settings(chosen, line, my.s->bank, e, command)) return 0;
        if (!(kind == STAGE_UPDATE ? second(d, chosen, map, &top, id) : macos(d, my.s, (u64)my.s + SCRATCH_ROOM, line, tree, chosen, &e, id))) return 0;
        if (kind == STAGE_MACOS || kind == STAGE_FIRST) e = password_page(d, tree, e, one.volume, &top);
    }
    last_panic(tree, e); wipe(end, my.end); *(volatile u64 *)(args + 32) = top; R32(args + 104) = e - tree; return 1;
}

/* The contents that the kernel gets. For Recovery: those in force, if a macOS that they name is on this drive; else none, as on a new machine */
static void contents(const struct stage *c, int start, int keep, const char *note)
{
    u32 g; u8 *const bank = my.s->bank;
    if (start == STAGE_RECOVERY && (!keep || settings_bank(chip_read, c->newest, bank, &g) != 1)) { settings_fresh(bank); puts_("[chip] settings for Recovery: none, as on a new machine\n"); }
    else if (start == STAGE_MACOS && (c->update || c->quiet == 2)) {                               /* back to the macOS from before: the newest settings, without the update */
        if (settings_bank(chip_read, c->newest, bank, &g) != 1) (void)settings_bank(chip_read, c->from, bank, &g);
        (void)stage_back(bank); hex("[chip] settings: without the words of the update, the contents of bank ", c->newest); puts_("\n");
    } else { hex("[chip] settings: the contents of bank ", start == STAGE_RECOVERY ? c->newest : c->from); if (c->wiped && start == STAGE_MACOS) hex(", with the numbers of the local policy from bank ", c->wiped - 1); puts_("\n"); }
    (void)settings_drop(bank, "boot-image");                                    /* resume() has seen to it. The kernel saves the settings without it */
    char command[32]; if (settings_text(bank, "boot-command", command, sizeof command) >= 0 && same_text(command, "recover-system")) (void)settings_drop(bank, "boot-command");
    if ((start == STAGE_RECOVERY || start == STAGE_MACOS) && settings_text(bank, "boot-command", command, sizeof command) >= 0 && same_text(command, "recover")) { (void)settings_drop(bank, "boot-command"); puts_("[chip] settings: boot-command = recover is done with this start\n"); }
    /* Also for the second stage, which goes first: else the word would come back behind a good installation, before its first start. And for macOS, which starts in Recovery's place if that cannot */
    if (start != STAGE_FIRST && settings_drop(bank, "recovery-boot-mode")) puts_("[chip] settings: recovery-boot-mode is done with this start\n");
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

/* What the image asks for by a property of 4 bytes in /chosen of one of its trees (pack.py, --slide and --session). Without it nothing of that kind is done: an older recovery.img beside this macos.img may have a kernel that was never started so */
static int image_says(u64 args, int which, const char *name)
{
    const struct table *const t = (const struct table *)(args + TABLE); u8 *const tree = (u8 *)t->tree[which][0], *const e = tree + t->tree[which][1]; if (!t->tree[which][1]) return 0;
    u8 *const chosen = node_end(tree, e, 0) ? child(tree, e, "chosen") : 0, *const v = chosen ? value(chosen, name, 4) : 0; return v && le(v) == 1;
}

/* ---- a session of macOS that waits on the drive, as the setting boot-image says. It goes on, and this does not come back; or it is given up, and the start goes on as if there were none. `other`: 0, or why this start is not for it.
 * Up to hibernate_lay() all that macos.img has put into the memory is still there: the image goes into memory behind that, and only its pieces of the kernel over it ---- */
static int mark_used(void *unused, u64 byte, const void *from)
{
    (void)unused; my.marked = 1;
    for (int i = 0;; i++) {
        const int r = nvme_used(&my.s->nvme, byte, from); if (!r || r == NVME_FORM) return r;
        hex("[session] not marked: byte ", byte); hex(" error ", -r); hex(" status ", my.s->nvme.status); hex(" try ", i + 1); puts_("\n");
        if (i == 3) return r;
        drive_off(); rest(200000); if (!drive_begin()) return r;
    }
}
static u64 counter(void) { return RD(cntpct_el0); }
static void resume(struct disk d, u64 args, const char *other, int text)
{
    const u64 behind = (u64)my.s + SCRATCH_ROOM, t = clock_us(); const u32 lost = my.lost; char where[40], more[1024];
    if (settings_text(my.s->bank, "boot-image", where, sizeof where) < 0) return;
    /* Only an image that was made for it goes on from a session, as nothing protects one against being changed or exchanged. Else nothing is read and nothing written, and contents() takes the setting away */
    if (!image_says(args, 2, "pitaya-session")) { puts_("[session] boot-image is set, but this image takes no saved session: left out\n"); return; }
    if (my.card) { puts_("[session] none: macOS saves none on an SD card\n"); return; }    /* its driver there cannot write one; contents() takes the setting away */
    if (!other && (hibernate_unwanted((const u8 *)args + 108) || (settings_text(my.s->bank, "boot-args", more, sizeof more) > 0 && hibernate_unwanted((const u8 *)more)))) other = "the boot arguments say so";
    struct hibernate h = { .disk = d, .bytes = my.s->nvme.blocks << my.s->nvme.shift, .write = mark_used, .low = *(volatile u64 *)(args + 16), .high = my.end, .work = (u8 *)behind, .counter = counter,
        .room = { { my.top, SCRATCH_AT }, { behind + HIBERNATE_WORK, my.end } }, .own = { { SCRATCH_AT, behind + HIBERNATE_WORK } } };
    my.reading = 0; const int r = hibernate(&h, where, other); my.lost = lost;  /* what does not read behind the first block costs the session, not the start */
    hex("[session] image: bytes ", h.size); hex(" ms ", (clock_us() - t) / 1000); hex(", of them the drive ", my.reading / 1000);
    if (r == HIBERNATE_READY) {
        hex(", at ", (u64)h.page << 14); hex(" pages to put aside ", h.conflicts); if (word((const char *)args + 108, "el2=0") || (settings_text(my.s->bank, "boot-args", more, sizeof more) > 0 && word(more, "el2=0"))) h.marked = 0;       /* as enter() has done it for this session; the cores that come later ask kernel_level */
        kernel_level = h.marked ? 2 : 1; hex("\n[session] goes on at ", h.entry); puts_(h.marked ? " in EL2\n" : " in EL1\n");
        for (int i = 0; i < 256; i++) ((volatile u8 *)my.seed)[i] = 0;
        if (!drive_end()) puts_("[drive] it did not say that it has stopped; the reset of its link stops it\n");
        generator_ready(); puts_("\n"); quiet(); hibernate_lay(&h); __asm__ volatile("dsb sy"); leave_at(h.entry, h.page, h.marked);
    }
    if (r == HIBERNATE_STAYS) {                                                 /* the session still waits on the drive, or may do so: a macOS that starts now changes that drive, and a later start could go on with what is no longer true, which destroys its file systems. So never any start from here */
        (void)failed("macOS's saved session", h.why); stop(PULL " As long as it says this, only taking the setting boot-image away lets macOS start, and what was not saved is then lost.");
    }
    puts_(r == HIBERNATE_NONE ? "\n[session] none: " : "\n[session] given up: "); puts_(h.why); puts_("\n"); if (r == HIBERNATE_NONE) return;
    screen_words(); screen_say("\nmacOS had saved its session and switched itself off. It cannot go on from there: "); screen_say(h.why); screen_say(".\n\n"); rest(WAIT); if (!text) shown(1);
}

/* What head.S starts then: the kernel of macos.img, or that of recovery.img */
struct begin { u64 entry, args; };
struct begin handoff(u64 fdt, u64 args, u64 entry)
{
    struct board_screen screen; struct stage c; u32 words[64]; const u64 t = clock_us(); int r;
    my.s = 0; my.lost = my.final = my.marked = 0; one.what = one.why = ""; one.advice = 0; one.volume = ""; my.bytes = 0; my.is_set = 0; one.first = one.once = one.other = one.saves = one.trial = 0; my.store = 0; my.bar = 0; partition_contents = 0;   /* nothing has cleared them: the image brings zeros, but this must not hang on that */
    my.board = fdt >= 0x1000 && fdt < LOW_MEMORY && !(fdt & 7) && be((const u8 *)fdt) == 0xd00dfeed ? (const u8 *)fdt : 0;
    one.trial = my.board && board_trial(my.board, FDT_MAX); if (one.trial) puts_("[stage] a start on trial: the firmware has taken tryboot.txt\n");       /* before anything can end the start: a damaged image of the new version, too, is followed by the one from before */
    r = my.board ? board_screen(my.board, FDT_MAX, &screen) : 0;
    if (r && (screen.at < 0x3c000000 || screen.at + (u64)screen.stride * screen.height > 0x40000000)) r = 0;    /* where the firmware's own memory lies */
    if (r) monitors();                                                          /* only behind a picture of the firmware's: without a monitor the picture unit may have no clock, and a read of it would never end */
    const int text = args >= 0x1000 && asks((const u8 *)args + 108); screen_begin(r ? &screen : 0); if (text) { screen_clear(); screen_say("planckBoot\n\n"); } else screen_mark(1);
    watchdog();
    if (args < 0x1000) { (void)failed("macos.img", args ? "the board's counter does not run as fast as it was told" : "it did not come whole from the drive into the memory");
        stop(!args && my.board && board_link(my.board, FDT_MAX) == 3 ? "Take the line dtparam=pciex1_gen=3 out of config.txt on FIRMWARE, on any computer, and try again." : PULL " " ANEW); }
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
    int kind = c.kind; const char *why = c.why; char text_[37]; u8 group[16]; one.other = kind == STAGE_MACOS && boot_other(c.boot, c.alt, group);
    one.once = one.other && stage_next(&past) && there(d, 0, APFS_SYSTEM, group) == 1;       /* else the usual one: a macOS that was chosen and does not start is tried twice at most, and not again after the power was off */
    if (one.other) why = one.once ? "chosen for this start, in place of the usual one" : "the usual one: another was chosen, but not in the start before this one, or it is not on this drive";
    const char *const name = one.once ? c.alt : c.boot[0] || (kind != STAGE_FIRST && kind != STAGE_MACOS) ? c.boot : c.alt;
    const int here = name[0] && !boot_group(name, text_, group) ? there(d, 0, APFS_SYSTEM, group) : 0;
    const char *ends = 0; int old = 0;                                          /* ends: why an update cannot go on; old: the macOS from before it is there */
    if (c.quiet && !one.once && !before_there(&my.s->apfs, d, my.s->queues + 5 * BLOCK, my.s->bank, name)) { kind = STAGE_RECOVERY; why = "the first part of the installation did not end: this drive has no macOS that was started before"; }
    else if (c.update) {
        old = c.boot[0] && before_there(&my.s->apfs, d, my.s->queues + 5 * BLOCK, my.s->bank, c.boot); puts_(old ? "[stage] an update: the macOS from before it is on this drive\n" : "[stage] an installation: no macOS from before it is on this drive\n");
        const int found = kind == STAGE_UPDATE && there(d, VOLUME, 0, 0), fine = found && !(old && c.reverted) ? able(d, args) : 1, way = stage_way(&c, found, fine, old);
        if (way == STAGE_STOP && !my.lost) stop(one.advice ? one.advice : ANEW);
        if (way == STAGE_MACOS) { ends = c.reverted ? "Apple's installer has given the update up" : kind != STAGE_UPDATE ? "the settings to repeat its second part are gone" : !found ? "its second part is not on this drive" : one.why; kind = STAGE_UPDATE; }
        else if (way == STAGE_RECOVERY && kind == STAGE_UPDATE) { kind = way; why = "no second part of an installation waits on this drive: the settings are from before it"; }
    }
    else if (kind != STAGE_RECOVERY && !here) { kind = STAGE_RECOVERY; why = "the macOS that the settings name is not on this drive: they are from before it"; }
    if (my.lost) { (void)failed(the_drive(), "it did not read, also when asked again"); stop(PULL); }
    int start = stage_limit(&past, kind, ends ? STAGE_MOST : kind == c.kind ? c.failed : 0, old, &came, &now); if (start != STAGE_STOP) remember(&now, count, c.generation, note);
    puts_(from < 8 ? "[stage] the start before this one: " : past.meant < 0 ? "[stage] no start before this one is known" : "[stage] by the settings, the last start that was saved: "); if (past.meant >= 0) { puts_(names[past.started]); if (past.started != past.meant) { puts_(" in place of "); puts_(names[past.meant]); } hex("; of this kind ", past.times); hex(", saved nothing ", past.dead); } puts_("\n");
    hex("[stage] settings: bank ", c.newest); hex(" generation ", c.generation); puts_(", "); puts_(names[kind]); puts_(": "); puts_(why); hex("; came to nothing: ", came); puts_("\n");
    if (start == STAGE_STOP) { (void)failed(names[kind], "it was started again and again since the power came on, and never got further"); stop(old ? PULL : PULL " " ANEW); }
    one.bank = c.newest; one.generation = c.generation; one.volume = name; one.saves = (past.meant < 0 || stage_next(&past)) && !(my.store && my.part.unread);        /* no sign that what a kernel saves is lost */
    if (start != kind) {
        puts_("[stage] "); puts_(names[start]); puts_(" in place of "); puts_(names[kind]); if (ends) { puts_(": "); puts_(ends); } puts_("\n"); screen_words();
        if (ends == one.why) { screen_say(one.what); screen_say(": "); screen_say(ends); screen_say(".\n"); }
        else if (ends) { screen_say("The update of macOS cannot go on: "); screen_say(ends); screen_say(".\n"); }
        else screen_say("The installation did not get to its end, also not when it was tried again.\n");
        screen_say(start == STAGE_MACOS ? "The macOS from before starts again.\n\n" : old ? "Recovery comes now.\n\n" : "Recovery comes now. " ANEW "\n\n"); rest(WAIT); if (start == STAGE_MACOS && !text) shown(1);
    }
    if (start == STAGE_RECOVERY && c.asked[0]) {
        puts_("[stage] macOS asks for Recovery: "); puts_(c.asked); puts_("\n");
        if (same_text(c.asked, "ignition-failure")) { screen_words(); screen_say("macOS could not start. Recovery comes now.\n\n"); rest(WAIT); }
    }
    if (one.trial && !stage_trial(&c, start, one.once)) { (void)failed("The new version", "the settings ask for something else than macOS in this start"); stop(PULL); }
    if (start == STAGE_RECOVERY && !ready(d, args) && c.boot[0] && before_there(&my.s->apfs, d, my.s->queues + 5 * BLOCK, my.s->bank, c.boot) && !my.lost) {
        puts_("[stage] macOS in place of Recovery: "); puts_(one.what); puts_(": "); puts_(one.why); puts_("\n"); screen_words(); screen_say("Recovery cannot start. "); screen_say(one.what); screen_say(": "); screen_say(one.why); screen_say(".\nmacOS starts in its place.\n\n"); rest(WAIT); if (!text) shown(1);
        start = now.started = STAGE_MACOS; one.volume = c.boot; remember(&now, count, c.generation, note);
    }
    resume(d, args, start != STAGE_MACOS || c.kind != STAGE_MACOS || one.once || c.update || one.trial ? "this start is for something else" : 0, text);      /* with an update under way recovery.img lies already where a session would be read (able()), and the session is of a macOS that the update may have changed */
    for (;;) {
        contents(&c, start, here, note); puts_("[stage] starting: "); puts_(names[start]); puts_("\n"); screen_say(greet[start]); screen_say("\n");
        if (start == STAGE_RECOVERY && !text) shown(large);
        if ((start == STAGE_FIRST || start == STAGE_MACOS ? suited(d, &entry, &args, name) : other(d, &entry, &args, start)) && attempt(d, fdt, args, start)) break;
        if (my.lost) stop(PULL " " ANEW);
        if (start == STAGE_RECOVERY || my.final) stop(ANEW);
        if ((start == STAGE_FIRST || start == STAGE_MACOS) && !c.update) { screen_say("\n"); screen_say(one.what); screen_say(": "); screen_say(one.why); screen_say(".\n"); stop(one.advice ? one.advice : PULL); }      /* there is a macOS: Recovery comes only if the settings ask for it */
        /* The drive reads, but the parts of this stage are not there or do not belong together: that does not change by itself */
        screen_words(); screen_say("\nThis is not possible. "); screen_say(one.what); screen_say(": "); screen_say(one.why); screen_say(old ? ".\nRecovery comes in its place.\n\n" : ".\nRecovery comes in its place. " ANEW "\n\n"); puts_("[stage] Recovery in place of "); puts_(names[start]); puts_("\n");
        rest(WAIT); start = now.started = STAGE_RECOVERY; now.times = 0; remember(&now, count, c.generation, note);
    }
    ((volatile u64 *)(args + 40))[5] = 32 | (start == STAGE_RECOVERY ? (large - 1) << 16 : 0);     /* v_depth: 32 bits; above them the scale less 1, by which the kernel draws its bar */
    ((volatile u64 *)(args + 40))[1] = asks((const u8 *)args + 108) ? 0 : 1;                     /* v_display: 0, the kernel writes its text on the screen; 1, it leaves what is there and draws its bar */
    const u64 slide = image_says(args, start == STAGE_RECOVERY ? 0 : start == STAGE_UPDATE ? 1 : 2, "pitaya-slide") ? board_slide(my.seed, (const u8 *)args + 108) : 0;      /* last: up to here all is said in the addresses of the image */
    *(volatile u64 *)(args + 8) += slide; *(volatile u64 *)(args + 96) += slide; puts_(slide ? "[board] the kernel's addresses: by chance\n" : "[board] the kernel's addresses: as linked\n");
    if (!drive_end()) puts_(my.card ? "[drive] the SD card is not as after the power came on\n" : "[drive] it did not say that it has stopped; the reset of its link stops it\n");
    for (int i = 0; i < 256; i++) ((volatile u8 *)my.seed)[i] = 0;
    hex("[drive] done, top ", *(volatile u64 *)(args + 32)); hex(" ms ", (clock_us() - t) / 1000); puts_("\n"); __asm__ volatile("dsb sy");
    /* A new kernel that hangs before its own driver looks after the watchdog (BroadcomBCM2712Watchdog, which stops this and begins anew) ends in the version from before. Last of all, as the time runs */
    if (one.trial && image_says(args, 2, "pitaya-watchdog")) { puts_("[planckBoot] the watchdog runs: if the new kernel hangs, the version from before comes\n"); watched(WATCHDOG_MOST); }
    return (struct begin){ entry, args };
}
