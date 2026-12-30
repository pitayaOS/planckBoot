/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * image.c: see image.h. MMU and caches are off: so 16 or 32 bytes at a time, aligned */
#include "image.h"
static u32 sum(u32 c, const u8 *b, u64 n)       /* n: a multiple of 16 */
{
    for (const u8 *const e = b + n; b < e; b += 16) { u64 x, y; __asm__ volatile("ldp %0, %1, [%2]" : "=r"(x), "=r"(y) : "r"(b) : "memory"); __asm__("crc32x %w0, %w0, %1\n crc32x %w0, %w0, %2" : "+&r"(c) : "r"(x), "r"(y)); }
    return c;
}
enum { HEAD = 64, MOST = 4096 };
int image_look(const u8 *f, u64 bytes, u64 low, u64 high, struct image *i)
{
    static const u8 magic[8] = { 'P', 'L', 'A', 'N', 'C', 'K', 'R', 'C' }; i->bad = 0;
    if (bytes < HEAD) return IMAGE_NONE;
    for (int k = 0; k < 8; k++) if (f[k] != magic[k]) return IMAGE_NONE;
    const u32 form = le32(f + 8); if (form != IMAGE_FORM) return form < IMAGE_FORM ? IMAGE_OLDER : IMAGE_NEWER;
    i->pieces = le32(f + 12); i->gaps = le32(f + 16); i->entry = le64(f + 24); i->args = le64(f + 32); i->top = le64(f + 40);
    if (!i->pieces || i->pieces > MOST || i->gaps > MOST || le64(f + 48) != bytes) return IMAGE_DAMAGED;
    const u64 rows = HEAD + 32ul * i->pieces, all = rows + 16ul * i->gaps; if (all > bytes) return IMAGE_DAMAGED;
    u8 first[32] __attribute__((aligned(16))); for (int k = 0; k < 32; k++) first[k] = k >= 20 && k < 24 ? 0 : f[k];
    if ((u32)~sum(sum(~0u, first, 32), f + 32, all - 32) != le32(f + 20)) return IMAGE_DAMAGED;
    if (i->top > high) return IMAGE_ROOM;
    u64 last = low;
    for (u32 k = 0; k < i->pieces; k++) {
        const u8 *const r = f + HEAD + 32 * k; const u64 to = le64(r), from = le64(r + 8), size = le64(r + 16);
        if (to < last || to % 32 || !size || size % 32 || size > high - low || to > i->top || size > i->top - to || from % 32 || from < all || from > bytes || size > bytes - from) return IMAGE_DAMAGED;
        last = to + size;
    }
    last = low;
    for (u32 k = 0; k < i->gaps; k++) { const u8 *const r = f + rows + 16 * k; const u64 a = le64(r), b = le64(r + 8); if (a < last || a % 32 || b % 32 || b <= a || b > i->top) return IMAGE_DAMAGED; last = b; }
    if (i->entry < low || i->entry >= i->top || i->entry % 4 || i->args < low || i->args % 4096 || i->args > i->top || i->top - i->args < 4096) return IMAGE_DAMAGED;
    for (u32 k = 0; k < i->pieces; k++) { const u8 *const r = f + HEAD + 32 * k; i->bad = k + 1; if ((u32)~sum(~0u, f + le64(r + 8), le64(r + 16)) != le32(r + 24)) return IMAGE_DAMAGED; }
    i->bad = 0; return 0;
}
void image_lay(const u8 *f, const struct image *i, u64 away)
{
    for (u32 k = 0; k < i->pieces; k++) {
        const u8 *const r = f + HEAD + 32 * k, *from = f + le64(r + 8); u8 *to = (u8 *)(le64(r) + away);
        for (const u8 *const e = from + le64(r + 16); from < e; from += 32, to += 32) { u64 a, b, c, g; __asm__ volatile("ldp %0, %1, [%4]\n ldp %2, %3, [%4, #16]\n stp %0, %1, [%5]\n stp %2, %3, [%5, #16]" : "=&r"(a), "=&r"(b), "=&r"(c), "=&r"(g) : "r"(from), "r"(to) : "memory"); }
    }
    for (u32 k = 0; k < i->gaps; k++) { const u8 *const r = f + HEAD + 32 * i->pieces + 16 * k; for (u64 a = le64(r) + away, e = le64(r + 8) + away; a < e; a += 32) __asm__ volatile("stp xzr, xzr, [%0]\n stp xzr, xzr, [%0, #16]" :: "r"(a) : "memory"); }
}
