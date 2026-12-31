/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * apfs.c: reads files from an APFS volume, for the loader. Structures and their names: Apple's "Apple File System Reference". Read only; whole blocks
 * of 4096 bytes. Every block of the file system's own is checked by its checksum, and every offset in it before it is used. Files have no checksum.
 * Not read, but refused: encrypted volumes, compressed files, containers over two drives (Fusion). */
#include "apfs.h"

enum { NX = 1, TREE_ROOT = 2, TREE_NODE = 3, OMAP = 11, FS = 13 };              /* types of objects */
enum { ROOT = 1, LEAF = 2, FIXED = 4 };                                         /* flags of a node */
enum { INODE = 3, EXTENT = 8, ENTRY = 9 };                                      /* types of records in the file tree */
struct record { const u8 *key, *value; u32 key_size, value_size; };

const char *apfs_error(int e)
{
    static const char *const text[] = { "right", "the drive did not read", "damaged", "no APFS container", "a form that is not known here", "no such volume", "encrypted", "no such file", "not a regular file", "compressed" };
    return e <= 0 && e >= -9 ? text[-e] : "?";
}

/* Fletcher's checksum of 64 bits over all but its own 8 bytes. The sums stay below 2^64 for a whole block, so one remainder at the end is enough. */
static int sound(const u8 *b)
{
    const u32 *w = (const u32 *)b; u64 a = 0, c = 0; const u64 m = 0xffffffff;  /* blocks are aligned */
    for (u32 i = 2; i < BLOCK / 4; i++) { a += w[i]; c += a; }
    a %= m; c %= m;
    const u64 low = m - (a + c) % m, high = m - (a + low) % m;
    return w[0] == (u32)low && w[1] == (u32)high;
}

static int blocks(struct apfs *a, u64 block, u64 count, void *to)
{
    if (block >= a->blocks || count > a->blocks - block) return APFS_DAMAGED;
    return a->disk.read(a->disk.context, a->start + block * BLOCK, to, count * BLOCK) ? APFS_READ : APFS_OK;
}

static int object(struct apfs *a, u64 block, u32 kind, u8 *to)
{
    const int e = blocks(a, block, 1, to); if (e) return e;
    const u32 is = le32(to + 24) & 0xffff;
    return sound(to) && (is == kind || (kind == TREE_NODE && is == TREE_ROOT)) ? APFS_OK : APFS_DAMAGED;
}

/* Record `i` of a node. Keys count from the end of the table, values back from the end of the node, where a root has 40 bytes about the tree. */
static int record(const u8 *n, u32 i, struct record *r)
{
    const u32 flags = le16(n + 32), table = 56 + le16(n + 40), keys = table + le16(n + 42), end = BLOCK - (flags & ROOT ? 40 : 0);
    const u32 row = flags & FIXED ? 4 : 8, t = table + i * row; u32 k, v;
    if (i >= BLOCK || i >= le32(n + 36) || keys > end || t + row > keys) return APFS_DAMAGED;
    if (flags & FIXED) { k = le16(n + t); v = le16(n + t + 2); r->key_size = 16; r->value_size = flags & LEAF ? 16 : 8; }  /* only object maps */
    else { k = le16(n + t); r->key_size = le16(n + t + 2); v = le16(n + t + 4); r->value_size = le16(n + t + 6); }
    if (keys + k + r->key_size > end || v > end - keys || r->value_size > v || r->key_size < 8) return APFS_DAMAGED;
    if (!(flags & LEAF) && r->value_size < 8) return APFS_DAMAGED;
    r->key = n + keys + k; r->value = n + end - v; return APFS_OK;
}

