// Copyright 2026 Alex Garcia
// SPDX-License-Identifier: Apache-2.0
/* handoff.c: /chosen/bootloader of the firmware's own device tree, of this very start, for macOS (PiUtilities asks for it).
 * pack.py leaves a node chosen/bootloader with one property "room" in Apple's tree; here it becomes a node with those of the
 * properties below that the firmware has, byte for byte, and the place of the bootloader's settings in the memory; or, if anything at all is wrong with the firmware's tree, it goes away.
 * Never /chosen/bootloader/usb (numbers of the owner's drive), never a value of our own ("signed" is missing if the firmware has none).
 * Everything is read and written by bytes: the MMU is off. */
typedef unsigned char u8; typedef __UINT32_TYPE__ h32; typedef __UINT64_TYPE__ h64;
#define FDT_MAX 0x100000u
static h32 be(const u8 *p) { return (h32)p[0] << 24 | (h32)p[1] << 16 | (h32)p[2] << 8 | p[3]; }
static h32 le(const u8 *p) { return (h32)p[3] << 24 | (h32)p[2] << 16 | (h32)p[1] << 8 | p[0]; }
static void wle(u8 *p, h32 v) { for (int i = 0; i < 4; i++) *(volatile u8 *)(p + i) = v >> 8 * i; }
/* is the string at p, which may not go on past e, s? */
static int same(const u8 *p, const u8 *e, const char *s) { for (; p < e; p++, s++) { if (*p != (u8)*s) return 0; if (!*s) return 1; } return 0; }

static const struct { char name[17]; u8 exact, most; } wanted[] = {
    { "boot-mode", 4, 4 }, { "partition", 4, 4 }, { "tryboot", 4, 4 }, { "signed", 4, 4 }, { "build-timestamp", 4, 4 }, { "update-timestamp", 4, 4 }, { "version", 0, 128 } };
enum { WANTED = sizeof wanted / sizeof *wanted };
struct found { const u8 *at; h32 size; };

/* The firmware's tree (a flattened one): fills f, says how many; 0 if there is no such node, or the tree is not right. */
static int firmware_settings(const u8 *t, h32 room, struct found f[WANTED]) {
    for (int i = 0; i < WANTED; i++) f[i].at = 0, f[i].size = 0;
    if (room < 40 || be(t) != 0xd00dfeed) return 0;
    h32 total = be(t + 4), to = be(t + 8), so = be(t + 12), last = be(t + 24), to_size = be(t + 36), so_size = be(t + 32);
    if (total < 40 || total > room || last > 17 || be(t + 20) < 17 || so > total || so_size > total - so || to > total || to_size > total - to || to & 3) return 0;   /* to: the nodes, so: the names of the properties */
    const u8 *p = t + to, *e = p + to_size, *s = t + so, *se = s + so_size;
    int depth = 0, in = 0, n = 0, seen = 0;             /* in: 1 root, 2 chosen, 3 bootloader: how much of the path we are inside of */
    while (e - p >= 4) {
        h32 k = be(p); p += 4;
        if (k == 1) {                                   /* a node begins */
            const u8 *a = p; while (p < e && *p) p++;
            if (p == e) return 0;
            h32 len = p - a + 1; if (((len + 3) & ~3u) > (h64)(e - a)) return 0;
            p = a + ((len + 3) & ~3u); depth++;
            if (depth == 1 && in == 0 && len == 1) in = 1;
            else if (depth == 2 && in == 1 && same(a, e, "chosen")) in = 2;
            else if (depth == 3 && in == 2 && same(a, e, "bootloader")) { in = 3; if (seen++) return 0; }
        } else if (k == 2) {
            if (depth == 0) return 0;
            if (in == depth) in--;
            depth--;
        } else if (k == 3) {
            if (e - p < 8 || depth == 0) return 0;
            h32 size = be(p), name = be(p + 4); p += 8;
            if (size > (h64)(e - p) || ((size + 3) & ~3u) > (h64)(e - p) || name >= so_size) return 0;
            if (in == 3 && depth == 3) for (int i = 0; i < WANTED; i++) if (same(s + name, se, wanted[i].name)) {
                if (f[i].at || (wanted[i].exact ? size != wanted[i].exact : size == 0 || size > wanted[i].most)) return 0;
                if (!wanted[i].exact) for (h32 k = 0; k < size; k++) if (k == size - 1 ? p[k] != 0 : p[k] < 32 || p[k] > 126) return 0;   /* a text and nothing behind it: a wrong length cannot take a neighbour along */
                f[i].at = p; f[i].size = size; n++;
            }
            p += (size + 3) & ~3u;
        } else if (k == 9) return depth == 0 && seen == 1 ? n : 0;
        else if (k != 4) return 0;
    }
    return 0;
}

