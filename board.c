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
    static const char small[] = "r5g6b5"; s->narrow = v && n == sizeof small; for (u32 i = 0; s->narrow && i < sizeof small; i++) s->narrow = v[i] == (u8)small[i];
    if (!s->narrow && (!v || n != 9 || (v[0] != 'a' && v[0] != 'x') || v[1] != '8' || v[3] != '8' || v[5] != '8' || v[7] != '8')) return 0;      /* a8r8g8b8 and its like */
    if (!(r = fdt_value(t, room, in, "reg", 16, &n)) || (n != 8 && n != 16)) return 0;
    const u64 bytes = n == 8 ? be32(r + 4) : be64(r + 8); s->at = n == 8 ? be32(r) : be64(r);
    s->width = cell(t, room, in, "width"); s->height = cell(t, room, in, "height"); s->stride = cell(t, room, in, "stride");
    return s->at && !(s->at & 0xfff) && s->width >= 320 && s->width <= 7680 && s->height >= 200 && s->height <= 4320 && !(s->stride & 3) && s->stride >= (s->narrow ? 2 : 4) * s->width && s->stride <= 65536 && (u64)s->stride * s->height <= bytes ? 1 + s->narrow : 0;
}

char board_stepping(const u8 *t, u32 room)
{
    static const char c0[] = "brcm,bcm2712c0-pinctrl", d0[] = "brcm,bcm2712d0-pinctrl"; u32 n = 0; const u8 *v = fdt_value(t, room, "pinctrl@", "compatible", 128, &n); int c = 1, d = 1;
    if (!v || n < sizeof c0) return 0;
    for (u32 i = 0; i < sizeof c0; i++) { c &= v[i] == (u8)c0[i]; d &= v[i] == (u8)d0[i]; }
    return c ? 'c' : d ? 'd' : 0;
}

/* A property of the node at an exact path, as an alias names it, read with the same care as in fdt_value(). `good`: how many nodes of the path, from the root on, are those around this place */
static const u8 *at_path(const u8 *t, u32 room, const char *path, const char *want, u32 most, u32 *length)
{
    if (room < 40 || be32(t) != 0xd00dfeed || path[0] != '/' || !path[1]) return 0;
    const u32 total = be32(t + 4), nodes = be32(t + 8), names = be32(t + 12), names_size = be32(t + 32), nodes_size = be32(t + 36);
    if (total > room || nodes % 4 || nodes > total || nodes_size > total - nodes || names > total || names_size > total - names) return 0;
    int depth = -1, good = 0; const char *next = path + 1;                      /* next: the name that the node below the last good one must have */
    for (u32 at = nodes, end = nodes + nodes_size; end - at >= 4;) {
        const u32 what = be32(t + at); at += 4;
        if (what == 4) continue;
        if (what == 1) {
            u32 n = 0, k = 0; while (n < end - at && t[at + n]) n++;
            if (n == end - at || ((n + 4) & ~3u) > end - at || depth > 60) return 0;
            depth++; while (k < n && next[k] && next[k] != '/' && t[at + k] == (u8)next[k]) k++;
            if (depth && good == depth - 1 && *next && k == n && (!next[k] || next[k] == '/')) { good = depth; next += k; if (*next) next++; }
            at += (n + 4) & ~3u;
        } else if (what == 2) {
            if (depth < 0) return 0;
            if (good == depth && depth) return 0;                               /* the path leads here, and what is wanted was not in it */
            depth--;
        } else if (what == 3) {
            if (depth < 0 || end - at < 8) return 0;
            const u32 size = be32(t + at), name = be32(t + at + 4); at += 8; u32 k = 0;
            if (size > end - at || ((size + 3) & ~3u) > end - at || name >= names_size) return 0;
            while (name + k < names_size && want[k] && t[names + name + k] == (u8)want[k]) k++;
            if (!*next && good == depth && !want[k] && name + k < names_size && !t[names + name + k] && size <= most) { *length = size; return t + at; }
            at += (size + 3) & ~3u;
        } else return 0;
    }
    return 0;
}
int board_radio(const u8 *t, u32 room, const char *alias, const char *name, u8 out[6])
{
    u32 n = 0, any = 0, all = 0xff; const u8 *v = fdt_value(t, room, "aliases", alias, 128, &n); if (!v || n < 3) return 0;
    char path[128]; for (u32 i = 0; i < n; i++) { path[i] = v[i]; if (!v[i] != (i == n - 1)) return 0; }
    if (!(v = at_path(t, room, path, name, 6, &n)) || n != 6) return 0;
    for (int i = 0; i < 6; i++) { any |= out[i] = v[i]; all &= v[i]; }
    return any && all != 0xff && !(name[6] == 'm' && (v[0] & 1));               /* local-mac-address: the lowest bit of the first byte stands for a group; local-bd-address has its lowest byte first */
}

