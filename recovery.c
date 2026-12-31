/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * recovery.c: see recovery.h. The sums are made of what lies in the memory, after the drive has put it there: so they also find what goes wrong on the way */
#include "apfs.h"
#include "recovery.h"

int recovery_head(struct disk d, u64 start, u64 size, u8 *t, struct recovery *r)
{
    static const char magic[] = "PIRECOV1"; *r = (struct recovery){ 0 };
    if (size < 2 * RECOVERY_PIECE) return RECOVERY_FORM;
    if (d.read(d.context, start, t, 3 * BLOCK)) return RECOVERY_READ;
    for (int i = 0; i < 8; i++) if (t[i] != (u8)magic[i]) return RECOVERY_NONE;
    r->bytes = le64(t + 8); r->pieces = le32(t + 20);
    if (le32(t + 16) != RECOVERY_PIECE || !r->bytes || r->bytes % 512 || r->bytes > size - RECOVERY_PIECE || r->pieces > RECOVERY_PIECES || r->pieces != (r->bytes + RECOVERY_PIECE - 1) / RECOVERY_PIECE) return RECOVERY_FORM;
    return 0;
}

static u32 sum(u64 at, u64 n)                                                   /* `at` and `n` are multiples of 8 */
{
    u32 c = ~0u; const u64 e = at + n;
#if defined(__ARM_FEATURE_CRC32)
    for (; at + 16 <= e; at += 16) { u64 a, b; __asm__ volatile("ldp %0, %1, [%2]" : "=r"(a), "=r"(b) : "r"(at) : "memory"); __asm__("crc32x %w0, %w0, %1\n crc32x %w0, %w0, %2" : "+&r"(c) : "r"(a), "r"(b)); }
    for (; at < e; at += 8) __asm__("crc32x %w0, %w0, %1" : "+r"(c) : "r"(*(volatile u64 *)at));
#else
    for (; at < e; at++) { c ^= *(volatile u8 *)at; for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xedb88320 : 0); }
#endif
    return ~c;
}

int recovery_load(struct disk d, u64 start, const u8 *t, struct recovery *r, u64 to, u64 room, void (*each)(u32, u32))
{
    const u64 whole = (r->bytes + 0x3fff) & ~0x3ffful; if (whole > room || to % BLOCK) return RECOVERY_ROOM;
    for (u32 i = 0; i < r->pieces; i++) {
        const u64 from = (u64)i * RECOVERY_PIECE, n = r->bytes - from < RECOVERY_PIECE ? r->bytes - from : RECOVERY_PIECE; int read = 0;
        for (r->piece = i, r->tries = 1;; r->tries++, r->again++) {
            /* The memory of a try before must not pass for this one */
            if (r->tries > 1) for (u64 k = 0; k < n; k += 8) *(volatile u64 *)(to + from + k) = ~0ul;
            if (!(read = d.read(d.context, start + RECOVERY_PIECE + from, (void *)(to + from), (n + BLOCK - 1) & ~(u64)(BLOCK - 1))) && sum(to + from, n) == le32(t + 24 + 4 * i)) break;
            if (r->tries == RECOVERY_TRIES) return read ? RECOVERY_READ : RECOVERY_DAMAGED;
        }
        if (each) each(i + 1, r->pieces);
    }
    for (u64 k = r->bytes; k < whole; k += 8) *(volatile u64 *)(to + k) = 0;
    return 0;
}

int recovery_from_memory(void *c, u64 byte, void *to, u64 n)
{
    const struct recovery_memory *m = c; if (byte % 8 || n % 8 || byte > m->bytes || n > m->bytes - byte) return -1;
    for (u64 i = 0; i < n; i += 8) *(volatile u64 *)((u64)to + i) = *(volatile u64 *)(m->at + byte + i);
    return 0;
}

int recovery_volume(struct apfs *a, u64 at, u64 bytes, char uuid[37])
{
    extern const u8 gpt_apfs[16]; struct recovery_memory m = { at, bytes }; const u8 *const h = (const u8 *)at + 512; u64 start = 0;
    if (bytes < 1 << 20 || le64(h) != 0x5452415020494645ull) return RECOVERY_VOLUME;
    const u64 rows = le64(h + 72) * 512; const u32 count = le32(h + 80);        /* its own partition table; its container may begin at any 512 bytes, so not gpt_find() */
    if (le32(h + 84) != 128 || !count || count > 1024 || rows > bytes - 1024 * 128) return RECOVERY_VOLUME;
    for (u32 i = 0; i < count && !start; i++) { const u8 *const p = (const u8 *)at + rows + 128 * i; int same = 1; for (int k = 0; k < 16; k++) same &= p[k] == gpt_apfs[k]; if (same) start = le64(p + 32) * 512; }
    if (!start || start >= bytes || apfs_open(a, (struct disk){ recovery_from_memory, &m }, start) || apfs_look(a, 0, 0, 0)) return RECOVERY_VOLUME;
    const u8 *const v = a->path[1] + 240; u32 n = 0, any = 0;
    for (int i = 0; i < 16; i++) { any |= v[i]; if (i == 4 || i == 6 || i == 8 || i == 10) uuid[n++] = '-'; uuid[n++] = "0123456789ABCDEF"[v[i] >> 4]; uuid[n++] = "0123456789ABCDEF"[v[i] & 15]; }
    uuid[n] = 0; return any ? 0 : RECOVERY_VOLUME;
}