/* Apple's tree: the end of the node at p, or 0. */
static u8 *node_end(u8 *p, u8 *e, int depth) {
    if (depth > 16 || e - p < 8) return 0;
    h32 props = le(p), children = le(p + 4); p += 8;
    while (props--) {
        if (e - p < 36) return 0;
        h32 size = le(p + 32) & 0x7fffffff; p += 36;
        if (size > (h64)(e - p) || ((size + 3) & ~3u) > (h64)(e - p)) return 0;
        p += (size + 3) & ~3u;
    }
    while (children--) if (!(p = node_end(p, e, depth + 1))) return 0;
    return p;
}
/* the value of a property of the node at p (which node_end has walked), and where its children begin */
static const u8 *prop(u8 *p, const char *name, h32 *size, u8 **children) {
    h32 props = le(p); const u8 *v = 0; p += 8;
    while (props--) { h32 n = le(p + 32) & 0x7fffffff; if (same(p, p + 32, name)) v = p + 36, *size = n; p += 36 + ((n + 3) & ~3u); }
    if (children) *children = p;
    return v;
}
static u8 *child(u8 *p, u8 *e, const char *name) {
    u8 *c; h32 n = le(p + 4), size = 0; prop(p, "name", &size, &c);
    for (; n--; c = node_end(c, e, 0)) { const u8 *v = prop(c, "name", &size, 0); if (v && same(v, v + size, name)) return c; }
    return 0;
}
/* The size at which Apple draws Recovery's first page, the start options: 2, twice as large as all pages after it; 1 if the display driver in this image sees to it that it is not. Its node in Apple's tree says so */
static __attribute__((unused)) h32 recovery_scale(u8 *tree, h32 size) {
    u8 *const e = tree + size, *node; h32 n = 0; const u8 *v;
    if (!size || !node_end(tree, e, 0) || !(node = child(tree, e, "arm-io")) || !(node = child(node, e, "screen")) || !(v = prop(node, "recovery-scale", &n, 0)) || n != 4) return 2;
    return le(v) == 1 ? 1 : 2;
}
static u8 *add(u8 *p, const char *name, const u8 *v, h32 size) {
    for (int i = 0; i < 32; i++) { *(volatile u8 *)p++ = *name; if (*name) name++; }
    wle(p, size); p += 4;
    for (h32 i = 0; i < ((size + 3) & ~3u); i++) *(volatile u8 *)p++ = i < size ? v[i] : 0;
    return p;
}
/* Returns how many properties were handed on (0: the node is gone), or -1 if Apple's tree has no such room; *size is the tree's new length. region: 16 bytes for one more, config-region (board_config()), or 0. */
static int hand_off(const u8 *fdt, h32 fdt_room, const u8 *region, u8 *tree, h32 *size) {
    u8 *e = tree + *size, *all = node_end(tree, e, 0), *chosen, *node; h32 room = 0;
    if (!all || !(chosen = child(tree, e, "chosen")) || !(node = child(chosen, e, "bootloader")) || !prop(node, "room", &room, 0)) return -1;
    struct found f[WANTED]; int n = fdt ? firmware_settings(fdt, fdt_room, f) : 0;
    u8 *end = node_end(node, e, 0), *p = node; h32 need = 8 + 36 + 12;
    for (int i = 0; n && i < WANTED; i++) if (f[i].at) need += 36 + ((f[i].size + 3) & ~3u);
    if (need > (h64)(end - node)) n = 0;
    const int more = n && region && need + 36 + 16 <= (h64)(end - node);
    if (n) {
        wle(p, 1 + n + more); wle(p + 4, 0); p = add(p + 8, "name", (const u8 *)"bootloader", 11);
        for (int i = 0; i < WANTED; i++) if (f[i].at) p = add(p, wanted[i].name, f[i].at, f[i].size);
        if (more) p = add(p, "config-region", region, 16);
    } else wle(chosen + 4, le(chosen + 4) - 1);
    *size -= end - p;
    while (end < e) *(volatile u8 *)p++ = *end++;       /* the rest of the tree moves up */
    while (p < e) *(volatile u8 *)p++ = 0;
    return n + more;
}
