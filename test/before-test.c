/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * before-test, for update.sh:
 *   drive <image of a drive> <bank of settings> [fail=<n>]     before.c: "<the macOS from before is there> <the build is known> <build> <version>"; the n-th read fails
 *   which <image of a drive> <bank of settings> [fail=<n>]     before_version(): its length, and the version
 *   version <approval> <version in the tree, or -> <folder that stands for the volume Preboot>     same_version() of fetch.c as it is (VERSION_PARTS): its answer, and what the screen would say */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../before.h"
#include "../boot.h"
#include "../settings.h"
#include "../stage.h"
#include "../handoff.c"
static int image; static long reads, fails; static const char *preboot;
static int from_drive(void *c, u64 at, void *to, u64 n)
{
    (void)c; if (++reads == fails) return 1;
    for (u64 done = 0; done < n;) { const ssize_t r = pread(image, (u8 *)to + done, n - done, at + done); if (r <= 0) return 1; done += r; }
    return 0;
}
struct scratch { struct apfs apfs; };
static struct { const char *what, *why, *advice, *volume; char named[32]; } one;
static void puts_(const char *s) { fputs(s, stderr); }
static int load(struct apfs *a, const char *path, u64 to, u32 *size)
{
    (void)a; char name[1200]; snprintf(name, sizeof name, "%s%s", preboot, path); FILE *f = fopen(name, "rb"); if (!f) return APFS_NOT_FOUND;
    *size = fread((void *)to, 1, 0x10000, f); fclose(f); return 0;
}
#include VERSION_PARTS
static u8 *node(u8 *p, const char *name, u32 properties, u32 children) { wle(p, 1 + properties); wle(p + 4, children); return add(p + 8, "name", (const u8 *)name, strlen(name) + 1); }
int main(int argc, char **argv)
{
    static u8 block[BLOCK] __attribute__((aligned(4096))), room[0x10000 + BLOCK] __attribute__((aligned(4096))), bank[SETTINGS_BANK], tree[4096]; static struct scratch s; if (argc < 4) return 2;
    if (!strcmp(argv[1], "which")) {
        const int b = open(argv[3], O_RDONLY); if ((image = open(argv[2], O_RDONLY)) < 0 || b < 0 || read(b, bank, sizeof bank) != sizeof bank) return 2;
        if (argc > 4) fails = atol(argv[4] + 5);
        static u8 large[0x100000] __attribute__((aligned(4096))); char volume[128], version[32] = ""; if (settings_text(bank, "boot-volume", volume, sizeof volume) < 0 && settings_text(bank, "alt-boot-volume", volume, sizeof volume) < 0) volume[0] = 0;
        const struct disk d = { from_drive, 0 }; const int r = before_version(&s.apfs, d, block, bank, volume, large, version); printf("%d %s\n", r, r ? version : ""); return 0;
    }
    if (!strcmp(argv[1], "drive")) {
        const int b = open(argv[3], O_RDONLY); if ((image = open(argv[2], O_RDONLY)) < 0 || b < 0 || read(b, bank, sizeof bank) != sizeof bank) return 2;
        if (argc > 4) fails = atol(argv[4] + 5);
        char volume[128], build[16], version[16]; if (settings_text(bank, "boot-volume", volume, sizeof volume) < 0) volume[0] = 0;
        const struct disk d = { from_drive, 0 }; const int there = before_there(&s.apfs, d, block, bank, volume), known = before_fetched(&s.apfs, d, block, "Update", room, build, version); printf("%d %d %s %s\n", there, known, build, version); return 0;
    }
    if (argc < 5) return 2;
    FILE *f = fopen(argv[2], "rb"); if (!f) return 2;
    static u8 ticket[0x10000]; const u32 n = fread(ticket, 1, sizeof ticket, f); fclose(f); preboot = argv[4]; const int has = strcmp(argv[3], "-") != 0; char path[256] = "/made/up";
    u8 *e = node(tree, "chosen", 0, 1); e = node(e, "manifest-properties", has, 0); if (has) e = add(e, "love", (const u8 *)argv[3], strlen(argv[3]) + 1);
    const int r = same_version(&s, tree, e, path, "11111111-2222-4333-8444-555555555555", (u64)room, ticket, n); if (r) printf("1%s\n", strcmp(path, "/made/up") ? " BUT THE PATH WAS CHANGED" : ""); else printf("0 %s: %s. %s\n", one.what, one.why, one.advice);
    return 0;
}
