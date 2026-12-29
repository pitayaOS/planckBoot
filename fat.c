/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * fat.c: reads a small file from a FAT file system, for the loader. The format: Microsoft's "FAT32 File System Specification". Read only; FAT12 is not read. */
#include "fat.h"

struct fat { struct disk disk; u64 start, bytes, held, table, data; u8 *block; u32 cluster, clusters; int wide; };

/* The bytes at `at`, which do not go over a boundary of 4096. 0: not read */
static const u8 *bytes(struct fat *f, u64 at)
{
    const u64 want = at & ~(u64)(BLOCK - 1);
    if (at >= f->bytes) return 0;
    if (f->held != want) { f->held = ~0ul; if (f->disk.read(f->disk.context, f->start + want, f->block, BLOCK)) return 0; f->held = want; }
    return f->block + at % BLOCK;
}

/* The cluster behind `c`; 0: the last. -1: damaged, -2: not read */
static int following(struct fat *f, u32 *c)
{
    const u8 *p = bytes(f, f->table + (u64)*c * (f->wide ? 4 : 2)); if (!p) return -2;
    const u32 n = f->wide ? le32(p) & 0xfffffff : le16(p);
    if (n >= (f->wide ? 0xffffff8u : 0xfff8u)) { *c = 0; return 0; }
    if (n < 2 || n >= f->clusters + 2) return -1;
    *c = n; return 0;
}

int fat_file(struct disk disk, u64 start, const char *name, u8 *to, u32 room, u8 *block)
{
    struct fat f = { .disk = disk, .start = start, .bytes = BLOCK, .held = ~0ul, .block = block };
    const u8 *b = bytes(&f, 0); if (!b) return FAT_READ;
    const u32 sector = le16(b + 11), per = b[13], kept = le16(b + 14), copies = b[16], roots = le16(b + 17), small = le16(b + 22), size = small ? small : le32(b + 36), all = le16(b + 19) ? le16(b + 19) : le32(b + 32);
    if (b[510] != 0x55 || b[511] != 0xaa || (sector != 512 && sector != 4096) || !per || (per & (per - 1)) || !kept || !copies || copies > 2 || !size || roots * 32 % sector) return FAT_NONE;
    const u64 before = kept + (u64)copies * size + roots * 32 / sector; if (before >= all) return FAT_DAMAGED;
    f.clusters = (all - before) / per; f.wide = f.clusters >= 65525; f.cluster = sector * per; f.bytes = (u64)all * sector; f.table = (u64)kept * sector; f.data = before * sector;
    if (f.clusters < 4085 || f.wide != !roots || (u64)size * sector / (f.wide ? 4 : 2) < f.clusters + 2) return FAT_NONE;
    u32 c = f.wide ? le32(b + 44) : 0, first = 0, length = 0; int e, found = 0;
    if (f.wide && (c < 2 || c >= f.clusters + 2)) return FAT_DAMAGED;
    for (u32 turns = 0, end = 0; !found && !end; turns++) {                     /* the root folder: a chain of clusters, or with FAT16 one piece before them */
        const u64 at = f.wide ? f.data + (u64)(c - 2) * f.cluster : f.data - roots * 32; const u32 n = f.wide ? f.cluster : roots * 32;
        if (turns > 65536) return FAT_DAMAGED;
        for (u32 i = 0; i < n && !found; i += 32) {
            const u8 *p = bytes(&f, at + i); if (!p) return FAT_READ;
            if (!p[0]) { end = 1; break; }
            if (p[0] == 0xe5 || (p[11] & 0x18)) continue;                       /* deleted; the volume's name, long names, folders */
            int same = 1; for (int k = 0; k < 11; k++) same &= p[k] == (u8)name[k];
            if (same) { found = 1; first = le16(p + 26) | (f.wide ? le16(p + 20) << 16 : 0); length = le32(p + 28); }
        }
        if (!f.wide) break;
        if (!found && !end) { if ((e = following(&f, &c))) return e == -2 ? FAT_READ : FAT_DAMAGED; if (!c) break; }
    }
    if (!found) return FAT_NO_FILE;
    if (length > room) return FAT_TOO_LONG;
    for (u32 done = 0; done < length;) {
        if (first < 2 || first >= f.clusters + 2) return FAT_DAMAGED;           /* also when the chain ends before the file does */
        const u64 at = f.data + (u64)(first - 2) * f.cluster;
        for (u32 i = 0; i < f.cluster && done < length; i++, done++) { const u8 *p = bytes(&f, at + i); if (!p) return FAT_READ; to[done] = *p; }
        if (done < length && (e = following(&f, &first))) return e == -2 ? FAT_READ : FAT_DAMAGED;
    }
    return length;
}
