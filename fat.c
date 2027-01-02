/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * fat.c: reads a file from the root folder of a FAT file system, for the loader. The format: Microsoft's "FAT32 File System Specification". Read only; FAT12 is not read. */
#include "fat.h"

struct fat { struct disk disk; u64 start, bytes, held, table, data; u8 *block; u32 cluster, clusters, length; int wide; };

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

/* A long name lies in pieces of 13 letters before the entry of its file, the last piece first (its number has 0x40 in it); each has the sum of the short name that it belongs to. `left`: the number of the piece that has to come next, 0 when all have; -1: this name is another one */
static int piece(const u8 *p, const char *name, u32 length, int *left, u8 *sum)
{
    static const u8 places[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 }; const u32 all = (length + 12) / 13, number = p[0] & 0x3f;
    if (p[0] & 0x40) { *left = number == all ? (int)all : -1; *sum = p[13]; }
    if (*left <= 0 || number != (u32)*left || p[13] != *sum) return *left = -1;
    for (u32 i = 0, at = (number - 1) * 13; i < 13; i++, at++) {
        const u32 c = le16(p + places[i]), want = at < length ? (u8)name[at] : at == length ? 0 : 0xffff;
        const u32 a = c >= 'A' && c <= 'Z' ? c | 32 : c, b = want >= 'A' && want <= 'Z' ? want | 32 : want; if (a != b) return *left = -1;
    }
    return --*left;
}
static u8 short_sum(const u8 *p) { u8 s = 0; for (int i = 0; i < 11; i++) s = (u8)((s & 1) << 7 | s >> 1) + p[i]; return s; }

