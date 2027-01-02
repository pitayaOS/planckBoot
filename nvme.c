/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * nvme.c: reads from an NVMe drive, for the loader: one command at a time, no interrupts. It writes in one place only, nvme_used(). Registers and commands: the NVM Express Base
 * Specification. For a processor with the MMU off: then no cache is between it and the drive, and only the order of accesses needs care. */
#include "nvme.h"
#include "hibernate.h"

enum { CAP = 0, CC = 0x14, CSTS = 0x1c, AQA = 0x24, ASQ = 0x28, ACQ = 0x30, DOORBELLS = 0x1000 };
enum { ENTRIES = 16, LIST = BLOCK / 8, LIMIT = 10000000 };                      /* of a queue; pages in a list; microseconds for a command */
enum { ADMIN = 0, READS = 1 };                                                  /* the memory: two command queues, two of answers, the list, the drive's word on itself (two pages) */
#if defined(__aarch64__)
#define BARRIER() __asm__ volatile("dsb sy" ::: "memory")
#else
#define BARRIER() __sync_synchronize()
#endif

static u32 get(struct nvme *n, u32 r) { const u32 v = *(volatile u32 *)(unsigned long)(n->registers + r); BARRIER(); return v; }
static void put(struct nvme *n, u32 r, u32 v) { BARRIER(); *(volatile u32 *)(unsigned long)(n->registers + r) = v; BARRIER(); }

static int ready(struct nvme *n, u32 mask, u32 want, u64 limit)
{
    for (const u64 t = n->microseconds();;) {
        const u32 s = get(n, CSTS); if (s == 0xffffffff) return NVME_ABSENT;
        if ((s & mask) == want) return NVME_OK;
        if (n->microseconds() - t > limit) return NVME_SLOW;
    }
}

static int command(struct nvme *n, u32 q, const u32 *c)
{
    volatile u32 *to = (volatile u32 *)(n->memory + q * BLOCK + n->tail[q] * 64), *answer = (volatile u32 *)(n->memory + (2 + q) * BLOCK + n->head[q] * 16);
    const u32 id = ++n->id & 0xffff;
    to[0] = c[0] | id << 16; for (u32 i = 1; i < 16; i++) to[i] = c[i];
    n->tail[q] = (n->tail[q] + 1) % ENTRIES; put(n, DOORBELLS + 2 * q * n->stride, n->tail[q]);
    for (const u64 t = n->microseconds(); ((answer[3] >> 16) & 1) != n->phase[q];) if (n->microseconds() - t > LIMIT) return get(n, CSTS) == 0xffffffff ? NVME_ABSENT : NVME_SLOW;
    BARRIER();
    const u32 last = answer[3];
    if (++n->head[q] == ENTRIES) { n->head[q] = 0; n->phase[q] ^= 1; }
    put(n, DOORBELLS + (2 * q + 1) * n->stride, n->head[q]);
    if ((last & 0xffff) != id || last >> 17) { n->status = last >> 17; return NVME_FAILED; }
    return NVME_OK;
}

