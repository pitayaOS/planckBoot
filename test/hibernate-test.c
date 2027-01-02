/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * hibernate-test <image of a drive>, for hibernate.py: a session of macOS on a made-up drive and in a made-up memory of 64 MiB from 1 GiB on, once for each line on its input. A line is words that hold for this one alone:
 *   <byte>:<hex>          other bytes on the drive
 *   where:<boot-image>    needed         other   this start is for something else
 *   read:<n>              the n-th read fails, and all after it
 *   write:none            the drive has no write;   write:fail   it says that it failed;   write:lost   it says that all is well, and nothing is written;   write:half   it writes something else
 *   room:<from>:<to>      in place of the second room, and the first one is gone      low:<begin> high:<end>   of the memory in which the kernel may lie
 *   dump:<file>           the image, the page behind it and the kernel's pieces, as they lie in the end
 * Its answer: ready, none, refused or stays; how often the drive was written; the page of the head; the entry; the mark; the pages to put aside; the counter's difference; |why|, and what this program itself has found wrong, "fine" if nothing:
 * the memory is looked at whole, before the kernel's pieces are laid and after it, and each write to the drive */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "../hibernate.h"
enum { MEMORY = 64 << 20, GUARD = 1 << 20 };
#define BASE 0x40000000ull
static u8 *first, *drive, *memory; static size_t size; static long reads, dead, writes; static char how[8], wrong[200]; static struct hibernate h; static u64 image;
static void bad(const char *what, u64 at) { if (!wrong[0]) snprintf(wrong, sizeof wrong, "%s %lx", what, at); }
static u64 pattern(u64 at) { return at * 0x9e3779b97f4a7c15ull ^ 0x5bd1e995; }
/* The kernel's own pieces lie on the made-up kernel of this start, the image in the rooms: nothing else may ever change */
static void look(int laid)
{
    struct hibernate_room may[13]; int n = 0; for (int i = 0; i < 2; i++) may[n++] = h.room[i];
    may[n++] = (struct hibernate_room){ (u64)h.work - h.away, (u64)h.work - h.away + HIBERNATE_WORK }; for (int i = 0; laid && i < 10; i++) may[n++] = (struct hibernate_room){ h.piece[i].to, h.piece[i].to + h.piece[i].bytes };
    for (u64 at = BASE; at < BASE + MEMORY;) {
        u64 next = BASE + MEMORY; int in = 0;
        for (int i = 0; i < n; i++) { if (at >= may[i].from && at < may[i].to) { at = may[i].to; in = 1; break; } if (may[i].from > at && may[i].from < next && may[i].to > may[i].from) next = may[i].from; }
        for (const u64 *p = (const u64 *)(at + h.away); !in && at < next; at += 8, p++) if (*p != pattern(at)) { bad(laid ? "written in the end:" : "written:", at); return; }
    }
}
static int from_drive(void *c, u64 at, void *to, u64 n)
{
    (void)c; if (at % BLOCK || n % BLOCK || (u64)to % BLOCK || !n) bad("a read that no drive takes:", at);
    if ((dead && ++reads >= dead) || at > size || n > size - at) { memset(to, 0x5a, n < BLOCK ? n : BLOCK); return -1; }
    memcpy(to, drive + at, n); return 0;
}
static int to_drive(void *c, u64 at, const void *from)
{
    const u8 *const b = from; (void)c; look(0); writes++; if (at != image) { bad("a write elsewhere:", at); return -1; }
    if (le32(drive + at + HIBERNATE_SIGNATURE) != HIBERNATE_WAITS || le32(b + HIBERNATE_SIGNATURE) != HIBERNATE_USED) bad("a write without its reason:", at);
    for (u32 i = 0; i < BLOCK; i++) if ((i < 88 || i > 91) && b[i] != drive[at + i]) bad("a write of more than the mark:", at + i);
    if (!strcmp(how, "fail")) return -1;
    if (!strcmp(how, "lost")) return 0;
    memcpy(drive + at, b, BLOCK); if (!strcmp(how, "half")) drive[at + 3000] ^= 1;
    return 0;
}
static u64 counter(void) { return 1000; }
static void one(char *line)
{
    static u8 *keep; char where[80] = "", dump[1000] = ""; int other = 0; if (!keep) { keep = malloc(size); memcpy(keep, first, size); }
    memcpy(drive, keep, size); for (u64 at = BASE; at < BASE + MEMORY; at += 8) *(u64 *)(memory + at - BASE) = pattern(at);
    reads = dead = writes = 0; how[0] = wrong[0] = 0;
    h = (struct hibernate){ .disk = { from_drive, 0 }, .bytes = size, .write = to_drive, .low = 0x40800000, .high = BASE + MEMORY, .away = (u64)memory - BASE, .work = memory + 0x2100000, .counter = counter,
        .room = { { 0x41000000, 0x42000000 }, { 0x42200000, BASE + MEMORY } }, .own = { { 0x40400000, 0x40480000 }, { 0x42000000, 0x42200000 } } };
    for (char *w = strtok(line, " \n"); w; w = strtok(0, " \n")) {
        char *v = strchr(w, ':'); if (v) *v++ = 0; else v = "";
        if (!strcmp(w, "where")) snprintf(where, sizeof where, "%s", v);
        else if (!strcmp(w, "other")) other = 1;
        else if (!strcmp(w, "read")) dead = atol(v);
        else if (!strcmp(w, "write")) { snprintf(how, sizeof how, "%s", v); if (!strcmp(v, "none")) h.write = 0; }
        else if (!strcmp(w, "room")) { h.room[0] = (struct hibernate_room){ 0, 0 }; h.room[1].from = strtoull(v, &v, 0); h.room[1].to = strtoull(v + 1, 0, 0); }
        else if (!strcmp(w, "low")) h.low = strtoull(v, 0, 0);
        else if (!strcmp(w, "high")) h.high = strtoull(v, 0, 0);
        else if (!strcmp(w, "dump")) snprintf(dump, sizeof dump, "%s", v);
        else for (u64 at = strtoull(w, 0, 0); v[0] && v[1]; v += 2, at++) { unsigned b; if (at >= size || sscanf(v, "%2x", &b) != 1) exit(3); drive[at] = b; }
    }
    image = strtoull(where, 0, 16); const int r = hibernate(&h, where, other ? "this start is for something else" : 0); look(0);
    if (r == HIBERNATE_READY) {
        u8 *const at = memory + (u64)h.page * 0x4000 - BASE; const u64 whole = ((h.size + 0x3fff) & ~0x3fffull) + 0x4000; hibernate_lay(&h); look(1);
        if (writes != 1 || le32(drive + image + HIBERNATE_SIGNATURE) != HIBERNATE_USED) bad("ready, but not marked:", image);
        if (dump[0]) { FILE *f = fopen(dump, "wb"); fwrite(at, 1, whole, f); for (int i = 0; i < 10; i++) if (h.piece[i].bytes) fwrite(memory + h.piece[i].to - BASE, 1, h.piece[i].bytes, f); fclose(f); }
    }
    printf("%s %ld %u %lx %d %u %lx |%s| %s\n", (const char *[]){ "ready", "none", "refused", "stays" }[r], writes, h.page, h.entry, h.marked, h.conflicts, r == HIBERNATE_READY ? le64(memory + (u64)h.page * 0x4000 - BASE + 216) : 0, h.why, wrong[0] ? wrong : "fine");
}
int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "word")) { printf("%d\n", hibernate_unwanted((const u8 *)argv[2])); return 0; }
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : 0; if (!f) return 2;
    fseek(f, 0, SEEK_END); size = ftell(f); rewind(f); first = malloc(size); drive = malloc(size); if (fread(first, 1, size, f) != size) return 2;
    fclose(f); u8 *const all = mmap(0, MEMORY + 2 * GUARD, PROT_NONE, MAP_ANON | MAP_PRIVATE, -1, 0); memory = all + GUARD; if (all == MAP_FAILED || mprotect(memory, MEMORY, PROT_READ | PROT_WRITE)) return 2;
    char *line = 0; size_t room = 0; while (getline(&line, &room, stdin) > 0) one(line);
    free(line); free(first); free(drive); return 0;
}
