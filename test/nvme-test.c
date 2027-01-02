/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * nvme-test <9|12>, for hibernate.py: nvme.c with a made-up drive behind its registers, with blocks of 1 << that many bytes. The drive works whenever the loader asks for the time, as it does while it waits. It notes each command; what may be written, and in which order, is looked at here. "fine", or what was wrong */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../hibernate.h"
#include "../nvme.h"
enum { BLOCKS = 512, IMAGE = 40 * BLOCK };                                      /* blocks of 4096 */
static _Alignas(4096) u8 registers[0x2000], memory[NVME_MEMORY], drive[BLOCKS * BLOCK], buffer[600 * 4096]; static u8 before[sizeof drive];
static struct { u64 commands, answers; u32 head, tail, phase; } q[2]; static u32 shift, status_of[8]; static char said[4096]; static u64 now;
#define REG(r) (*(volatile u32 *)(registers + (r)))
static __attribute__((noreturn)) void bad(const char *what, long at) { printf("%s %ld (%s)\n", what, at, said); exit(0); }
static u64 long_at(u32 r) { return REG(r) | (u64)REG(r + 4) << 32; }
static u32 work(u32 which, const u32 *c)
{
    const u32 op = c[0] & 0xff; u8 *const to = (u8 *)(c[6] | (u64)c[7] << 32); const u64 second = c[8] | (u64)c[9] << 32; const u64 first = c[10] | (u64)c[11] << 32; const u32 bytes = ((c[12] & 0xffff) + 1) << shift;
    const size_t n = strlen(said); snprintf(said + n, sizeof said - n, "%c%x ", which ? 'i' : 'a', op);
    if (!which) {
        if (op == 6 && c[10] == 1) { memset(to, 0, BLOCK); memcpy(to + 4, "MADE UP 1           ", 20); to[77] = 3; return 0; }
        if (op == 6) { memset(to, 0, BLOCK); const u64 size = (u64)sizeof drive >> shift; memcpy(to, &size, 8); to[26] = 1; to[128 + 4 + 2] = shift; return 0; }
        if (op == 5) { q[1].answers = (u64)to; q[1].phase = 1; return 0; }
        if (op == 1) { q[1].commands = (u64)to; return 0; }
        return 1;
    }
    if (op < 8 && status_of[op]) return status_of[op];
    if (c[1] != 1) bad("another name space:", c[1]);
    if (op == 0) return 0;
    if (op > 2 || (first << shift) + bytes > sizeof drive) return 0x80;
    for (u32 done = 0, page = 0; done < bytes; done += BLOCK, page++) {
        u8 *const at = !page ? to : bytes <= 2 * BLOCK ? (u8 *)second : (u8 *)((const u64 *)second)[page - 1], *const there = drive + (first << shift) + done; const u32 k = bytes - done < BLOCK ? bytes - done : BLOCK;
        if (op == 2) memcpy(at, there, k); else memcpy(there, at, k);
    }
    return 0;
}
static u64 time_(void)
{
    if ((REG(0x14) & 1) && !(REG(0x1c) & 1)) { memset(q, 0, sizeof q); q[0].commands = long_at(0x28); q[0].answers = long_at(0x30); q[0].phase = 1; REG(0x1000) = REG(0x1008) = 0; REG(0x1c) = 1; }
    if (!(REG(0x14) & 1)) REG(0x1c) = REG(0x1c) & ~1u;
    REG(0x1c) = (REG(0x1c) & ~0xcu) | (REG(0x14) >> 14 & 3 ? 8 : 0);
    for (u32 i = 0; i < 2; i++) while ((REG(0x1c) & 1) && q[i].commands && q[i].head != REG(0x1000 + 8 * i)) {
        const u32 *const c = (const u32 *)(q[i].commands + 64 * q[i].head); const u32 s = work(i, c); volatile u32 *const a = (volatile u32 *)(q[i].answers + 16 * q[i].tail); q[i].head = (q[i].head + 1) % 16;
        a[0] = a[1] = 0; a[2] = q[i].head | i << 16; a[3] = c[0] >> 16 | q[i].phase << 16 | s << 17; if (++q[i].tail == 16) { q[i].tail = 0; q[i].phase ^= 1; }
    }
    return now += 1000;
}
static int same(void) { return !memcmp(before, drive, sizeof drive); }
int main(int argc, char **argv)
{
    shift = argc > 1 ? atoi(argv[1]) : 9; REG(0) = 10 << 24 | 1 << 16 | 63; struct nvme n; int e; static _Alignas(4096) u8 b[2 * BLOCK];
    for (size_t i = 0; i < sizeof drive; i++) drive[i] = (i * 2654435761u) >> 13;
    memcpy(drive + IMAGE + HIBERNATE_SIGNATURE, &(u32){ HIBERNATE_WAITS }, 4); memcpy(before, drive, sizeof drive);
    if ((e = nvme_start(&n, (u64)registers, memory, time_)) || n.blocks << n.shift != sizeof drive || n.shift != shift || memcmp(n.serial, "MADE UP 1 ", 10)) bad("start", e);
    if (strcmp(said, "a6 a6 a5 a1 ")) bad("other commands at the start", 0);
    for (u32 pages = 1; pages <= 300; pages += pages < 10 ? 1 : 97) if ((e = nvme_read(&n, 7 * BLOCK, buffer, pages * BLOCK)) || memcmp(buffer, drive + 7 * BLOCK, pages * BLOCK)) bad("read", pages);
    /* A file begins at a sector of the drive, and that need not be a multiple of 4096 */
    const int in_between = shift == 9 ? 0 : NVME_FORM; if (nvme_read(&n, 7 * BLOCK + 512, buffer, 5 * BLOCK) != in_between || (!in_between && memcmp(buffer, drive + 7 * BLOCK + 512, 5 * BLOCK))) bad("a read from a sector", 0);
    if (nvme_read(&n, 7 * BLOCK + 256, buffer, BLOCK) != NVME_FORM || nvme_read(&n, 7 * BLOCK, buffer + 512, BLOCK) != NVME_FORM || nvme_read(&n, 7 * BLOCK, buffer, 512) != NVME_FORM || nvme_read(&n, sizeof drive - BLOCK + 512, buffer, BLOCK) != NVME_FORM) bad("a read from half a sector, to an odd place, of half a block, or over the end", 0);
    for (const char *p = said; *p; p++) if (p[0] == 'i' && p[1] != '2') bad("a read is something else", p - said);
#define MARKED() (memcpy(b, before + IMAGE, BLOCK), memcpy(b + HIBERNATE_SIGNATURE, &(u32){ HIBERNATE_USED }, 4))
    /* What it must not write */
    said[0] = 0; for (u32 i = 0; i < BLOCK; i++) { MARKED(); b[i] ^= 1; if (nvme_used(&n, IMAGE, b) != NVME_FORM || !same()) bad("written, though another byte differs:", i); said[0] = 0; }
    MARKED(); if (nvme_used(&n, IMAGE + BLOCK, b) != NVME_FORM || nvme_used(&n, IMAGE - BLOCK, b) != NVME_FORM || nvme_used(&n, sizeof drive, b) != NVME_FORM || nvme_used(&n, IMAGE + 512, b) != NVME_FORM || !same()) bad("written elsewhere", 0);
    memcpy(b, before + IMAGE, BLOCK); if (nvme_used(&n, IMAGE, b) != NVME_FORM || !same()) bad("written without the mark", 0);
    memcpy(b + 8, before + IMAGE, BLOCK); memcpy(b + 8 + HIBERNATE_SIGNATURE, &(u32){ HIBERNATE_USED }, 4); if (nvme_used(&n, IMAGE, b + 8) != NVME_FORM || !same()) bad("written from an odd place", 0);
    if (strchr(said, '1')) bad("a write command", 0);
    /* The drive fails */
    MARKED(); status_of[2] = 0x281; if (nvme_used(&n, IMAGE, b) != NVME_FAILED || !same()) bad("the read fails", 0);
    status_of[2] = 0; status_of[1] = 0x286; if (nvme_used(&n, IMAGE, b) != NVME_FAILED || !same() || n.status != 0x286) bad("the write fails", n.status);
    status_of[1] = 0; status_of[0] = 6; if (nvme_used(&n, IMAGE, b) != NVME_FAILED) bad("the flush fails", 0);
    /* The write */
    memcpy(drive, before, sizeof drive); status_of[0] = 0; said[0] = 0; MARKED(); if ((e = nvme_used(&n, IMAGE, b)) || strcmp(said, "i2 i1 i0 ")) bad("the write", e);
    memcpy(before + IMAGE + HIBERNATE_SIGNATURE, &(u32){ HIBERNATE_USED }, 4); if (!same()) bad("the drive is not as it should be", 0);
    /* Again, as after a try whose flush has failed: only the flush, never a second write */
    said[0] = 0; if ((e = nvme_used(&n, IMAGE, b)) || !same() || strcmp(said, "i2 i0 ")) bad("twice", e);
    said[0] = 0; if ((e = nvme_stop(&n)) || said[0]) bad("stop", e);
    puts("fine"); return 0;
}
