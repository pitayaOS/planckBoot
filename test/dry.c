/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * dry <drive or its image> <image of the chip> <macOS's tree> <serial number of the board, or -: the machine that the approval is for>     the start of macOS as far as the drive and the settings decide it, with stage.c, before.c, boot.c and macos() of fetch.c as they are
 * (DRY_PARTS: dry.sh). It only reads, and starts nothing. Also on a board's own Linux, with its drive. What the kernel would get is printed in short; numbers of the machine are not */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../apfs.h"
#include "../before.h"
#include "../boot.h"
#include "../im4p.h"
#include "../machine.h"
#include "../nvme.h"
#include "../settings.h"
#include "../stage.h"
#include "../handoff.c"
#define SCRATCH_ROOM 0x200000ul
#define ADD "The pitayaOS app can add them. Nothing has to be erased."
struct scratch { struct apfs apfs; u8 queues[8 * BLOCK] __attribute__((aligned(4096))); u8 bank[SETTINGS_BANK]; };
static struct { const char *what, *why, *advice, *volume; char named[32]; u32 bank, generation, ours; int first, once, other, saves, trial; } one;
static void puts_(const char *s) { fputs(s, stdout); } static void hex(const char *n, u64 v) { printf("%s%lx", n, (unsigned long)v); }
static void move(u64 to, u64 from, u64 bytes) { memcpy((void *)to, (const void *)from, bytes); }
#define write write_                                                            /* not the system's */
#include DRY_PARTS
#undef write
static u8 area[SETTINGS_BANKS * SETTINGS_BANK]; static int chip_read(u32 from, u8 *to, u32 bytes) { memcpy(to, area + (from - SETTINGS_FIRST), bytes); return 0; }
static int pull(void *c, u64 byte, void *to, u64 n) { return byte % 512 || n % BLOCK || (u64)to % BLOCK || pread(*(int *)c, to, n, byte) != (ssize_t)n; }
int main(int argc, char **argv)
{
    static _Alignas(16384) u8 scratch[SCRATCH_ROOM + 0x800000], tree[0x100000], lists[0x400000], manifests[2][0x4000], spare[SETTINGS_BANK], line[1152]; struct scratch *const s = (struct scratch *)scratch; struct stage c; int fd = open(argc > 4 ? argv[1] : "/", O_RDONLY), t;
    if (argc != 5 || fd < 0 || pread(open(argv[2], O_RDONLY), area, sizeof area, SETTINGS_FIRST) != sizeof area || (t = read(open(argv[3], O_RDONLY), tree, sizeof tree)) <= 0) { fprintf(stderr, "dry <drive> <chip> <tree> <serial number, or ->\n"); return 2; }
    const struct disk d = { pull, &fd }; u8 *const block = s->queues + 5 * BLOCK; char version[32] = "";
    if (stage_choose(chip_read, s->bank, spare, &c)) { puts("the settings: none that are whole"); return 1; }
    static const char *const names[] = { "Recovery", "the installer's second stage", "the first start after the installation", "macOS" }; printf("the settings: bank %x generation %x, %s: %s\n", c.newest, c.generation, names[c.kind], c.why);
    const int there = before_there(&s->apfs, d, block, s->bank, c.boot); printf("the drive: %s\n", there == 2 ? "a macOS without a local policy" : there ? "a macOS with the local policy in force" : "no macOS that can start");
    if (before_version(&s->apfs, d, block, s->bank, c.boot, scratch + SCRATCH_ROOM, version)) printf("its version: %s\n", version);
    if (c.kind != STAGE_MACOS || !there) return 1;
    /* The places in the memory that the tree names are others here */
    u8 *e = tree + t, *chosen = child(tree, e, "chosen"), *map, *node, *v; u64 id = 0; if (!chosen || !(map = child(chosen, e, "memory-map"))) return 2;
    if ((v = value(map, "TrustCache", 16))) { const u64 at = (u64)lists; memcpy(v, &at, 8); if (le64(v + 8) > sizeof lists) return 2; }
    if ((node = child(chosen, e, "boot-object-manifests"))) for (int i = 0; i < 2; i++) if ((v = value(node, i ? "ibot" : "lpol", 16))) { const u64 at = (u64)manifests[i]; memcpy(v, &at, 8); }
    if (!(v = value(chosen, "nvram-proxy-data", SETTINGS_BANK))) return 2;
    memcpy(v, s->bank, SETTINGS_BANK);
    if (strcmp(argv[4], "-")) { u8 serial[32] = { 0 }; memcpy(serial, argv[4], strlen(argv[4]) < 32 ? strlen(argv[4]) : 31); id = machine_own_id(serial); }
    else {                                                                      /* the machine of the approval itself */
        char group[37], path[256], kind[97]; u8 g[16], nsih[48]; u32 n; struct apfs_file f; u64 start; int found = 0; if (boot_group(c.boot, group, g)) return 2;
        for (u32 i = 0; !found && (start = gpt_find(d, gpt_apfs, i, block)); i++) found = !apfs_open(&s->apfs, d, start) && !apfs_look(&s->apfs, 0, APFS_SYSTEM, g);
        if (!found || apfs_mount(&s->apfs, 0, APFS_PREBOOT) || !before_active(&s->apfs, group, block, nsih)) { puts("the approval was not found"); return 1; }
        upper_hex(nsih, 48, kind); n = text(path, text(path, text(path, text(path, 0, "/"), group), "/boot/"), kind); text(path, n, "/System/Library/Caches/apticket.der");
        if (apfs_find(&s->apfs, path, &f) || apfs_read(&s->apfs, &f, 0, scratch + SCRATCH_ROOM, f.size) || ticket_id(scratch + SCRATCH_ROOM, f.size, &id)) { puts("the approval names no machine"); return 1; }
    }
    one.volume = c.boot; const int r = macos(d, s, (u64)scratch + SCRATCH_ROOM, line, tree, chosen, &e, id); printf("macos(): %s\n", r ? "starts" : "does not start"); if (!r) return 1;
    chosen = child(tree, e, "chosen"); u8 *const asmb = child(chosen, e, "asmb"); node = child(chosen, e, "boot-object-manifests"); printf("the kernel gets:");
    static const char *const words[] = { "lp-nsih", "lp-lpnh", "lp-rpnh", "lp-spih", "lp-stng", "lp-smb0", "lp-smb1", "lp-smb2", "lp-hrlp" };
    for (u32 i = 0; i < 9; i++) { h32 n = 0; const u8 *const p = prop(asmb, words[i], &n, 0); if (p) printf(" %s=%02x%02x%02x%02x", words[i], p[0], n > 1 ? p[1] : 0, n > 2 ? p[2] : 0, n > 3 ? p[3] : 0); }
    printf("; lpol %s, ibot %s; tree %s\n", node && value(node, "lpol", 16) ? "yes" : "no", node && value(node, "ibot", 16) ? "yes" : "no", node_end(tree, e, 0) == e ? "whole" : "NOT WHOLE"); return 0;
}
