/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * machine-test, for machine.sh:
 *   file <image of a FAT file system>                                    how long planck.txt in it is
 *   copy <image> <its 11 letters> <room> <file to write>                 any file in its root folder
 *   large <the same>                                                     the same with fat_large()
 *   runs <the same>                                                      the same with fat_runs(), read in pieces of 1 MiB, then once more in blocks from the end, which has to be the same
 *   own <serial number>                                                  the unique-chip-id of a board
 * HARM=<seed>: what is read comes with some wrong bytes */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../fat.h"
#include "../machine.h"
static int harm;
static int pull(void *c, u64 byte, void *to, u64 n)
{
    if (byte % 512 || n % BLOCK || (u64)to % BLOCK || pread(*(int *)c, to, n, byte) != (ssize_t)n) return 1;
    if (harm && rand() % 3 == 0) for (int i = 1 + rand() % 4; i--;) ((u8 *)to)[rand() % 2 ? rand() % 64 : rand() % (int)n] = rand();
    return 0;
}
static const char *said(int n) { return n == FAT_NO_FILE ? "no file" : n == FAT_NONE ? "no FAT" : n == FAT_READ ? "not read" : n == FAT_TOO_LONG ? "too long" : n == FAT_SCATTERED ? "in too many pieces" : n == FAT_SMALL ? "small clusters" : "damaged"; }
int main(int argc, char **argv)
{
    static u8 block[BLOCK] __attribute__((aligned(4096))); if (argc < 3) return 2;
    if (getenv("HARM")) { harm = 1; srand(atoi(getenv("HARM"))); }
    if (!strcmp(argv[1], "own")) { u8 s[32] = { 0 }; memcpy(s, argv[2], strlen(argv[2]) < 32 ? strlen(argv[2]) : 32); printf("%016lx\n", machine_own_id(s)); return 0; }
    int fd = open(argv[2], O_RDONLY), n; if (fd < 0) return 2;
    struct disk d = { pull, &fd }; const char *name = "PLANCK  TXT"; const int large = !strcmp(argv[1], "large"), runs = !strcmp(argv[1], "runs"), copy = large || runs || !strcmp(argv[1], "copy"); u32 room = 4096;
    if (copy) { if (argc != 6) return 2; name = argv[3]; room = atoi(argv[4]); }
    u8 *t = malloc(room ? room : 1);                                            /* exactly so much: a byte written behind it is seen */
    const u64 most = getenv("PART") ? strtoul(getenv("PART"), 0, 0) : (u64)lseek(fd, 0, SEEK_END);
    if (large) { void *v; u32 shift = 0; if (posix_memalign(&v, 4096, room + 4096ul)) return 2; n = fat_large(d, 0, most, name, v, room, block, &shift); if (shift >= 4096) { puts("too far behind"); return 1; } if (n > 0) memcpy(t, (u8 *)v + shift, n); free(v); }
    else if (runs) {
        static struct fat_runs r; n = fat_runs(d, 0, most, name, block, &r); void *v; const u64 all = (r.bytes + BLOCK - 1) & ~(u64)(BLOCK - 1); if (!n && r.bytes > room) n = FAT_TOO_LONG;
        if (!n && posix_memalign(&v, 4096, all + BLOCK)) return 2;
        if (!n) {
            for (u64 i = 0; i < all && !n; i += 1 << 20) n = fat_part(&r, i, (u8 *)v + i, all - i < 1 << 20 ? all - i : 1 << 20) ? FAT_READ : 0;
            u8 *const b = block; for (u64 i = all; i && !n && !harm; i -= BLOCK) if (fat_part(&r, i - BLOCK, b, BLOCK) || memcmp(b, (u8 *)v + i - BLOCK, BLOCK)) { puts("other bytes when read in blocks"); return 1; }
            if (!n && (!fat_part(&r, r.room, b, BLOCK) || !fat_part(&r, 512, b, BLOCK) || !fat_part(&r, 0, b, 512))) { puts("read what is not a whole block of the file"); return 1; }
            if (!n) { memcpy(t, v, r.bytes); n = r.bytes; } free(v);
        }
    }
    else n = fat_file(d, 0, most, name, t, room, block);
    if (n < 0) puts(said(n));
    else { if (copy) { FILE *f = fopen(argv[5], "wb"); fwrite(t, 1, n, f); fclose(f); } printf("%d bytes\n", n); }
    free(t); return 0;
}