int board_link(const u8 *t, u32 room) { u32 n = 0; const u8 *const v = at_path(t, room, "/axi/pcie@1000110000", "max-link-speed", 4, &n); return v && n == 4 && be32(v) >= 1 && be32(v) <= 3 ? (int)be32(v) : 0; }

int board_config(const u8 *t, u32 room, u8 out[16])
{
    static const char okay[] = "okay"; u32 n = 0; const u8 *v = fdt_value(t, room, "aliases", "blconfig", 128, &n); if (!v || n < 3) return 0;
    char path[128]; for (u32 i = 0; i < n; i++) { path[i] = v[i]; if (!v[i] != (i == n - 1)) return 0; }
    if (!(v = at_path(t, room, path, "status", 16, &n)) || n != sizeof okay) return 0;
    for (u32 i = 0; i < sizeof okay; i++) if (v[i] != (u8)okay[i]) return 0;
    if (cell(t, room, "reserved-memory", "#address-cells") != 2 || cell(t, room, "reserved-memory", "#size-cells") != 2 || !(v = at_path(t, room, path, "reg", 16, &n)) || n != 16) return 0;
    const u64 at = be64(v), size = be64(v + 8); if (at < 0x3c000000 || at >= 0x40000000 || !size || size > 65536 || size > 0x40000000 - at) return 0;
    for (int i = 0; i < 16; i++) out[i] = v[i];
    return 1;
}
int board_from_card(const u8 *t, u32 room) { return cell(t, room, "bootloader", "boot-mode") == 1; }
int board_trial(const u8 *t, u32 room) { return cell(t, room, "bootloader", "tryboot") == 1; }
u32 board_starts(const u8 *t, u32 room) { const u32 v = cell(t, room, "bootloader", "count"); return v < 256 ? v : 0; }

/* The word `kaslr=0` in the boot arguments, by itself */
static int no_slide(const u8 *line)
{
    static const char word[] = "kaslr=0";
    for (u32 i = 0; i < 1024 && line[i]; i++) {
        u32 k = 0; if (i && line[i - 1] != ' ') continue;
        while (word[k] && i + k < 1024 && line[i + k] == (u8)word[k]) k++;
        if (!word[k] && (i + k == 1024 || !line[i + k] || line[i + k] == ' ')) return 1;
    }
    return 0;
}
u64 board_slide(const u8 seed[256], const u8 *line)
{
    static const char label[] = "the kernel's slide, 1"; u8 all[sizeof label + 256], sum[32];
    if (no_slide(line)) return 0;
    for (u32 i = 0; i < sizeof label; i++) all[i] = label[i];
    for (u32 i = 0; i < 256; i++) all[sizeof label + i] = seed[i];
    sha256(all, sizeof all, sum); const u64 slide = (u64)((sum[0] | sum[1] << 8) % SLIDES) * SLIDE_STEP;
    for (u32 i = 0; i < sizeof all; i++) ((volatile u8 *)all)[i] = 0;
    for (u32 i = 0; i < sizeof sum; i++) ((volatile u8 *)sum)[i] = 0;
    return slide;
}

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
