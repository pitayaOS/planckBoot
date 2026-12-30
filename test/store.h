/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * store.h: for stage-test and settings-test, which read a made-up chip. With -DPARTITION the same bytes lie in the partition of a made-up drive, in the memory, and come by way of partition.c, as on a board; partition.py asks for that */
#ifdef PARTITION
#include "../partition.h"
static int store_drive(void *drive, u64 at, void *to, u64 n) { memcpy(to, (u8 *)drive + at, n); return 0; }
static void store_number(u8 *to, u64 v, int n) { for (int i = 0; i < n; i++) to[i] = v >> 8 * i; }
static u32 store_sum(const u8 *b, u32 n) { u32 c = ~0u; while (n--) { c ^= *b++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xedb88320 : 0); } return ~c; }
/* These bytes of the chip are now others: they go onto the drive, and it is loaded anew */
static void store_lay(u32 at, const u8 *b, u32 n)
{
    static u8 *drive, *memory, owner[16], block[BLOCK] __attribute__((aligned(4096))); struct partition p; const u32 first = 1 << 20;
    if (!drive) {
        void *m; if (posix_memalign(&m, 4096, first + PARTITION_SIZE)) exit(2);
        drive = m; if (posix_memalign(&m, 4096, PARTITION_SIZE)) exit(2);
        memory = m; memset(drive, 0, first); memset(drive + first, 0xff, PARTITION_SIZE); partition_owner((const u8 *)"0123456789abcdef\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", owner);
        u8 *const h = drive + 512, *const row = drive + 1024; memcpy(row, "\xc9\x7a\xd4\xdd\x5d\xc7\xfe\x45\xa2\xa2\xd4\x78\x3a\x98\x5c\xae", 16); store_number(row + 32, first / 512, 8); store_number(row + 40, (first + PARTITION_SIZE) / 512 - 1, 8);
        memcpy(h, "EFI PART", 8); store_number(h + 12, 92, 4); store_number(h + 72, 2, 8); store_number(h + 80, 128, 4); store_number(h + 84, 128, 4); store_number(h + 88, store_sum(row, 16384), 4); store_number(h + 16, store_sum(h, 92), 4);
        for (int i = 0; i < 2; i++) { u8 *const k = drive + first + PARTITION_SIZE - (2 - i) * BLOCK; memset(k, 0, BLOCK); memcpy(k, "PNORMARK", 8); k[8] = 1; k[16] = 3 + i; memcpy(k + 40, owner, 16); store_number(k + 4092, store_sum(k, 4092), 4); }
    }
    memcpy(drive + first + at, b, n); const struct disk d = { store_drive, drive }; if (partition_find(d, block, &p) || partition_load(d, &p, owner, memory)) { puts("the partition is not good"); exit(1); }
}
#endif
