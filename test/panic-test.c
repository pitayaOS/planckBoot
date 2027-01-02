/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * panic-test, for native.sh and pack-test.py: the log of the last panic (panic.c), in made-up memory that begins with the room for the copy and ends with the memory for the log, so that an access beside them is seen
 *   <case>                       a log as XNU writes it, changed as the case says, and a made-up tree. It says what came of it, and looks at every byte: the copy, what is left of the log, the tree
 *   head <seed>                  a head with other bytes in it, anywhere: whatever comes of it, nothing else may be touched
 *   tree <tree> <tree to write>  a tree that pack.py has made: a log is there, and then the tree with the addresses that a board has */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../panic.h"
#define SIZE 0x80000u
/* As in XNU's osfmk/kern/debug.h, written a second time */
struct __attribute__((packed)) head { u32 magic, crc, version; u64 flags; u32 log, log_len, stackshot, stackshot_len, other, other_len; u64 x86; char os[32], macos[32], session[37]; u64 roots; u32 ext, ext_len, initiator, initiator_len; char target[16], model[32]; };
_Static_assert(sizeof(struct head) == 225 && offsetof(struct head, ext) == 161, "struct head");
static void wrong(const char *what) { printf("WRONG: %s\n", what); exit(1); }
static u32 rest(u32 *x) { *x ^= *x << 13; *x ^= *x >> 17; *x ^= *x << 5; return *x; }
static u32 crc(const u8 *b, u32 n) { u32 c = ~0u; while (n--) { c ^= *b++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xedb88320 : 0); } return ~c; }

/* A node of Apple's tree, and its properties */
static u8 *node(u8 *p, u32 properties, u32 children) { memcpy(p, &properties, 4); memcpy(p + 4, &children, 4); return p + 8; }
static u8 *property(u8 *p, const char *name, const void *v, u32 n) { memset(p, 0, 36); strcpy((char *)p, name); memcpy(p + 32, &n, 4); memset(p + 36, 0, (n + 3) & ~3u); memcpy(p + 36, v, n); return p + 36 + ((n + 3) & ~3u); }
static u8 *find(u8 *t, u32 n, const char *name) { for (u32 i = 0; i + 36 < n; i += 4) if (!strcmp((char *)t + i, name)) return t + i + 36; return 0; }

static u8 *memory, *copy, *region, *before;                                     /* room for the copy, then the log's memory; and all of that as it was */
static void log_there(void)                                                     /* as savePanicInfo and paniclog_flush() leave it: the text behind the head, a stackshot, the other log; the sum over the whole rest */
{
    memory = aligned_alloc(16384, 2 * SIZE); copy = memory; region = memory + SIZE; u32 x = 5; for (u32 i = 0; i < 2 * SIZE / 4; i++) ((u32 *)memory)[i] = rest(&x);
    struct head h = { .magic = 0x46554e4b, .version = 8, .flags = 0x802, .log = 225, .log_len = 4542, .stackshot = 4768, .stackshot_len = 90001, .other = 94769, .other_len = 77, .os = "26.5 (25F71)", .roots = 1, .ext = SIZE - 100, .ext_len = 100 }; memset(h.model, 'x', sizeof h.model); memcpy(region, &h, sizeof h);        /* no zero at the head's end */
}
static void summed(void) { const u32 c = crc(region + 8, SIZE - 8); memcpy(region + 4, &c, 4); }

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    const char *const c = argv[1]; u8 *t, own[1024], *pram; u32 n; u64 real = 0; const char *const place = "PitayaPanicLog"; log_there(); struct head *const h = (struct head *)region;
    const int is_tree = !strcmp(c, "tree") && argc == 4, is_head = !strcmp(c, "head") && argc == 3;
