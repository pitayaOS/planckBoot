/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * handover <image of a drive> <serial number of the board> <folder> [<serial number of the drive>] [bad=<byte>]... [firmware=none]
 *     What planckBoot hands over to macOS's driver for the partition PitayaNOR, with the drive in a file: for tests of the driver on a computer. It uses planckBoot's own code (partition.c, stage.c, settings.c), and only reads the image.
 *     Into the folder, which has to be there, each as raw bytes: memory.bin, the 16 MiB; one file for each property of /pitaya-nor (its `memory` has the address 0: the place is the test's); pitaya-nor-owner, nor-choice, nvram-current-bank and nvram-proxy-data of /chosen.
 *     firmware=none: for a macOS that Apple's installer has not put there, so that no iBoot is in the partition; planckBoot itself would stop.
 *     bad=: a block of 4096 bytes that does not read. It answers in one line; exit code 0: handed over; 1: planckBoot stops, and why; 2: used wrongly
 *     To build it: clang -O2 -march=armv8-a+crc -I.. -o handover handover.c ../stage.c ../settings.c ../boot.c ../board.c ../machine.c ../bare.c, as in handover.sh */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../partition.c"
static int image; static u64 bad[256]; static int bads; static const char *folder;
static int from_drive(void *c, u64 at, void *to, u64 n)
{
    (void)c; for (int i = 0; i < bads; i++) if (bad[i] >= at && bad[i] < at + n) return 1;
    for (u64 done = 0; done < n;) { const ssize_t r = pread(image, (u8 *)to + done, n - done, at + done); if (r <= 0) return 1; done += r; }
    return 0;
}
static void put(const char *name, const void *b, size_t n) { char path[1200]; snprintf(path, sizeof path, "%s/%s", folder, name); FILE *f = fopen(path, "wb"); if (!f || fwrite(b, 1, n, f) != n || fclose(f)) { perror(path); exit(2); } }
static int stops(int e, const char *what) { const char *advice, *why = partition_error(e, &advice); if (what) why = what; printf("STOPS %d: PitayaNOR: %s. %s\n", e, why, what ? "" : advice); return 1; }
/* A tree with what partition_tree() fills in, and nothing else */
static u8 tree[0x2000] __attribute__((aligned(16)));
static u8 *node(u8 *p, const char *name, u32 properties, u32 children) { wle(p, 1 + properties); wle(p + 4, children); return add(p + 8, "name", (const u8 *)name, strlen(name) + 1); }
static const struct { const char *name; u32 size; } fields[] = { { "memory", 16 }, { "drive-serial", 40 }, { "disk-uuid", 16 }, { "partition-uuid", 16 }, { "partition-start", 8 }, { "partition-size", 8 }, { "store-id", 16 }, { "layout-version", 4 }, { "state", 4 }, { "reason", 128 } }, more[] = { { "pitaya-nor-owner", 16 }, { "nor-choice", 128 } };
enum { FIELDS = sizeof fields / sizeof *fields };

int main(int argc, char **argv)
{
    static u8 block[65536] __attribute__((aligned(4096))), bank[SETTINGS_BANK] __attribute__((aligned(4096))), spare[SETTINGS_BANK] __attribute__((aligned(4096))), zeros[256]; static struct partition p; static struct stage s; const char *serial = "TEST DRIVE 0001", *why = ""; struct stat there;
    if (argc < 4 || stat(argv[3], &there) || !S_ISDIR(there.st_mode) || (image = open(argv[1], O_RDONLY)) < 0) { fprintf(stderr, "handover <image of a drive> <serial number of the board> <folder> [<serial number of the drive>] [bad=<byte>]...\n"); return 2; }
    int none = 0; folder = argv[3]; for (int i = 4; i < argc; i++) if (!strncmp(argv[i], "bad=", 4)) { if (bads < 256) bad[bads++] = strtoull(argv[i] + 4, 0, 0) & ~(u64)(BLOCK - 1); } else if (!strcmp(argv[i], "firmware=none")) none = 1; else serial = argv[i];
    u8 board[32] = { 0 }, owner[16], name[20], *memory; memcpy(board, argv[2], strlen(argv[2]) < 32 ? strlen(argv[2]) : 32); memset(name, ' ', 20); memcpy(name, serial, strlen(serial) < 20 ? strlen(serial) : 20);
    if (posix_memalign((void **)&memory, 16384, PARTITION_SIZE)) return 2;
    struct disk d = { from_drive, 0 }; int r = partition_owner(board, owner);                                       /* the order of one.c, store() */
    if (!r) r = partition_find(d, block, &p); if (!r) r = partition_drive(&p, name); if (!r) r = partition_load(d, &p, owner, memory); if (r) return stops(r, 0);
    if ((r = partition_settings(&p, bank, spare, &s))) return stops(r, 0);
    const int whole = partition_iboot(block); if (!whole && !none && s.kind != STAGE_RECOVERY && s.kind != STAGE_UPDATE) return stops(0, "no whole copy of the firmware is in it, and the settings ask for macOS");
    u8 *e = node(tree, "device-tree", 0, 2); e = node(e, "chosen", 2, 0); for (int i = 0; i < 2; i++) e = add(e, more[i].name, zeros, more[i].size);
    e = node(e, "pitaya-nor", FIELDS, 0); for (int i = 0; i < FIELDS; i++) e = add(e, fields[i].name, zeros, fields[i].size);
    if (!(e = partition_tree(tree, e, &p, owner, &why))) return stops(0, why);
    u8 *const chosen = child(tree, e, "chosen"), *const nor = child(tree, e, "pitaya-nor"); memset(room(nor, "memory", 16), 0, 8);
    put("memory.bin", memory, PARTITION_SIZE); for (int i = 0; i < FIELDS; i++) put(fields[i].name, room(nor, fields[i].name, fields[i].size), fields[i].size); for (int i = 0; i < 2; i++) put(more[i].name, room(chosen, more[i].name, more[i].size), more[i].size);
    u8 number_[4]; wle(number_, s.newest); put("nvram-current-bank", number_, 4); put("nvram-proxy-data", bank, SETTINGS_BANK);
    static const char *const kinds[] = { "Recovery", "the installer's second stage", "the first start", "macOS" };
    printf("handed over: %s, bank %u generation %u, for %s: %s; firmware %s; blocks that do not read: %u\n", p.named ? "this board's" : "nobody's", s.newest, s.generation, kinds[s.kind], s.why, whole ? "whole" : "not whole", p.unread);
    return 0;
}