int nvme_start(struct nvme *n, u64 registers, void *memory, u64 (*microseconds)(void))
{
    *n = (struct nvme){ .registers = registers, .memory = memory, .microseconds = microseconds, .phase = { 1, 1 } };
    const u32 low = get(n, CAP), high = get(n, CAP + 4); int e;
    if (low == 0xffffffff) return NVME_ABSENT;
    const u64 limit = ((low >> 24) + 1) * 500000ull; const u64 m = (u64)(unsigned long)memory; u8 *about = n->memory + 5 * BLOCK;
    n->stride = 4u << (high & 15);
    if ((low & 0xffff) + 1 < ENTRIES || (high >> 16 & 15) != 0) return NVME_FORM;                      /* queues too short, or pages of 4096 bytes not taken */
    if (get(n, CC) & 1) { put(n, CC, get(n, CC) & ~1u); }
    if ((e = ready(n, 1, 0, limit))) return e;
    for (u32 i = 0; i < NVME_MEMORY / 8; i++) ((volatile u64 *)memory)[i] = 0;
    put(n, AQA, (ENTRIES - 1) << 16 | (ENTRIES - 1));
    put(n, ASQ, (u32)m); put(n, ASQ + 4, m >> 32); put(n, ACQ, (u32)(m + 2 * BLOCK)); put(n, ACQ + 4, (m + 2 * BLOCK) >> 32);
    put(n, CC, 4 << 20 | 6 << 16 | 1);                                                                /* answers of 16 bytes, commands of 64, pages of 4096 */
    if ((e = ready(n, 3, 1, limit))) return e == NVME_SLOW && (get(n, CSTS) & 2) ? NVME_FAILED : e;
    const u64 a = (u64)(unsigned long)about;
    if ((e = command(n, ADMIN, (u32[16]){ 6, 0, 0, 0, 0, 0, (u32)a, a >> 32, 0, 0, 1 }))) return e;          /* Identify: the controller */
    n->largest = about[77] && about[77] < 9 ? BLOCK << about[77] : LIST * BLOCK; if (n->largest > LIST * BLOCK) n->largest = LIST * BLOCK;
    for (int i = 0; i < 20; i++) n->serial[i] = about[4 + i];
    if ((e = command(n, ADMIN, (u32[16]){ 6, 1, 0, 0, 0, 0, (u32)a, a >> 32, 0, 0, 0 }))) return e;          /* Identify: name space 1 */
    const u32 form = le32(about + 128 + 4 * (about[26] & 15));
    n->blocks = le64(about); n->shift = form >> 16 & 0xff;
    if (!n->blocks || n->shift < 9 || n->shift > 12 || (form & 0xffff)) return NVME_FORM;                      /* no data beside the blocks */
    const u64 answers = m + 3 * BLOCK, commands = m + BLOCK;
    if ((e = command(n, ADMIN, (u32[16]){ 5, 0, 0, 0, 0, 0, (u32)answers, answers >> 32, 0, 0, (ENTRIES - 1) << 16 | READS, 1 }))) return e;
    return command(n, ADMIN, (u32[16]){ 1, 0, 0, 0, 0, 0, (u32)commands, commands >> 32, 0, 0, (ENTRIES - 1) << 16 | READS, READS << 16 | 1 });
}

int nvme_read(void *nvme, u64 byte, void *to, u64 bytes)
{
    struct nvme *n = nvme; u64 at = (u64)(unsigned long)to; volatile u64 *list = (volatile u64 *)(n->memory + 4 * BLOCK);
    if ((bytes | at) % BLOCK || byte & ((1ul << n->shift) - 1) || byte + bytes < byte || byte + bytes > n->blocks << n->shift) return NVME_FORM;
    while (bytes) {
        const u32 size = bytes < n->largest ? bytes : n->largest, pages = size / BLOCK; const u64 first = byte >> n->shift;
        for (u32 i = 1; pages > 2 && i < pages; i++) list[i - 1] = at + i * BLOCK;
        const u64 second = pages > 2 ? (u64)(unsigned long)list : pages == 2 ? at + BLOCK : 0;
        const int e = command(n, READS, (u32[16]){ 2, 1, 0, 0, 0, 0, (u32)at, at >> 32, (u32)second, second >> 32, (u32)first, first >> 32, (size >> n->shift) - 1 });
        if (e) return e;
        at += size; byte += size; bytes -= size;
    }
    return NVME_OK;
}

int nvme_used(void *nvme, u64 byte, const void *from)
{
    struct nvme *n = nvme; const u8 *const b = from; u8 *const old = n->memory + 5 * BLOCK; const u64 at = (u64)(unsigned long)from, first = byte >> n->shift; int e, other = 0;
    if ((at | byte) % BLOCK) return NVME_FORM;
    if ((e = nvme_read(n, byte, old, BLOCK))) return e;
    for (u32 i = 0; i < BLOCK; i++) other |= (i < HIBERNATE_SIGNATURE || i >= HIBERNATE_SIGNATURE + 4) && b[i] != old[i];
    if (other || le32(b + HIBERNATE_SIGNATURE) != HIBERNATE_USED) return NVME_FORM;
    const u32 now = le32(old + HIBERNATE_SIGNATURE); if (now != HIBERNATE_WAITS && now != HIBERNATE_USED) return NVME_FORM;
    if (now == HIBERNATE_WAITS && (e = command(n, READS, (u32[16]){ 1, 1, 0, 0, 0, 0, (u32)at, at >> 32, 0, 0, (u32)first, first >> 32, (BLOCK >> n->shift) - 1 }))) return e;
    return command(n, READS, (u32[16]){ 0, 1 });                                /* Flush: out of the drive's cache. Also if an earlier try has written it already */
}

