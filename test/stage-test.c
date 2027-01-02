/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * stage-test, for stage.py:
 *   state <image of a chip> <generation, or 0> [file for the kernel's settings]     what stage.c makes of it; with a generation: as if that bank had been the last one written (newer ones blank)
 *   reads <image of a chip>     each read fails once: how many of them stage.c has noticed; each read brings one wrong byte once: how often its answer is still the same. "<reads> <noticed> <the same>"
 *   limit <note> <count> <wanted> <failed> <generation> <file with the record of the start before, or -> [file for this one's]
 *   back <image of a chip> <file to write>     the settings in force without the words of an update: "<update> <reverted> <whether they name a macOS> <whole>"     way <kind> <update> <reverted> <found> <able> <old>     what stage_way() answers
 *   trial <image of a chip> <the start> <another macOS was chosen>     stage_trial()
 *   next <note> <count>: whether the settings were saved in the start before
 *   config <text>     string <file> <key> <room>     fresh <file to write> [name=value]...     note
 * HARM=<seed>: some bytes of the settings are other ones. OLD=1, for limit: the macOS from before an update is there */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../settings.h"
#include "../stage.h"
#include "store.h"
static u8 area[SETTINGS_BANK * SETTINGS_BANKS]; static long reads, fails = -1, flips = -1;
static int from_area(u32 at, u8 *to, u32 n)
{
    if (++reads == fails) return -1;
    if (at < SETTINGS_FIRST || at - SETTINGS_FIRST > sizeof area || n > sizeof area - (at - SETTINGS_FIRST)) { printf("read outside of the settings\n"); exit(1); }
#ifdef PARTITION
    if (partition_read(at, to, n)) return -1;
#else
    memcpy(to, area + (at - SETTINGS_FIRST), n);
#endif
    if (reads == flips) to[n == 32 ? 5 : n / 2] ^= 0x20;
    return 0;
}
static void laid(void)                                                          /* the area is now another one */
{
#ifdef PARTITION
    store_lay(SETTINGS_FIRST, area, sizeof area);
#endif
}
static const char *const names[] = { "RECOVERY", "UPDATE", "FIRST", "MACOS", "STOP" };
static u32 rest(u32 *x) { *x ^= *x << 13; *x ^= *x >> 17; *x ^= *x << 5; return *x; }
int main(int argc, char **argv)
{
    static u8 bank[SETTINGS_BANK], spare[SETTINGS_BANK]; struct stage s;
    if (argc > 3 && !strcmp(argv[1], "state")) {
        const int fd = open(argv[2], O_RDONLY); if (fd < 0 || pread(fd, area, sizeof area, SETTINGS_FIRST) != sizeof area) return 2;
        const u32 last = strtoul(argv[3], 0, 0); for (u32 i = 0; last && i < SETTINGS_BANKS; i++) if (le32(area + i * SETTINGS_BANK + 20) > last) memset(area + i * SETTINGS_BANK, 0xff, SETTINGS_BANK);
        if (getenv("HARM")) {
            u32 x = atoi(getenv("HARM")) * 2654435761u + 1; const u32 n = 1 + rest(&x) % 40, near = rest(&x) % 3;
            for (u32 i = 0; i < n; i++) { const u32 at = near ? rest(&x) % SETTINGS_BANKS * SETTINGS_BANK + rest(&x) % (near == 1 ? 64 : 4096) : rest(&x) % sizeof area; area[at] = rest(&x); }
        }
        laid(); const int r = stage_choose(from_area, bank, spare, &s); if (r) { printf("ERROR %d\n", r); return 0; }
        u32 g = 0; memcpy(area, bank, sizeof bank); laid(); const int whole = settings_bank(from_area, 0, spare, &g);
        if (argc > 4) { FILE *f = fopen(argv[4], "wb"); fwrite(bank, 1, sizeof bank, f); fclose(f); }
        printf("%s newest %u generation %u from %u %s failed %u whole %d boot \"%s\" alt \"%s\" note \"%s\": %s\n", names[s.kind], s.newest, s.generation, s.from, s.fresh ? "fresh" : "kept", s.failed, whole, s.boot, s.alt, s.mark, s.why); return 0;
    }
    if (argc > 3 && !strcmp(argv[1], "back")) {
        const int fd = open(argv[2], O_RDONLY); if (fd < 0 || pread(fd, area, sizeof area, SETTINGS_FIRST) != sizeof area) return 2;
        laid(); u32 g; if (stage_choose(from_area, bank, spare, &s) || s.fresh || settings_bank(from_area, s.newest, bank, &g) != 1) { printf("none\n"); return 0; }
        const int r = stage_back(bank); memcpy(area, bank, sizeof bank); laid(); printf("%d %d %d %d\n", s.update, s.reverted, r, settings_bank(from_area, 0, spare, &g)); FILE *f = fopen(argv[3], "wb"); fwrite(bank, 1, sizeof bank, f); return fclose(f) != 0;
    }
    if (argc > 4 && !strcmp(argv[1], "trial")) { if (stage_choose((pread(open(argv[2], O_RDONLY), area, sizeof area, SETTINGS_FIRST) == sizeof area ? laid() : (void)0, from_area), bank, spare, &s)) return 2; printf("%d\n", stage_trial(&s, atoi(argv[3]), atoi(argv[4]))); return 0; }
    if (argc > 7 && !strcmp(argv[1], "way")) { s = (struct stage){ .kind = atoi(argv[2]), .update = atoi(argv[3]), .reverted = atoi(argv[4]) }; puts(names[stage_way(&s, atoi(argv[5]), atoi(argv[6]), atoi(argv[7]))]); return 0; }
    if (argc > 2 && !strcmp(argv[1], "reads")) {
        static u8 other[SETTINGS_BANK]; struct stage t; const int fd = open(argv[2], O_RDONLY); if (fd < 0 || pread(fd, area, sizeof area, SETTINGS_FIRST) != sizeof area) return 2;
        laid(); const int r = stage_choose(from_area, bank, spare, &s); const long all = reads; long noticed = 0, equal = 0;
        for (long k = 1; k <= all; k++) {
            fails = k; reads = 0; noticed += stage_choose(from_area, other, spare, &t) == -2; fails = -1;
            flips = k; reads = 0; equal += stage_choose(from_area, other, spare, &t) == r && !memcmp(bank, other, sizeof bank) && t.kind == s.kind && t.failed == s.failed && t.newest == s.newest && t.generation == s.generation && t.from == s.from; flips = -1;
        }
        printf("%ld %ld %ld\n", all, noticed, equal); return 0;
    }
    if (argc > 7 && !strcmp(argv[1], "limit")) {
        const u32 image = getenv("IMAGE") ? strtoul(getenv("IMAGE"), 0, 16) : 0x1234abcd; struct stage_record r; struct stage_past p, now; char note[32]; u32 came; const u32 count = atoi(argv[3]), generation = atoi(argv[6]);
        FILE *f = fopen(argv[7], "rb"); const int known = f && fread(&r, sizeof r, 1, f) == 1 && stage_recall(&r, count, generation, image, &p); if (f) fclose(f);
        if (!known) stage_read_note(argv[2], count, image, &p);
        const int k = stage_limit(&p, atoi(argv[4]), atoi(argv[5]), getenv("OLD") != 0, &came, &now); stage_note(&now, count, image, note);
        if (k != STAGE_STOP && argc > 8) { stage_record(&now, count, generation, image, &r); f = fopen(argv[8], "wb"); fwrite(&r, sizeof r, 1, f); fclose(f); }
        printf("%s \"%s\" %u\n", names[k], k == STAGE_STOP ? "" : note, came); return 0;
    }
    if (argc > 2 && !strcmp(argv[1], "config")) { const size_t n = strlen(argv[2]); u8 *t = malloc(n + 1); memcpy(t, argv[2], n); t = realloc(t, n ? n : 1); printf("%d\n", stage_config(t, n)); free(t); return 0; }     /* exactly so long: a read behind it is seen */
    if (argc > 4 && !strcmp(argv[1], "string")) {
        const int fd = open(argv[2], O_RDONLY); const size_t n = lseek(fd, 0, SEEK_END), room = atoi(argv[4]); u8 *t = malloc(n ? n : 1); char *to = malloc(room); if (pread(fd, t, n, 0) != (ssize_t)n) return 2;
        const int r = stage_string(t, n, argv[3], to, room); printf("%d %s\n", r, r < 0 ? "" : to); free(t); free(to); return 0;
    }
    if (argc > 2 && !strcmp(argv[1], "fresh")) {
        settings_fresh(bank); for (int i = 3; i < argc; i++) { char *v = strchr(argv[i], '='); *v++ = 0; if (settings_put(bank, argv[i], v)) { printf("no room\n"); return 0; } }
        FILE *f = fopen(argv[2], "wb"); fwrite(bank, 1, sizeof bank, f); fclose(f); return 0;
    }
    if (argc > 3 && !strcmp(argv[1], "next")) { struct stage_past p; stage_read_note(argv[2], atoi(argv[3]), 0x1234abcd, &p); printf("%d\n", stage_next(&p)); return 0; }
    if (argc > 1 && !strcmp(argv[1], "note")) { puts(STAGE_NOTE); return 0; }
    return 2;
}