#define CASE(name) (!strcmp(c, name))
    if (is_tree) { FILE *f = fopen(argv[2], "rb"); if (!f) return 2; fseek(f, 0, SEEK_END); n = ftell(f); rewind(f); t = malloc(n); if (fread(t, 1, n, f) != n) return 2; fclose(f); }
    else {
        const u32 size = CASE("larger") ? SIZE * 2 : CASE("odd") ? SIZE - 4 : CASE("tiny") ? 224 : CASE("smaller") ? SIZE / 2 : SIZE; const u64 reg[2] = { (u64)region + (CASE("crooked") ? 4 : 0), SIZE }, zero[2] = { 0, 0 }, other[2] = { 7, 8 }; u8 *p = node(own, 1, 2); p = property(p, "name", "device-tree", 12);
        p = node(p, 1 + !CASE("no-size"), 1); p = property(p, "name", "chosen", 7); if (!CASE("no-size")) p = property(p, "embedded-panic-log-size", &size, 4);
        p = node(p, 3 + !CASE("no-place"), 0); p = property(p, "name", CASE("no-map") ? "memory-maq" : "memory-map", 11); p = property(p, "RAMDisk", other, 16); if (!CASE("no-place")) p = property(p, place, zero, CASE("short-place") ? 8 : 16); p = property(p, "TrustCache", other, 16);
        p = node(p, 2, 0); p = property(p, "name", CASE("no-pram") ? "pran" : "pram", 5); p = property(p, "reg", CASE("no-address") ? zero : reg, 16);
        n = p - own; t = malloc(n); memcpy(t, own, n);                          /* exactly so much, so that a read behind it is seen */
    }
    if (is_tree) { u8 *q = t; while ((pram = find(q, t + n - q, "name")) && memcmp(pram, "pram", 5)) q = pram; if (!pram || !(pram = find(pram, t + n - pram, "reg"))) return 2; memcpy(&real, pram, 8); const u64 at = (u64)region; memcpy(pram, &at, 8); }

    if (CASE("zeros")) memset(region, 0, SIZE); else if (CASE("noise")) h->magic ^= 0x5a5a5a5a; else if (CASE("backwards")) h->magic = __builtin_bswap32(h->magic); else if (CASE("console")) h->magic = 'SHMC'; else if (CASE("profile")) h->magic = 'BTRC';
    else if (CASE("version-0")) h->version = 0; else if (CASE("version-7")) h->version = 7; else if (CASE("version-9")) h->version = 9;
    else if (CASE("no-text")) h->log_len = 0; else if (CASE("text-in-head")) h->log = 224; else if (CASE("text-too-long")) h->log_len = SIZE - 224; else if (CASE("text-to-the-end")) h->log_len = SIZE - 225; else if (CASE("text-begins-outside")) h->log = SIZE + 1; else if (CASE("text-wraps")) h->log_len = -225u;
    else if (CASE("stackshot-too-long")) h->stackshot_len = SIZE - 4767; else if (CASE("other-too-long")) h->other_len = ~0u; else if (CASE("other-from-the-head")) h->other = 0; else if (CASE("ext-too-long")) h->ext_len = 101; else if (CASE("initiator-outside")) h->initiator = ~0u, h->initiator_len = 1; else if (CASE("only-text")) h->stackshot = h->stackshot_len = h->other = h->other_len = h->ext = h->ext_len = 0;
    else if (is_head) { u32 x = atoi(argv[2]) * 2654435761u + 1; for (u32 i = 1 + rest(&x) % 12; i--;) { const u32 at = 4 + rest(&x) % (sizeof *h - 4); region[at] = rest(&x); } }
    if (CASE("smaller")) { h->ext = h->ext_len = 0; const u32 s = crc(region + 8, SIZE / 2 - 8); memcpy(region + 4, &s, 4); } else summed();
    if (CASE("sum")) region[4] ^= 1; else if (CASE("text-damaged")) region[1000] ^= 0x10; else if (CASE("last-byte")) region[SIZE - 1] ^= 0x80; else if (CASE("no-sum")) h->crc = 0;

    if (CASE("crooked")) memmove(region + 4, region, 4096);                    /* a good log at a place that no 64-bit read may have with the MMU off */
    before = malloc(2 * SIZE); memcpy(before, memory, 2 * SIZE); u8 *const tree = malloc(n); memcpy(tree, t, n); const u32 size = CASE("smaller") ? SIZE / 2 : SIZE;
    u8 *const to = CASE("over-the-log") ? region - SIZE / 2 : CASE("in-the-log") ? region + 4096 : copy; struct panic p = { 0, 0 }; int r = panic_log(t, t + n - (CASE("cut") ? 4 : 0), to, CASE("little-room") ? SIZE - 8 : SIZE, &p); u8 *const where = find(t, n, place);
    if (r <= 0) { if (memcmp(memory, before, 2 * SIZE)) wrong("the memory was changed"); if (memcmp(t, tree, n)) wrong("the tree was changed"); }
    else {
        const u64 told[2] = { (u64)to, size }; u8 *const old = before + SIZE; static const u8 none[225];
        if (r == PANIC_DAMAGED) { u64 flags; memcpy(&flags, old + 12, 8); flags |= 0x8000; memcpy(old + 12, &flags, 8); }      /* EMBEDDED_PANIC_HEADER_FLAG_INCOHERENT_PANICLOG */
        if (memcmp(copy, old, size) || memcmp(copy + size, before + size, SIZE - size)) wrong("the copy is not the log, or longer");
        if (memcmp(region, none, 225)) wrong("the log's head is still there"); if (memcmp(region + 225, old + 225, SIZE - 225)) wrong("more than the head was cleared");
        if (memcmp(where, told, 16)) wrong("the tree does not say where it is"); memcpy(find(tree, n, place), told, 16); if (memcmp(t, tree, n)) wrong("something else in the tree was changed");
        const struct head *const k = (const struct head *)copy; if (p.size != size || p.text != k->log_len) wrong("another size, or another length of the text");
        const u32 parts[5][2] = { { k->log, k->log_len }, { k->stackshot, k->stackshot_len }, { k->other, k->other_len }, { k->ext, k->ext_len }, { k->initiator, k->initiator_len } }; for (int i = 0; i < 5; i++) if ((u64)parts[i][0] + parts[i][1] > size) wrong("a part of the log is not in the log");
        memset(where, 0, 16); if (CASE("twice")) { memcpy(before, memory, 2 * SIZE); r = panic_log(t, t + n, to, SIZE, &p); memset(find(tree, n, place), 0, 16); if (memcmp(memory, before, 2 * SIZE) || memcmp(t, tree, n)) wrong("the second time changed something"); }
    }
    if (is_tree) { FILE *f = fopen(argv[3], "wb"); if (!f) return 2; const u64 told[2] = { real - SIZE, size }; if (r > 0) memcpy(where, told, 16); memcpy(pram, &real, 8); fwrite(t, 1, n, f); fclose(f); }
    puts(is_head ? "fine" : r == PANIC_NONE ? "none" : r == PANIC_KEPT ? "kept" : r == PANIC_DAMAGED ? "kept, damaged" : r == PANIC_STRANGE ? "strange" : r == PANIC_ROOM ? "no room" : "WRONG"); free(before); free(memory); free(tree); free(t); return 0;
}