/* The block of a virtual object: in an object map the last record at or before {object, transaction}. */
static int resolve(struct apfs *a, u64 map, u64 oid, u64 *block)
{
    u32 above = APFS_LEVELS;
    for (u64 at = map;;) {
        int e = object(a, at, TREE_NODE, a->one); if (e) return e;
        const u32 level = le16(a->one + 34), flags = le16(a->one + 32), count = le32(a->one + 36); struct record r, best = { 0 };
        if (level >= above || !(flags & FIXED) || !(flags & LEAF) != (level != 0)) return APFS_DAMAGED;
        above = level;
        for (u32 low = 0, high = count; low < high;) {
            const u32 i = low + (high - low) / 2; if ((e = record(a->one, i, &r))) return e;
            const u64 o = le64(r.key), x = le64(r.key + 8);
            if (o < oid || (o == oid && x <= a->xid)) { best = r; low = i + 1; } else high = i;
        }
        if (!best.key) return APFS_DAMAGED;
        if (level) { at = le64(best.value); continue; }
        if (le64(best.key) != oid || (le32(best.value) & 1)) return APFS_DAMAGED;       /* deleted */
        if (le32(best.value) & 4) return APFS_ENCRYPTED;
        *block = le64(best.value + 8); return APFS_OK;
    }
}

static int map(struct apfs *a, u64 block, u64 *root)
{
    const int e = object(a, block, OMAP, a->one); if (e) return e;
    *root = le64(a->one + 48); return APFS_OK;
}

int apfs_open(struct apfs *a, struct disk disk, u64 start)
{
    a->disk = disk; a->start = start; a->blocks = 1; a->xid = 0; a->files = 0;
    int e = blocks(a, 0, 1, a->one); if (e) return e;
    if (le32(a->one + 32) != 0x4253584e) return APFS_NONE;                      /* NXSB */
    if (le32(a->one + 36) != BLOCK) return APFS_UNKNOWN;
    const u32 count = le32(a->one + 104); const u64 first = le64(a->one + 112); u64 map_block = 0;
    if (count >> 31) return APFS_UNKNOWN;                                       /* its checkpoints are not in one piece */
    a->blocks = le64(a->one + 40);
    for (u32 i = 0; i < count; i++) {                                           /* the newest that is whole; the block 0 may be older */
        if ((e = blocks(a, first + i, 1, a->one))) return e;
        if ((le32(a->one + 24) & 0xffff) != NX || le32(a->one + 32) != 0x4253584e || le64(a->one + 16) <= a->xid || !sound(a->one)) continue;
        if (le64(a->one + 64) & ~2ull) return APFS_UNKNOWN;                     /* features without which it cannot be read; 2: APFS as it has been since 2017 */
        a->xid = le64(a->one + 16); map_block = le64(a->one + 160);
    }
    return a->xid ? map(a, map_block, &a->objects) : APFS_DAMAGED;
}

static int same(const u8 *name, const char *want, u32 size, int folds)
{
    for (u32 i = 0; i < size; i++) {
        u32 x = name[i], y = (u8)want[i];
        if (folds) { if (x - 'A' < 26) x += 32; if (y - 'A' < 26) y += 32; }
        if (x != y) return 0;
    }
    return 1;
}

int apfs_look(struct apfs *a, const char *volume, u32 role, const u8 *group)
{
    /* The newest superblock, whose number is known, again: resolve() uses the only spare block. It goes into the path's first block, a volume's into the second; nothing uses them before a mount */
    u8 *const super = a->path[0], *const v = a->path[1]; u32 size = 0, k = 0; int e;
    while (volume && volume[size]) size++;
    if (size > 255) return APFS_NO_VOLUME;
    if ((e = blocks(a, 0, 1, super))) return e;
    const u32 count = le32(super + 104); const u64 first = le64(super + 112);
    for (; k < count; k++) { if ((e = blocks(a, first + k, 1, super))) return e; if ((le32(super + 24) & 0xffff) == NX && le64(super + 16) == a->xid && sound(super)) break; }
    if (k == count) return APFS_DAMAGED;
    for (u32 i = 0; i < 100; i++) {
        u64 block; const u64 oid = le64(super + 184 + 8 * i); if (!oid) continue;
        if ((e = resolve(a, a->objects, oid, &block)) || (e = object(a, block, FS, v))) return e;
        if (le32(v + 32) != 0x42535041) return APFS_DAMAGED;                    /* APSB */
        if (volume && !same(v + 704, volume, size + 1, 0)) continue;
        if (role && le16(v + 964) != role) continue;
        if (group) { int right = 1; for (int g = 0; g < 16; g++) right &= v[1008 + g] == group[g]; if (!right) continue; }
        return APFS_OK;
    }
    return APFS_NO_VOLUME;
}

