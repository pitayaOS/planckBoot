/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * recovery-test <partition> <bytes of the partition> <file for the disk> [what], for native.sh: Recovery's disk from its partition (recovery.c). What:
 *   flip:<piece>:<times>      the first <times> reads of that piece give a wrong byte
 *   fail:<piece>:<times>      they give an error
 *   stale:<piece>:<times>     they give nothing and say that all is well
 *   room:<bytes>              so much room in the memory */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../apfs.h"
#include "../recovery.h"
static int fd; static char how[8]; static long piece = -1, times;
static int pull(void *c, u64 byte, void *to, u64 n)
{
    (void)c; const int hit = byte == (u64)(piece + 1) << 20 && times > 0; if (hit) times--;
    if (hit && !strcmp(how, "fail")) return -1;
    if (hit && !strcmp(how, "stale")) return 0;
    if (pread(fd, to, n, byte) != (ssize_t)n) return -1;
    if (hit && !strcmp(how, "flip")) ((u8 *)to)[n / 3] ^= 4;
    return 0;
}
static u32 told; static void each(u32 done, u32 all) { if (done != ++told || done > all) { puts("WRONG count"); exit(1); } }
static struct apfs a;
int main(int argc, char **argv)
{
    if (argc < 4 || (fd = open(argv[1], O_RDONLY)) < 0) return 2;
    static u8 table[3 * BLOCK] __attribute__((aligned(4096))); struct recovery r; const struct disk d = { pull, 0 }; u64 room = 0; char *x = argc > 4 ? strchr(argv[4], ':') : 0;
    if (x) { *x++ = 0; if (!strcmp(argv[4], "room")) room = strtoull(x, 0, 0); else { snprintf(how, sizeof how, "%s", argv[4]); piece = strtol(x, &x, 0); times = *x ? strtol(x + 1, 0, 0) : 1; } }
    int e = recovery_head(d, 0, strtoull(argv[2], 0, 0), table, &r); if (e) { printf("head %d\n", e); return 0; }
    const u64 whole = (r.bytes + 0x3fff) & ~0x3ffful; if (!room) room = whole;
    u8 *to = aligned_alloc(0x4000, whole + 0x4000); memset(to, 0xa5, whole + 0x4000); e = recovery_load(d, 0, table, &r, (u64)to, room, each); char uuid[37] = "-";
    if (e) { printf("load %d piece %u tries %u\n", e, r.piece, r.tries); free(to); return 0; }
    for (u64 i = r.bytes; i < whole; i++) if (to[i]) { puts("WRONG: not zero behind the disk"); return 1; }
    for (int i = 0; i < 0x4000; i++) if (to[whole + i] != 0xa5) { puts("WRONG: written behind its room"); return 1; }
    e = recovery_volume(&a, (u64)to, r.bytes, uuid); FILE *f = fopen(argv[3], "wb"); fwrite(to, 1, r.bytes, f); fclose(f); free(to);
    printf("right, read again %u, volume %d %s\n", r.again, e, uuid); return 0;
}
