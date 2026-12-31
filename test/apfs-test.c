/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * apfs-test, for apfs.sh; on the image of a drive with a partition table (gpt_find() in nvme.c, apfs.c):
 *   parts <drive>                                           the first byte of each partition of a kind, as gpt_find() finds them
 *   look <drive> <volume, or -> <role> <group, or ->        the first such volume: in which APFS partition, and whether it is sealed
 *   files <drive> <volume> <folder> <path>...               compares each file with the one in the folder, first as a whole, then in parts
 * What is spoilt while it is read; nothing may then be read or written where it does not belong:
 *   HARM=<seed>: a block of the file system's own may come with a few wrong bytes and a right sum; of the partition table, with wrong bytes
 *   ROT=<seed>: with one wrong bit, and so a wrong sum; each has to be noticed */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../apfs.h"
#include "../nvme.h"
static const char *const names[] = { "right", "READ", "DAMAGED", "NONE", "UNKNOWN", "NO_VOLUME", "ENCRYPTED", "NOT_FOUND", "NO_FILE", "COMPRESSED" };
static struct apfs *a; static int fd, harm, rot, table; static u64 pieces, bent;
static void sum(const u8 *b, u32 s[2]) { u32 w; u64 x = 0, y = 0; const u64 m = 0xffffffff; for (u32 i = 8; i < 4096; i += 4) { memcpy(&w, b + i, 4); x = (x + w) % m; y = (y + x) % m; } s[0] = m - (x + y) % m; s[1] = m - (x + s[0]) % m; }
static void spoil(u8 *b)
{
    u32 s[2]; sum(b, s); if (rand() % 6 || memcmp(b, s, 8)) return;             /* only the file system's own blocks, which have a sum */
    if (rot) { const u32 kind = le32(b + 24) & 0xffff; if (kind == 2 || kind == 3 || kind == 11 || kind == 13) { b[rand() % (rand() % 3 ? 4096 : 8)] ^= 1 << rand() % 8; bent++; } return; }      /* nodes of trees, object maps, volumes. Not a superblock of the container: in place of a damaged one an older one counts, with the files of that time */
    for (int i = 1 + rand() % 3; i--;) { const u32 at = 8 + (rand() % 3 ? rand() % 300 : rand() % 4088); b[at] = rand() % 4 ? rand() : rand() % 2 ? 0xff : 0; }
    sum(b, s); memcpy(b, s, 8);
}
static int pull(void *c, u64 byte, void *to, u64 n)
{
    (void)c; if (byte % BLOCK || n % BLOCK || (u64)to % BLOCK || pread(fd, to, n, byte) != (ssize_t)n) return 1;
    if ((u8 *)to < (u8 *)a || (u8 *)to >= (u8 *)(a + 1)) pieces++;            /* a file's own contents */
    if (table && harm) { if (rand() % 2) for (int i = 1 + rand() % 4; i--;) ((u8 *)to)[rand() % 2 ? 512 + rand() % 92 : rand() % 4096] = rand(); } else if (!table && (harm || rot) && n == BLOCK) spoil(to);
    return 0;
}
static u8 block[BLOCK] __attribute__((aligned(4096)));
static u64 part(const u8 *type, u32 i) { const struct disk d = { pull, 0 }; table = 1; const u64 at = gpt_find(d, type, i, block); table = 0; return at; }
static int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/* A wrong bit in a block of the file system's own: the answer has to be that it is damaged, and nothing else */
static int hidden(int e) { if (!bent || e == APFS_DAMAGED) return 0; printf("%lu wrong bits, NOT NOTICED: %s\n", bent, names[-e]); return 1; }
static int compare(const char *folder, const char *path)
{
    bent = 0; struct apfs_file f = { 0, 0 }; void *b = 0; int e = apfs_find(a, path, &f), wrong = 0; if (hidden(e)) return 1;
    if (e) { printf("%s: %s\n", path, names[-e]); return 0; }
    if (f.size > 1ul << 26 || posix_memalign(&b, 4096, f.size + 8192)) { printf("%s: DIFFERENT: %lu bytes\n", path, f.size); return 1; }
    char p[2048]; snprintf(p, sizeof p, "%s/%s", folder, path); const int w = open(p, O_RDONLY); struct stat s; if (w < 0 || fstat(w, &s)) { printf("%s: is not in the folder\n", path); return 1; }
    u8 *const want = malloc(s.st_size + 1); if (read(w, want, s.st_size) != s.st_size) return 1;
    close(w); const u64 room = (f.size + BLOCK - 1) / BLOCK * BLOCK; memset(b, 0xa5, f.size + 8192); pieces = 0; e = apfs_read(a, &f, 0, b, f.size); const u64 many = pieces; if (hidden(e)) return 1;
    if (!e) {
        wrong = (u64)s.st_size != f.size || memcmp(want, b, f.size); for (u64 i = room; i < f.size + 8192; i++) wrong |= ((u8 *)b)[i] != 0xa5;
        for (int i = 0; i < 40 && !wrong && !harm && !rot && f.size; i++) {     /* parts of it, some up to its end */
            const u64 from = rand() % room / BLOCK * BLOCK, left = f.size - from, n = i % 4 ? 1 + rand() % left : left, whole = (n + BLOCK - 1) / BLOCK * BLOCK; memset(b, 0xa5, whole + BLOCK);
            if ((e = apfs_read(a, &f, from, b, n))) break;
            wrong = memcmp(want + from, b, n) != 0; for (u64 k = whole; k < whole + BLOCK; k++) wrong |= ((u8 *)b)[k] != 0xa5;
        }
        if (!harm && !rot) wrong |= apfs_read(a, &f, room + BLOCK, b, 1) != APFS_NOT_FOUND || apfs_read(a, &f, 0, b, f.size + 1) != APFS_NOT_FOUND || apfs_read(a, &f, 1, b, 1) != APFS_UNKNOWN;
    }
    if (e) printf("%s: %s\n", path, names[-e]); else printf("%s: %s, %lu bytes, %lu pieces\n", path, wrong ? "DIFFERENT" : "right", f.size, many);
    free(want); free(b); return wrong;
}
int main(int argc, char **argv)
{
    if (argc < 3 || (fd = open(argv[2], O_RDONLY)) < 0) return 2;
    const char *const h = getenv("HARM"), *const r = getenv("ROT"); harm = h != 0; rot = r != 0; srand(h ? atoi(h) : r ? atoi(r) : 1);
    const u64 size = (sizeof *a + 0xffff) & ~0xffffull; u8 *const m = mmap(0, size + 0x20000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); if (m == MAP_FAILED || mprotect(m + size, 0x20000, PROT_NONE)) return 2;
    a = (struct apfs *)(m + size - sizeof *a); if ((u64)a % 4096) return 2;     /* its last block ends where nothing may be read */
    if (!strcmp(argv[1], "kind")) { static const char *const says[] = { "none", "whole", "damaged", "large", "unread" }; puts(says[gpt_look((struct disk){ pull, 0 }, block)]); return 0; }
    if (!strcmp(argv[1], "parts")) {
        static const struct { const char *name; const u8 *type; } kinds[] = { { "efi", gpt_efi }, { "isc", gpt_isc }, { "image", gpt_recovery }, { "apfs", gpt_apfs } };
        for (int i = 0; i < 4; i++) { printf("%s", kinds[i].name); u64 at; for (u32 k = 0; (at = part(kinds[i].type, k)); k++) { printf(" %lu", at); if (!k) printf("+%lu", gpt_bytes); } puts(""); }
        return 0;
    }
    if (argc < 5) return 2;
    const struct disk d = { pull, 0 }; const char *const volume = strcmp(argv[3], "-") ? argv[3] : 0; const int look = !strcmp(argv[1], "look"); u8 group[16]; int e = APFS_NO_VOLUME, n = -1; u64 start;
    const int all = harm; harm = 0;                                             /* the partition table as it is */
    u64 starts[16]; u32 count = 0; while (count < 16 && (start = part(gpt_apfs, count))) starts[count++] = start;
    harm = all;
    if (look && strcmp(argv[5], "-")) { u32 k = 0; for (const char *c = argv[5]; *c && k < 32; c++) if (*c != '-') { const int v = hex(*c); if (v < 0) return 2; group[k / 2] = k & 1 ? group[k / 2] | v : v << 4; k++; } }
    for (u32 i = 0; i < count && e; i++) { n = i; bent = 0; if (!(e = apfs_open(a, d, starts[i]))) e = look ? apfs_look(a, volume, atoi(argv[4]), strcmp(argv[5], "-") ? group : 0) : apfs_mount(a, volume, 0); if (hidden(e)) return 1; if (e && e != APFS_NO_VOLUME && e != APFS_NONE) break; }
    if (e) { printf("%s\n", names[-e]); return 0; }
    if (look) { printf("partition %d, %s%s\n", n, apfs_sealed(a) ? "sealed" : "not sealed", apfs_locked(a) ? ", locked" : ""); return 0; }
    int wrong = 0; for (int i = 5; i < argc; i++) wrong |= compare(argv[4], argv[i]);
    return wrong;
}