int apfs_sealed(const struct apfs *a) { return (le64(a->path[1] + 56) & 0x20) != 0; }

int apfs_locked(const struct apfs *a) { return !(le64(a->path[1] + 264) & 1); }

int apfs_mount(struct apfs *a, const char *volume, u32 role)
{
    int e = apfs_look(a, volume, role, 0); if (e) return e;
    const u8 *v = a->path[1]; const u64 needs = le64(v + 56), tree = le64(v + 136);
    if (apfs_locked(a)) return APFS_ENCRYPTED;
    if (needs & ~0xbull) return APFS_UNKNOWN;                                   /* known: both ways to compare names, and dataless snapshots. Not 0x20, sealed: its extents are in a tree of their own */
    a->folds = needs & 1;
    if ((e = map(a, le64(v + 128), &a->volume_objects))) return e;
    a->files = tree; return APFS_OK;
}

static int node(struct apfs *a, u64 oid, u32 depth)
{
    u64 block; int e = resolve(a, a->volume_objects, oid, &block);
    if (e || (e = object(a, block, TREE_NODE, a->path[depth]))) return e;
    return le64(a->path[depth] + 8) == oid && !(le16(a->path[depth] + 32) & FIXED) ? APFS_OK : APFS_DAMAGED;
}

/* Keys: {object, type}, and for an extent the place in the file. Directory entries are sorted by a hash of the name, which is not looked at. */
static int before(const struct record *r, u64 object, u32 type, u64 place)
{
    const u64 head = le64(r->key), o = head & ~(15ull << 60); const u32 t = head >> 60;
    if (o != object) return o < object;
    if (t != type) return t < type;
    return type == EXTENT && r->key_size >= 16 && le64(r->key + 8) < place;
}

/* The next record of the file tree, in order. APFS_NOT_FOUND: there is none. */
static int next(struct apfs *a, struct record *r)
{
    u32 d = a->levels - 1; int e;
    while (a->at[d] >= le32(a->path[d] + 36)) { if (d == 0) return APFS_NOT_FOUND; d--; }
    while (d + 1 < a->levels) {
        if ((e = record(a->path[d], a->at[d]++, r)) || (e = node(a, le64(r->value), d + 1))) return e;
        a->at[++d] = 0;
        if (le16(a->path[d] + 34) != a->levels - 1 - d || !le32(a->path[d] + 36)) return APFS_DAMAGED;
    }
    return record(a->path[d], a->at[d]++, r);
}

/* The first record at or after a key; next() goes on behind it. `last`: the last one before the key, if there is one: an extent that begins earlier. */
static int seek(struct apfs *a, u64 object, u32 type, u64 place, struct record *r)
{
    int e = node(a, a->files, 0); if (e) return e;
    a->levels = le16(a->path[0] + 34) + 1; if (a->levels > APFS_LEVELS) return APFS_UNKNOWN;
    for (u32 d = 0;; d++) {
        const u8 *n = a->path[d]; const u32 level = a->levels - 1 - d; u32 low = 0, high = le32(n + 36);
        if (le16(n + 34) != level || !(le16(n + 32) & LEAF) != (level != 0)) return APFS_DAMAGED;
        while (low < high) { const u32 i = low + (high - low) / 2; if ((e = record(n, i, r))) return e; if (before(r, object, type, place)) low = i + 1; else high = i; }
        if (!level) { a->at[d] = low; return next(a, r); }
        if (low) low--;                                                         /* the child whose first key is before it */
        if ((e = record(n, low, r))) return e;
        a->at[d] = low + 1;
        if ((e = node(a, le64(r->value), d + 1))) return e;
    }
}

static int is(const struct record *r, u64 object, u32 type) { return le64(r->key) == (object | (u64)type << 60); }

