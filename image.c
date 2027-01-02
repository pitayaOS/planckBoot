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
    static const u8 magic[8] = { 'P', 'L', 'A', 'N', 'C', 'K', 'R', 'C' }; i->bad = 0; i->rows = HEAD; i->skip = i->below = 0;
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
int image_whole(const u8 *f, u64 bytes, u64 low, u64 high, struct image *i)
{
    static const char magic[] = "MACOSIMG", agreed[] = IMAGE_AGREED; u64 at = 0; *i = (struct image){ 0 };
    for (;; at += 32) { if (at >= 0x4000 || at + 32 > bytes) return IMAGE_NONE; int same = 1; for (int k = 0; k < 8; k++) same &= f[at + k] == (u8)magic[k]; if (same) break; }
    i->pieces = le32(f + at + 8); i->gaps = le32(f + at + 12); i->entry = le64(f + at + 16); i->args = le64(f + at + 24); i->rows = at + 32; i->skip = 1;
    if (i->pieces < 2 || i->pieces > MOST || i->gaps > MOST) return IMAGE_DAMAGED;
    const u64 gaps = i->rows + 32ul * i->pieces, all = gaps + 16ul * i->gaps; if (all > bytes || i->args < low || i->args % 4096) return IMAGE_DAMAGED;
    if (i->args >= high) return IMAGE_ROOM;
    u64 last = low; i->top = (i->args + 1152 + 0x3fff) & ~0x3ffful;
    for (u32 k = 0; k < i->pieces; k++) {
        const u8 *const r = f + i->rows + 32 * k; const u64 to = le64(r), from = le64(r + 8), size = le64(r + 16); if (!size || size % 32 || from % 32 || from < all || from > bytes || size > bytes - from || to % 32) return IMAGE_DAMAGED;
        if (!k) { if (to >= low || size < 0x40) return IMAGE_DAMAGED; continue; }
        if (to < last) return IMAGE_DAMAGED;
        if (to >= high || size > high - to) return IMAGE_ROOM;
        last = to + size; if (last > i->top) i->top = last;
    }
    if (i->top > high) return IMAGE_ROOM;
    last = low; for (u32 k = 0; k < i->gaps; k++) {
        const u8 *const r = f + gaps + 16 * k; const u64 a = le64(r), b = le64(r + 8); if (a % 32 || b % 32 || b <= a) return IMAGE_DAMAGED;
        if (b <= low && i->below == k) { i->below++; continue; }                /* the last kernel's words: this planckBoot has seen to them */
        if (a < last || b > i->top) return IMAGE_DAMAGED;
        last = b;
    }
    if (i->entry < low || i->entry >= i->top || i->entry % 4) return IMAGE_DAMAGED;
    for (u32 k = 0; k < i->pieces; k++) { const u8 *const r = f + i->rows + 32 * k; i->bad = k + 1; if ((u32)~sum(~0u, f + le64(r + 8), le64(r + 16)) != le32(r + 24)) return IMAGE_DAMAGED; }
    i->bad = 0; const u8 *const loader = f + le64(f + i->rows + 8); for (int k = 0; k < 8; k++) if (loader[0x18 + k] != (u8)agreed[k]) return IMAGE_OLDER;
    return 0;
}
const u8 *image_at(const u8 *f, const struct image *i, u64 address, u64 bytes)
{
    for (u32 k = i->skip; k < i->pieces; k++) { const u8 *const r = f + i->rows + 32 * k; const u64 to = le64(r), size = le64(r + 16); if (address >= to && address - to < size && bytes <= size - (address - to)) return f + le64(r + 8) + (address - to); }
    return 0;
}
void image_lay(const u8 *f, const struct image *i, u64 away)
{
    for (u32 k = i->skip; k < i->pieces; k++) {
        const u8 *const r = f + i->rows + 32 * k, *from = f + le64(r + 8); u8 *to = (u8 *)(le64(r) + away);
        for (const u8 *const e = from + le64(r + 16); from < e; from += 32, to += 32) { u64 a, b, c, g; __asm__ volatile("ldp %0, %1, [%4]\n ldp %2, %3, [%4, #16]\n stp %0, %1, [%5]\n stp %2, %3, [%5, #16]" : "=&r"(a), "=&r"(b), "=&r"(c), "=&r"(g) : "r"(from), "r"(to) : "memory"); }
    }
    for (u32 k = i->below; k < i->gaps; k++) { const u8 *const r = f + i->rows + 32 * i->pieces + 16 * k; for (u64 a = le64(r) + away, e = le64(r + 8) + away; a < e; a += 32) __asm__ volatile("stp xzr, xzr, [%0]\n stp xzr, xzr, [%0, #16]" :: "r"(a) : "memory"); }
}