/* The file: its length, 0 or more, and its first cluster */
static int look(struct fat *g, struct disk disk, u64 start, u64 most, const char *name, u32 room, u8 *block, u32 *begin)
{
    u8 folder[11]; u32 part = 0; while (part < 9 && name[part] && name[part] != '/') part++;       /* a folder before it, as its short name has it: 8 letters, and no ending */
    const int inside = name[part] == '/'; if (inside && (!part || part > 8)) return FAT_NO_FILE;
    for (u32 i = 0; inside && i < 11; i++) { const char c = i < part ? name[i] : ' '; folder[i] = c >= 'a' && c <= 'z' ? c - 32 : c; }
    if (inside) name += part + 1;
    u32 letters = 0; while (letters < 65 && name[letters]) letters++; if (!letters || letters > 64) return FAT_NO_FILE;
    int left = -1; u8 sum = 0;                                                  /* of a long name, over the bounds of clusters too */
    struct fat f = { .disk = disk, .start = start, .bytes = BLOCK, .held = ~0ul, .block = block };
    const u8 *b = bytes(&f, 0); if (!b) return FAT_READ;
    const u32 sector = le16(b + 11), per = b[13], kept = le16(b + 14), copies = b[16], roots = le16(b + 17), small = le16(b + 22), size = small ? small : le32(b + 36), all = le16(b + 19) ? le16(b + 19) : le32(b + 32);
    if (b[510] != 0x55 || b[511] != 0xaa || (sector != 512 && sector != 4096) || !per || (per & (per - 1)) || !kept || !copies || copies > 2 || !size || roots * 32 % sector) return FAT_NONE;
    const u64 before = kept + (u64)copies * size + roots * 32 / sector; if (before >= all || before * sector >= most) return FAT_DAMAGED;
    f.clusters = (all - before) / per; f.wide = f.clusters >= 65525; f.cluster = sector * per; f.bytes = (u64)all * sector; f.table = (u64)kept * sector; f.data = before * sector;
    if (f.clusters < 4085 || f.wide != !roots || (u64)size * sector / (f.wide ? 4 : 2) < f.clusters + 2) return FAT_NONE;
    if (f.clusters > (most / sector - before) / per) f.clusters = (most / sector - before) / per;                                  /* what lies behind the partition is not the file system's */
    u32 c = f.wide ? le32(b + 44) : 0, first = 0, length = 0; int e, found = 0, top = 1, want = inside;      /* top: this is the root folder; want: the folder is looked for, and not yet the file */
    if (f.wide && (c < 2 || c >= f.clusters + 2)) return FAT_DAMAGED;
    for (u32 turns = 0, end = 0; !found && !end; turns++) {                     /* a folder: a chain of clusters, or the root folder of FAT16, one piece before them */
        const int chain = f.wide || !top; const u64 at = chain ? f.data + (u64)(c - 2) * f.cluster : f.data - roots * 32; const u32 n = chain ? f.cluster : roots * 32; u32 next = 0;
        if ((u64)turns * f.cluster >= 65536 * 32) return FAT_DAMAGED;           /* a folder has 65536 entries at most: this one leads back into itself */
        for (u32 i = 0; i < n && !found && !next; i += 32) {
            const u8 *p = bytes(&f, at + i); if (!p) return FAT_READ;
            if (!p[0]) { end = 1; break; }
            if (want) {
                int same = p[0] != 0xe5 && (p[11] & 0x3f) != 0x0f && (p[11] & 0x18) == 0x10; for (int k = 0; k < 11; k++) same &= p[k] == folder[k];
                if (same) next = le16(p + 26) | (f.wide ? le16(p + 20) << 16 : 0), want = 0;
                if (same && (next < 2 || next >= f.clusters + 2)) return FAT_DAMAGED;
                continue;
            }
            if (letters != 11 && p[0] != 0xe5 && (p[11] & 0x3f) == 0x0f) { (void)piece(p, name, letters, &left, &sum); continue; }
            const int whole = left == 0 && sum == short_sum(p); left = -1;
            if (p[0] == 0xe5 || (p[11] & 0x18)) continue;                       /* deleted; the volume's name, long names, folders */
            int same = 1; if (letters != 11) same = whole; else for (int k = 0; k < 11; k++) same &= p[k] == (u8)name[k];
            if (same) { found = 1; first = le16(p + 26) | (f.wide ? le16(p + 20) << 16 : 0); length = le32(p + 28); }
        }
        if (next) { c = next; top = 0; turns = ~0u; left = -1; continue; }      /* and now in that folder, from its beginning */
        if (!chain) break;
        if (!found && !end) { if ((e = following(&f, &c))) return e == -2 ? FAT_READ : FAT_DAMAGED; if (!c) break; }
    }
    if (!found) return FAT_NO_FILE;
    f.length = length; *g = f; *begin = first; if (room == ~0u) return 0;        /* fat_runs() */
    return length > room || length > 0x7fffffff ? FAT_TOO_LONG : (int)length;
}
int fat_file(struct disk disk, u64 start, u64 most, const char *name, u8 *to, u32 room, u8 *block)
{
    struct fat f; u32 first; int e; const int all = look(&f, disk, start, most, name, room, block, &first); if (all < 0) return all;
    const u32 length = all;
    for (u32 done = 0; done < length;) {
        if (first < 2 || first >= f.clusters + 2) return FAT_DAMAGED;           /* also when the chain ends before the file does */
        const u64 at = f.data + (u64)(first - 2) * f.cluster;
        for (u32 i = 0; i < f.cluster && done < length;) {                      /* up to the end of the block that is held */
            const u8 *p = bytes(&f, at + i); u32 n = BLOCK - (at + i) % BLOCK; if (!p) return FAT_READ;
            if (n > f.cluster - i) n = f.cluster - i;
            if (n > length - done) n = length - done;
            for (i += n; n; n--) to[done++] = *p++;
        }
        if (done < length && (e = following(&f, &first))) return e == -2 ? FAT_READ : FAT_DAMAGED;
    }
    return length;
}
/* Clusters that lie one behind the other in one go, and whole blocks straight to their place: the file begins there as far behind a boundary of 4096 as its clusters do on the drive */
int fat_large(struct disk disk, u64 start, u64 most, const char *name, u8 *to, u32 room, u8 *block, u32 *shift)
{
    struct fat f; u32 first; int e; const int all = look(&f, disk, start, most, name, room, block, &first); if (all < 0) return all;
    const u32 length = all; *shift = 0; if (f.cluster % BLOCK) return fat_file(disk, start, most, name, to, room, block);
    *shift = f.data % BLOCK; to += *shift;
    for (u32 done = 0; done < length;) {
        const u32 from = first; u64 run = 0;
        do {
            if (first < 2 || first >= f.clusters + 2) return FAT_DAMAGED;
            run += f.cluster; if (done + run < length && (e = following(&f, &first))) return e == -2 ? FAT_READ : FAT_DAMAGED;
        } while (done + run < length && first == from + run / f.cluster);
        if (run > length - done) run = length - done;
        const u64 at = f.data + (u64)(from - 2) * f.cluster;
        for (u32 i = 0; i < run;) {
            u32 n = (run - i) & ~(BLOCK - 1);
            if ((at + i) % BLOCK == 0 && n) { if (disk.read(disk.context, start + at + i, to + done + i, n)) return FAT_READ; i += n; continue; }
            const u8 *p = bytes(&f, at + i); n = BLOCK - (at + i) % BLOCK; if (!p) return FAT_READ;
            if (n > run - i) n = run - i;
            for (; n; n--) to[done + i++] = *p++;
        }
        done += run;
    }
    return length;
}
int fat_runs(struct disk disk, u64 start, u64 most, const char *name, u8 *block, struct fat_runs *r)
{
    struct fat f; u32 first; int e = look(&f, disk, start, most, name, ~0u, block, &first); r->disk = disk; r->bytes = r->room = 0; r->runs = 0; if (e) return e;
    if (f.cluster % BLOCK) return FAT_SMALL;
    for (r->bytes = f.length; r->room < r->bytes; r->room += f.cluster) {
        if (first < 2 || first >= f.clusters + 2) return FAT_DAMAGED;           /* also when the chain ends before the file does */
        const u64 at = start + f.data + (u64)(first - 2) * f.cluster; const u32 k = r->runs;
        if (k && r->run[k - 1].at + r->run[k - 1].bytes == at) r->run[k - 1].bytes += f.cluster;
        else if (k == FAT_RUNS) return FAT_SCATTERED;
        else { r->run[k].at = at; r->run[k].bytes = f.cluster; r->runs++; }
        if (r->room + f.cluster < r->bytes && (e = following(&f, &first))) return e == -2 ? FAT_READ : FAT_DAMAGED;
    }
    return 0;
}
int fat_part(void *runs, u64 byte, void *to, u64 bytes)
{
    struct fat_runs *const r = runs; u64 before = 0, done = 0; if ((byte | bytes | (u64)to) % BLOCK || byte > r->room || bytes > r->room - byte) return -1;
    for (u32 i = 0; i < r->runs && done < bytes; before += r->run[i++].bytes) {
        const u64 at = byte + done - before; if (at >= r->run[i].bytes) continue;
        const u64 n = r->run[i].bytes - at < bytes - done ? r->run[i].bytes - at : bytes - done;
        const int e = r->disk.read(r->disk.context, r->run[i].at + at, (u8 *)to + done, n); if (e) return e;
        done += n;
    }
    return 0;
}
