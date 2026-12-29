/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * board.c: see board.h. The names in the tree: as Raspberry Pi's firmware of 2026 gives them on a Pi 5 (a saved tree of a board with 8 GB, stepping C0; the names of D0 from its overlay bcm2712d0) */
#include "board.h"
#include "machine.h"
#include "settings.h"

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u64 be64(const u8 *p) { return (u64)be32(p) << 32 | be32(p + 4); }
static u32 cell(const u8 *t, u32 room, const char *in, const char *name) { u32 n = 0; const u8 *v = fdt_value(t, room, in, name, 4, &n); return v && n == 4 ? be32(v) : 0; }

u64 board_memory(const u8 *t, u32 room)
{
    u32 n = 0; const u8 *v = fdt_value(t, room, "memory@", "reg", 512, &n); u64 end = 1ull << 30;
    if (!v || !n || n % 16 || cell(t, room, "", "#address-cells") != 2 || cell(t, room, "", "#size-cells") != 2) return 0;
    for (int more = 1; more;) {
        more = 0;
        for (u32 i = 0; i < n; i += 16) { const u64 a = be64(v + i), s = be64(v + i + 8); if (a <= end && s <= 1ull << 40 && a + s > end) { end = a + s; more = 1; } }
    }
    return end > 1ull << 30 ? end : 0;
}

int board_screen(const u8 *t, u32 room, struct board_screen *s)
{
    static const char in[] = "framebuffer@"; u32 n = 0; const u8 *v = fdt_value(t, room, in, "format", 16, &n), *r;
    if (!v || n != 9 || (v[0] != 'a' && v[0] != 'x') || v[1] != '8' || v[3] != '8' || v[5] != '8' || v[7] != '8') return 0;       /* a8r8g8b8 and its like */
    if (!(r = fdt_value(t, room, in, "reg", 16, &n)) || (n != 8 && n != 16)) return 0;
    const u64 bytes = n == 8 ? be32(r + 4) : be64(r + 8); s->at = n == 8 ? be32(r) : be64(r);
    s->width = cell(t, room, in, "width"); s->height = cell(t, room, in, "height"); s->stride = cell(t, room, in, "stride");
    return s->at && !(s->at & 0xfff) && s->width >= 320 && s->width <= 7680 && s->height >= 200 && s->height <= 4320 && !(s->stride & 3) && s->stride >= 4 * s->width && s->stride <= 65536 && (u64)s->stride * s->height <= bytes;
}

char board_stepping(const u8 *t, u32 room)
{
    static const char c0[] = "brcm,bcm2712c0-pinctrl", d0[] = "brcm,bcm2712d0-pinctrl"; u32 n = 0; const u8 *v = fdt_value(t, room, "pinctrl@", "compatible", 128, &n); int c = 1, d = 1;
    if (!v || n < sizeof c0) return 0;
    for (u32 i = 0; i < sizeof c0; i++) { c &= v[i] == (u8)c0[i]; d &= v[i] == (u8)d0[i]; }
    return c ? 'c' : d ? 'd' : 0;
}

u32 board_starts(const u8 *t, u32 room) { const u32 v = cell(t, room, "bootloader", "count"); return v < 256 ? v : 0; }

int board_seed(const u32 *words, u32 count, const u8 *t, u32 room, u64 time, u8 out[256])
{
    static const char label[] = "random seed for a start, 1"; u8 all[sizeof label + 8 + 256 + 64 + 64 + 1]; u32 n = sizeof label, sizes[2] = { 0, 0 }, same = 0; int sources = 0;
    for (u32 i = 0; i < sizeof label; i++) all[i] = label[i];
    for (u32 i = 0; i < 8; i++) all[n++] = time >> 8 * i;
    for (u32 i = 1; i < count; i++) same += words[i] == words[i - 1];
    if (count == 64 && same < 4) sources++;                                     /* a generator that always says the same is none */
    for (u32 i = 0; i < 64; i++) for (u32 k = 0; k < 4; k++) all[n++] = i < count ? words[i] >> 8 * k : 0;
    const u8 *const given[2] = { fdt_value(t, room, "chosen", "rng-seed", 64, &sizes[0]), fdt_value(t, room, "chosen", "kaslr-seed", 64, &sizes[1]) };
    for (int g = 0; g < 2; g++) { u32 any = 0; for (u32 i = 0; i < 64; i++) { const u8 v = given[g] && i < sizes[g] ? given[g][i] : 0; any += v != 0; all[n++] = v; } if (g == 0 && sizes[0] >= 32 && any >= 24) sources++; }
    for (u32 b = 0; b < 8; b++) { all[n] = b; sha256(all, n + 1, out + 32 * b); }
    for (u32 i = 0; i < sizeof all; i++) ((volatile u8 *)all)[i] = 0;
    return sources;
}
