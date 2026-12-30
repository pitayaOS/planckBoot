/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * partition-test, for partition.py and pack-test.py:
 *   cases <image of a drive>      what partition.c makes of it, once for each line on its input; a line is words that hold for this one alone:
 *       <byte>:<hex>  other bytes on the drive    bad:<byte>  a block that never reads    once:<n>  the n-th read fails, or    dead:<n>  this and all after it    serial:<of the board>    to:<file>  the 16 MiB as partition_read() gives them
 *     Its answer: the error, or 0; whose; store; start; blocks that do not read: all, settings, iBoot; reads; blocks of the memory that are neither what is on the drive nor ff in place of one that does not read; what partition_settings() and partition_iboot() say, and the approval that macOS is told then
 *   edges <image of a drive>      reads at the ends of the store
 *   move <anything>                partition_move() to seven places: how many are right
 *   owner <serial number>         the drive's number: drive <20 letters>
 *   words                         what a person is told of each error
 *   tree <Apple's tree> <tree to write> chip|partition <serial number of the board> [image of a drive]       it answers the place in the memory, and what is wrong */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../partition.h"
#include "../settings.h"
static u8 *drive, *memory; static size_t size; static u64 bad[256]; static int bads; static long reads, once, dead;
static int from_drive(void *c, u64 at, void *to, u64 n)
{
    (void)c; if (at % BLOCK || n % BLOCK || (u64)to % BLOCK) { puts("a read that no drive takes"); exit(1); }
    ++reads; int r = at > size || n > size - at || reads == once || (dead && reads >= dead); for (int i = 0; i < bads; i++) r |= bad[i] >= at && bad[i] < at + n;
    if (r) memset(to, 0x5a, n); else memcpy(to, drive + at, n);                 /* what a read that failed leaves behind is not to be trusted */
    return r;
}
static u8 *file(const char *name, size_t *n, size_t border) { FILE *f = fopen(name, "rb"); void *b; if (!f) exit(2); fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f); if (posix_memalign(&b, border, *n) || fread(b, 1, *n, f) != *n) exit(2); fclose(f); return b; }
static void put(const char *name, const u8 *b, size_t n) { FILE *f = fopen(name, "wb"); if (!f || fwrite(b, 1, n, f) != n) exit(2); fclose(f); }
static void number_of(const char *text, u8 to[32]) { memset(to, 0, 32); memcpy(to, text, strlen(text) < 32 ? strlen(text) : 32); }
static u32 pair(const char *h) { const char *const d = "0123456789abcdef"; return (strchr(d, h[0]) - d) << 4 | (strchr(d, h[1]) - d); }
static int load(struct partition *p, const char *serial)
{
    static u8 block[BLOCK] __attribute__((aligned(4096))); struct disk d = { from_drive, 0 }; u8 s[32], owner[16]; number_of(serial, s);
    int r = partition_owner(s, owner); partition_contents = 0; if (!r) r = partition_find(d, block, p); if (!r) r = partition_load(d, p, owner, memory);
    if (r && partition_contents) { puts("it can be read all the same"); exit(1); }
    return r ? r : partition_drive(p, (const u8 *)"MADE UP 0001        ");
}
static void one(char *line)
{
    static struct { size_t at, n; u8 *was; } back[64]; static struct partition p; char serial[64] = "0123456789abcdef", to[1024] = ""; int backs = 0; bads = 0; reads = once = dead = 0;
    for (char *w = strtok(line, " \n"); w; w = strtok(0, " \n")) {
        char *const v = strchr(w, ':') + 1; v[-1] = 0;
        if (!strcmp(w, "bad")) bad[bads++] = strtoul(v, 0, 0); else if (!strcmp(w, "once")) once = atol(v); else if (!strcmp(w, "dead")) dead = atol(v); else if (!strcmp(w, "serial")) strcpy(serial, v); else if (!strcmp(w, "to")) strcpy(to, v);
        else { const size_t at = strtoul(w, 0, 0), n = strlen(v) / 2; if (at + n > size || backs == 64) exit(2); u8 *const was = malloc(n); memcpy(was, drive + at, n); back[backs].at = at; back[backs].n = n; back[backs++].was = was; for (size_t i = 0; i < n; i++) drive[at + i] = pair(v + 2 * i); }
    }
    memset(memory, 0xa5, PARTITION_SIZE); const int r = load(&p, serial); const long all = reads; u32 other = 0;
    printf("%d %s ", r, p.named ? "named" : "nobody"); for (int i = 0; i < 16; i++) printf("%02x", p.store[i]);
    printf(" %lu %u %u %u %ld ", p.start, p.unread, p.settings, p.firmware, all);
    if (!r) {
        static u8 bank[SETTINGS_BANK], spare[SETTINGS_BANK]; struct stage s; static u8 ff[BLOCK]; memset(ff, 0xff, sizeof ff);
        const int b = partition_settings(&p, bank, spare, &s), whole = partition_iboot(spare); u8 hash[48]; u32 number; const int no = iboot_approval(partition_read, spare, hash, &number);
        for (u32 i = 0; i < PARTITION_SIZE; i += BLOCK) { int unread = 0; for (int k = 0; k < bads; k++) unread |= bad[k] == p.start + i; other += memcmp(memory + i, unread ? ff : drive + p.start + i, BLOCK) != 0; }
        printf("%u %d %s %u %d ", other, b, b ? "-" : s.fresh ? "fresh" : "kept", b ? 0 : s.generation, whole); if (no) puts("none"); else { printf("%u:", number); for (int i = 0; i < 48; i++) printf("%02x", hash[i]); puts(""); }
        if (to[0]) { u8 *const c = malloc(PARTITION_SIZE); for (u32 at = 0, n = 1; at < PARTITION_SIZE; at += n, n = n * 7 % 65521) { if (n > PARTITION_SIZE - at) n = PARTITION_SIZE - at; if (partition_read(at, c + at, n)) exit(1); } put(to, c, PARTITION_SIZE); free(c); }
    } else puts("- - - - - -");
    while (backs--) { memcpy(drive + back[backs].at, back[backs].was, back[backs].n); free(back[backs].was); }
}
int main(int argc, char **argv)
{
    void *m; if (argc < 2 || posix_memalign(&m, 4096, PARTITION_SIZE)) return 2;
    memory = m;
    if (!strcmp(argv[1], "words")) { for (int e = -1; e >= PARTITION_LAST; e--) { const char *advice, *why = partition_error(e, &advice); printf("%d|%s|%s\n", e, why, advice); } return 0; }
    if (argc < 3) return 2;
    if (!strcmp(argv[1], "owner")) { u8 s[32], o[16]; number_of(argv[2], s); printf("%d ", partition_owner(s, o)); for (int i = 0; i < 16; i++) printf("%02x", o[i]); puts(""); return 0; }
    if (!strcmp(argv[1], "drive")) { struct partition p; memset(&p, 0xee, sizeof p); printf("%d ", partition_drive(&p, (const u8 *)argv[2])); printf("%s|", (const char *)p.drive); for (int i = strlen((const char *)p.drive); i < 40; i++) if (p.drive[i]) puts("no zeros behind it"); puts(""); return 0; }
    if (!strcmp(argv[1], "cases")) { static char line[200000]; drive = file(argv[2], &size, 4096); while (fgets(line, sizeof line, stdin)) one(line); free(drive); free(memory); return 0; }
    if (!strcmp(argv[1], "move")) {                                             /* to places before and behind it, and into it from both sides */
        static u8 big[3 * PARTITION_SIZE] __attribute__((aligned(4096))); const u32 middle = PARTITION_SIZE, to[] = { 0, 4096, middle - 4096, middle, middle + 4096, 2 * PARTITION_SIZE - 4096, 2 * PARTITION_SIZE }; int right = 0;
        for (u32 k = 0; k < sizeof to / sizeof *to; k++) { for (u32 i = 0; i < PARTITION_SIZE; i += 4) { const u32 v = i * 2654435761u + k; memcpy(big + middle + i, &v, 4); } partition_contents = big + middle; partition_move(big + to[k]); int same = partition_contents == big + to[k]; for (u32 i = 0; same && i < PARTITION_SIZE; i += 4) { const u32 v = i * 2654435761u + k; same = !memcmp(big + to[k] + i, &v, 4); } right += same; }
        printf("%d\n", right); return 0;
    }
    if (!strcmp(argv[1], "edges")) {
        struct partition p; u8 *const b = malloc(16); if (!partition_read(0, b, 1)) puts("it reads before it is loaded");
        drive = file(argv[2], &size, 4096); if (load(&p, "0123456789abcdef")) return 2;
        printf("%d %d %d %d %d %d ", partition_read(0xfffff0, b, 16), partition_read(0xfffff1, b, 16), partition_read(0x1000000, b, 0), partition_read(0x1000001, b, 0), partition_read(~0u, b, 16), partition_read(8, b, ~0u - 4));
        (void)partition_read(0xffdffe, b, 4); printf("%02x%02x%02x%02x\n", b[0], b[1], b[2], b[3]); return 0;
    }
    if (!strcmp(argv[1], "tree") && argc > 5) {
        struct partition p; size_t n; u8 s[32], owner[16]; u8 *const tree = file(argv[2], &n, 16); const int from = !strcmp(argv[4], "partition"); const char *why = ""; number_of(argv[5], s); (void)partition_owner(s, owner);
        if (from) { drive = file(argv[6], &size, 4096); const int r = load(&p, argv[5]); if (r) { printf("%d\n", r); return 0; } }
        u8 *const end = partition_tree(tree, tree + n, from ? &p : 0, owner, &why); if (!end) { printf("- %s\n", why); return 0; }
        for (u8 *q = end; q < tree + n; q++) if (*q) { puts("something is left behind its end"); return 0; }
        put(argv[3], tree, end - tree); printf("%lu\n", (u64)partition_contents); return 0;
    }
    return 2;
}