struct inode { u64 stream, size; u32 mode, flags; };
static int inode(struct apfs *a, u64 number, struct inode *out)
{
    struct record r; const int e = seek(a, number, INODE, 0, &r); if (e) return e;
    if (!is(&r, number, INODE)) return APFS_NOT_FOUND;
    if (r.value_size < 92) return APFS_DAMAGED;
    out->stream = le64(r.value + 8); out->flags = le32(r.value + 68); out->mode = le16(r.value + 80); out->size = 0;
    if (r.value_size >= 96) {                                                   /* fields behind it: a table of {type, flags, size}, then each one, padded to 8 */
        const u32 count = le16(r.value + 92); u32 at = 96 + 4 * count;
        for (u32 i = 0; i < count; i++) {
            if (96 + 4 * i + 4 > r.value_size) return APFS_DAMAGED;
            const u8 *f = r.value + 96 + 4 * i; const u32 size = le16(f + 2); if (at + size > r.value_size) return APFS_DAMAGED;
            if (f[0] == 8 && size >= 8) out->size = le64(r.value + at);         /* the data stream */
            at += (size + 7) & ~7u;
        }
    }
    return APFS_OK;
}

int apfs_find(struct apfs *a, const char *path, struct apfs_file *file)
{
    u64 number = 2; struct inode n; struct record r; int e = inode(a, number, &n); if (e) return e;     /* 2: the volume's root */
    for (;;) {
        while (*path == '/') path++;
        if (!*path) break;
        if ((n.mode & 0170000) != 0040000) return APFS_NOT_FOUND;
        u32 size = 0; while (path[size] && path[size] != '/') { if ((u8)path[size] > 126) return APFS_NOT_FOUND; size++; }
        for (e = seek(a, number, ENTRY, 0, &r);; e = next(a, &r)) {
            if (e) return e;
            if (!is(&r, number, ENTRY)) return APFS_NOT_FOUND;
            /* with a hash the name's length shares 32 bits with it; both count the zero at the end */
            const u32 head = r.key_size >= 12 && (le32(r.key + 8) & 0x3ff) + 12 == r.key_size ? 12 : 10;
            if (r.key_size == head + size + 1 && r.value_size >= 8 && r.key[r.key_size - 1] == 0 && same(r.key + head, path, size, a->folds)) break;
        }
        number = le64(r.value); if ((e = inode(a, number, &n))) return e;
        path += size;
    }
    if ((n.mode & 0170000) != 0100000) return APFS_NO_FILE;
    if (n.flags & 0x20) return APFS_COMPRESSED;
    file->stream = n.stream; file->size = n.size; return APFS_OK;
}

int apfs_read(struct apfs *a, const struct apfs_file *file, u64 offset, void *to, u64 bytes)
{
    struct record r; u8 *out = to; int e;
    if (offset % BLOCK || (u64)(unsigned long)to % BLOCK) return APFS_UNKNOWN;
    if (offset > file->size || bytes > file->size - offset) return APFS_NOT_FOUND;
    u64 left = (bytes + BLOCK - 1) / BLOCK;
    if (!left) return APFS_OK;
    /* The extent that holds `offset` may begin before it: extents are asked for from the start of the file. A file for the loader is read from there. */
    for (e = seek(a, file->stream, EXTENT, 0, &r); left; e = next(a, &r)) {
        if (e) return e == APFS_NOT_FOUND ? APFS_DAMAGED : e;
        if (!is(&r, file->stream, EXTENT) || r.key_size < 16 || r.value_size < 16) return APFS_DAMAGED;         /* it ends before the file does */
        const u64 place = le64(r.key + 8), size = le64(r.value) & ((1ull << 56) - 1), block = le64(r.value + 8);
        if (place % BLOCK || size % BLOCK || !size) return APFS_DAMAGED;
        if (place + size <= offset) continue;
        if (place > offset) return APFS_DAMAGED;
        const u64 skip = (offset - place) / BLOCK, here = size / BLOCK - skip, n = here < left ? here : left;
        if (block) { if ((e = blocks(a, block + skip, n, out))) return e; }
        else for (u64 *z = (u64 *)out; z < (u64 *)(out + n * BLOCK); z++) *z = 0;                              /* a hole */
        out += n * BLOCK; offset += n * BLOCK; left -= n;
    }
    return APFS_OK;
}