int nvme_stop(struct nvme *n)
{
    put(n, CC, (get(n, CC) & ~(3u << 14)) | 1 << 14);
    const int e = ready(n, 3 << 2, 2 << 2, LIMIT);
    put(n, CC, get(n, CC) & ~1u);
    const int f = ready(n, 1, 0, LIMIT); return e ? e : f;
}

/* ---- the partition table: UEFI Specification, "GUID Partition Table" ---- */
const u8 gpt_apfs[16] = { 0xef, 0x57, 0x34, 0x7c, 0, 0, 0xaa, 0x11, 0xaa, 0x11, 0, 0x30, 0x65, 0x43, 0xec, 0xac };
const u8 gpt_isc[16] = { 0x61, 0x69, 0x64, 0x69, 0, 0x67, 0xaa, 0x11, 0xaa, 0x11, 0, 0x30, 0x65, 0x43, 0xec, 0xac };
const u8 gpt_recovery[16] = { 0x45, 0x52, 0x49, 0x50, 0x4f, 0x43, 0x45, 0x56, 0x52, 0x59, 0x49, 0x4d, 0x41, 0x47, 0x45, 0x31 };         /* ours: 50495245-434F-5645-5259-494D41474531, Recovery's disk for the memory (recovery.h) */
const u8 gpt_efi[16] = { 0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11, 0xba, 0x4b, 0, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b };

static u32 crc(u32 c, const u8 *b, u32 n) { while (n--) { c ^= *b++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xedb88320 : 0); } return c; }

u64 gpt_bytes;                                                                  /* the size of the partition that gpt_find() has just found */
static int whole;
u64 gpt_find(struct disk disk, const u8 *type, u32 skip, u8 *b)
{
    whole = 0;
    if (disk.read(disk.context, 0, b, BLOCK)) return 0;
    u8 *h = b + 512; const u32 size = le32(h + 12), told = le32(h + 16);        /* drives with blocks of 512 bytes */
    if (le64(h) != 0x5452415020494645ull || size < 92 || size > 512) return 0;
    for (int i = 16; i < 20; i++) h[i] = 0;
    if (~crc(~0u, h, size) != told) return 0;
    const u64 table = le64(h + 72); const u32 count = le32(h + 80), sum = le32(h + 88); u64 found = 0; u32 c = ~0u;
    if (le32(h + 84) != 128 || count > 1024 || count % 4) return 0;
    for (u32 i = 0; i < count; i += 4) {                                        /* 512 bytes at a time, wherever the table begins */
        const u64 at = table * 512 + i * 128;
        if ((i == 0 || at % BLOCK == 0) && disk.read(disk.context, at & ~(u64)(BLOCK - 1), b, BLOCK)) return 0;
        const u8 *row = b + at % BLOCK; c = crc(c, row, 512);
        for (u32 k = 0; k < 4; k++) {
            const u8 *p = row + k * 128; int same = 1; for (int j = 0; j < 16; j++) same &= p[j] == type[j];
            if (same && !skip && !found) gpt_bytes = (le64(p + 40) - le64(p + 32) + 1) * 512;
            if (same && !skip-- && !found) found = le64(p + 32) * 512;
        }
    }
    whole = ~c == sum; return whole && found % BLOCK == 0 ? found : 0;
}

int gpt_look(struct disk disk, u8 *b)
{
    const u64 mark = 0x5452415020494645ull; int promised = 0; if (disk.read(disk.context, 0, b, BLOCK)) return GPT_UNREAD;
    for (int i = 0; i < 4; i++) promised |= b[510] == 0x55 && b[511] == 0xaa && b[446 + 16 * i + 4] == 0xee;       /* the old kind of table, which says that there is one of the new kind */
    if (le64(b + 512) == mark) { (void)gpt_find(disk, gpt_efi, 0, b); return whole ? GPT_WHOLE : GPT_DAMAGED; }
    if (disk.read(disk.context, BLOCK, b, BLOCK)) return GPT_UNREAD;
    return le64(b) == mark ? GPT_LARGE : promised ? GPT_DAMAGED : GPT_NONE;
}
