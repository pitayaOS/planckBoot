/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * page-test, for native.sh: password_page() of one.c as it is (PAGE_PARTS), with a made-up drive: when the volume for FileVault's page is loaded, where it lies then, and what the tree says of it */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../apfs.h"
#include "../fat.h"
#include "../nvme.h"
#include "../recovery.h"
#include "../handoff.c"
#define MB 0x100000ul
#define SCRATCH_ROOM 0x20000ul
static u8 scratch_[SCRATCH_ROOM * 2] __attribute__((aligned(4096))), *second, *memory; enum { SIZE = 12 * MB };
#define SECOND_AT ((u64)second)
#define SCRATCH_AT ((u64)memory + SIZE)
struct scratch { struct apfs apfs; u8 queues[8 * BLOCK]; };
static struct { struct scratch *s; u32 lost; } my;
static char said[4096]; static void puts_(const char *s) { strcat(said, s); } static void hex(const char *n, u64 v) { char t[24]; snprintf(t, sizeof t, "%lx", v); puts_(n); puts_(t); }
static u64 clock_us(void) { static u64 t; return t += 1000; }
const u8 gpt_efi[16] = { 1 }, gpt_apfs[16] = { 2 }; u64 gpt_bytes; static struct { int locked, other, containers, file, shift, loses; u8 *bytes; } is; static int asked, looked; static const char *folder; static char names[256];     /* other: the first container has another macOS's volume; file: its length, or an error of fat.h */
u64 gpt_find(struct disk d, const u8 *type, u32 skip, u8 *b) { (void)d; (void)b; gpt_bytes = 512 * MB; return type == gpt_efi ? MB : (int)skip < is.containers ? (skip + 2) * MB : 0; }
int apfs_open(struct apfs *a, struct disk d, u64 start) { (void)d; a->start = start; return is.other && start == 2 * MB ? APFS_NONE : 0; }
int apfs_look(struct apfs *a, const char *v, u32 role, const u8 *group) { looked++; if (v || role != APFS_DATA || group[0] != 7) { puts("WRONG: another volume is looked for"); exit(1); } return a->start == (u64)(is.containers + 1) * MB ? 0 : APFS_NO_VOLUME; }
int apfs_locked(const struct apfs *a) { (void)a; return is.locked; }
int boot_group(const char *setting, char *text, u8 group[16]) { (void)text; memset(group, 0, 16); group[0] = 7; return strcmp(setting, "named") ? -1 : 0; }
int fat_large(struct disk d, u64 start, u64 size, const char *name, u8 *to, u32 room, u8 *b, u32 *shift)
{
    (void)d; (void)b; asked++; strcat(names, name); strcat(names, " "); const char *const slash = strchr(name, '/'), *const last = slash ? slash + 1 : name; if (start != MB || size != 512 * MB || strcmp(last, "PASSWORDIMG")) { puts("WRONG: another file is asked for"); exit(1); }
    if (slash && (!folder || strncmp(name, folder, slash - name) || strlen(folder) != (size_t)(slash - name))) return FAT_NO_FILE;       /* folder: the one that is there */
    if (is.loses) my.lost = 1;
    if (is.file > 0 && (u32)is.file > room) return FAT_TOO_LONG;
    *shift = is.shift; if (is.file > 0) memcpy(to + is.shift, is.bytes, is.file); return is.file;
}
#include PAGE_PARTS
static u8 *put_(u8 *p, const char *name, const void *v, u32 n) { memset(p, 0, 36 + ((n + 3) & ~3u)); strcpy((char *)p, name); memcpy(p + 32, &n, 4); if (v) memcpy(p + 36, v, n); return p + 36 + ((n + 3) & ~3u); }
static u8 *node_(u8 *p, u32 props, u32 kids) { memcpy(p, &props, 4); memcpy(p + 4, &kids, 4); return p + 8; }
static u8 tree[4096] __attribute__((aligned(16)));
static const char *set;      /* the image's own set, 16 bytes; 0: the tree does not say */
static u8 *plant(int room) { u8 *p = node_(tree, 1, 1); p = put_(p, "name", "device-tree", 12); p = node_(p, 1 + (set != 0), 1); p = put_(p, "name", "chosen", 7); if (set) p = put_(p, "pitaya-set", set, 16); p = node_(p, 2 + room, 0); p = put_(p, "name", "memory-map", 11); if (room) p = put_(p, "PitayaPage", 0, 16); return put_(p, "TrustCache", "behind it: right", 16); }
static int bad; static void check(const char *what, int right) { if (!right) { bad = 1; printf("WRONG: %s | %s\n", what, said); } }
/* 1: loaded, and the tree tells of it; 0: not, and the tree has no word of it */
static int run(const char *volume, u64 *top)
{
    said[0] = 0; asked = looked = 0; my.lost = 0; memset(memory, 0x55, SIZE + MB); u8 *const end = plant(1), *const e = password_page((struct disk){ 0, 0 }, tree, end, volume, top);
    u8 *const chosen = child(tree, e, "chosen"), *const map = child(chosen, e, "memory-map"), *const told = value(map, "PitayaPage", 16), *const behind = value(map, "TrustCache", 16);
    check("what lies behind it in the tree", node_end(tree, e, 0) == e && behind && !memcmp(behind, "behind it: right", 16)); check("a read that failed here ends no start", !my.lost); check("the tree is as long as it says", e == (told ? end : end - 52));
    if (!told) return 0;
    u64 at, bytes; memcpy(&at, told, 8); memcpy(&bytes, told + 8, 8); const u32 real = is.file - MB; check("where it lies", at == (u64)memory + 0x4000 && !(at & 0x3fff) && !(bytes & 0x3fff) && *top == at + bytes && bytes >= real - MB + 1 && !memcmp((void *)at, is.bytes + MB, 1000));
    for (u64 i = at + bytes; i < (u64)memory + SIZE + MB; i += 997) if (*(u8 *)i != 0x55) { check("nothing behind it is written", 0); break; }
    return 1;
}
int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    FILE *f = fopen(argv[1], "rb"); if (!f) return 2; is.bytes = malloc(64 * MB); const int n = fread(is.bytes, 1, 64 * MB, f); fclose(f);
    second = aligned_alloc(4096, 0x8000000 + 4096); memory = aligned_alloc(0x4000, SIZE + MB); my.s = (struct scratch *)scratch_; const u64 from = (u64)memory + 0x4000; u64 top;
    is.containers = 2; is.file = n; top = from; check("Data is not encrypted: nothing is loaded, FIRMWARE is not even asked", !run("named", &top) && !asked && looked == 2 && top == from && !said[0]);
    is.locked = 1; top = from; check("it is: loaded", run("named", &top) == 1 && asked == 1); is.shift = 512; top = from; check("a file that lies askew", run("named", &top) == 1); is.shift = 0;
    is.other = 1; top = from; check("a container that is something else before it", run("named", &top) == 1); is.other = 0; top = from; check("a macOS without a name", !run("", &top) && !asked && top == from && strstr(said, "was not found"));
    is.file = FAT_NO_FILE; top = from; check("no such file", !run("named", &top) && top == from && strstr(said, "is not on FIRMWARE")); is.file = 0x8000001; top = from; check("one that is too large", !run("named", &top) && strstr(said, "is too large"));
    is.file = FAT_READ; is.loses = 1; top = from; check("a drive that does not read", !run("named", &top) && strstr(said, "was not read")); is.loses = 0;
    is.file = n; is.bytes[MB + 12345] ^= 1; top = from; check("a damaged one", !run("named", &top) && top == from && strstr(said, "is damaged")); is.bytes[MB + 12345] ^= 1; is.bytes[0] ^= 1; top = from; check("another file of that name", !run("named", &top) && strstr(said, "is something else")); is.bytes[0] ^= 1;
    top = SCRATCH_AT - MB; check("no room for it", !run("named", &top) && top == SCRATCH_AT - MB); u8 *const e = plant(0); top = from; said[0] = 0; asked = 0; check("a tree that does not know it stays as it is", password_page((struct disk){ 0, 0 }, tree, e, "named", &top) == e && !asked && !said[0]);
    /* the folder of the image's own set, then the top folder; a name that is none is not looked for */
    static const struct { const char *set, *folder, *names; int loaded; } sets[] = { { 0, 0, "PASSWORDIMG ", 1 }, { "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 0, "PASSWORDIMG ", 1 }, { "26C91\0\0\0\0\0\0\0\0\0\0", "26C91", "26C91/PASSWORDIMG ", 1 }, { "26C91\0\0\0\0\0\0\0\0\0\0", 0, "26C91/PASSWORDIMG PASSWORDIMG ", 1 },
        { "25B5062e\0\0\0\0\0\0\0", "25B5062e", "25B5062e/PASSWORDIMG ", 1 }, { "123456789\0\0\0\0\0\0", 0, "PASSWORDIMG ", 1 }, { "a/b\0\0\0\0\0\0\0\0\0\0\0\0", 0, "PASSWORDIMG ", 1 }, { "..\0\0\0\0\0\0\0\0\0\0\0\0\0", 0, "PASSWORDIMG ", 1 } };
    is.file = n; for (u32 i = 0; i < sizeof sets / sizeof *sets; i++) { set = sets[i].set; folder = sets[i].folder; names[0] = 0; top = from; const int r = run("named", &top); check(sets[i].names, r == sets[i].loaded && !strcmp(names, sets[i].names)); }
    set = 0; if (!bad) puts("fine");
    return bad;
}
