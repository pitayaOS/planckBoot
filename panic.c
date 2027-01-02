/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * panic.c: see panic.h. MMU and caches are off: the last kernel wrote past its caches, too, so the log is read from the memory, and the copy lies there when the kernel's driver reads it, which has to go past the caches in its turn */
#include "panic.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "handoff.c"                            /* for its functions that walk through Apple's tree */
#pragma GCC diagnostic pop

/* The log's head, struct embedded_panic_header of XNU's osfmk/kern/debug.h: packed, numbers with the lowest byte first. A later version has more behind these fields and never changes one. The sum is a CRC-32 of all that follows it, up to the end of the memory for the log */
enum { MAGIC = 0x46554e4b, VERSION = 8, HEAD = 225 };                           /* "FUNK" */
enum { AT_SUM = 4, AT_VERSION = 8, AT_FLAGS = 12, AT_TEXT = 20, AT_STACKS = 28, AT_OTHER = 36, AT_MORE = 161, AT_CAUSE = 169 };       /* the last five are the log's parts: where each begins, from the head on, and its length, 32 bits each */
enum { INCOHERENT = 0x8000 };                   /* a flag for the reader: the log is not as it was written */

static int sane(const u8 *log, u32 size)
{
    static const u8 parts[] = { AT_TEXT, AT_STACKS, AT_OTHER, AT_MORE, AT_CAUSE };
    for (u32 i = 0; i < sizeof parts; i++) { const u32 at = le32(log + parts[i]), length = le32(log + parts[i] + 4); if (at > size || length > size - at) return 0; }
    return le32(log + AT_VERSION) >= VERSION && le32(log + AT_TEXT) >= HEAD && le32(log + AT_TEXT + 4);
}

/* A log with a wrong sum is worth keeping: a second panic or a reset may have cut it off, or some bits have not outlasted the restart, and the text still says what happened. The head is sane, so nobody reads beside the log; and the flag tells macOS */
static int take(u8 *log, u32 size, u8 *to, u8 *place)
{
    const volatile u64 *const from = (const volatile u64 *)log; volatile u64 *const there = (volatile u64 *)to; u32 sum = ~0u;
    there[0] = from[0]; for (u32 i = 1; i < size / 8; i++) { const u64 v = from[i]; __asm__("crc32x %w0, %w0, %1" : "+r"(sum) : "r"(v)); there[i] = v; }
    const int right = (u32)~sum == le32(log + AT_SUM); if (!right) wle(to + AT_FLAGS, le32(to + AT_FLAGS) | INCOHERENT);
    wle(place, (u64)to); wle(place + 4, (u64)to >> 32); wle(place + 8, size); wle(place + 12, 0);
    __asm__ volatile("dsb sy"); for (u32 i = 0; i < HEAD; i++) ((volatile u8 *)log)[i] = 0;         /* last: broken off before this, the next start finds it again */
    return right ? PANIC_KEPT : PANIC_DAMAGED;
}

static u8 *value(u8 *node, const char *name, u32 size) { h32 n = 0; const u8 *v = node ? prop(node, name, &n, 0) : 0; return v && n == size ? (u8 *)v : 0; }
int panic_log(u8 *tree, u8 *e, u8 *to, u32 room, struct panic *p)
{
    if (!node_end(tree, e, 0)) return PANIC_NONE;
    u8 *const chosen = child(tree, e, "chosen"), *const reg = value(child(tree, e, "pram"), "reg", 16), *const most = value(chosen, "embedded-panic-log-size", 4);
    const u64 at = reg ? le64(reg) : 0; const u32 size = most ? le32(most) : 0;
    if (!at || at % 8 || size % 8 || size < HEAD || le32((const u8 *)at) != MAGIC) return PANIC_NONE;
    u8 *const place = value(chosen ? child(chosen, e, "memory-map") : 0, "PitayaPanicLog", 16);
    if (!place || size > room || (at < (u64)to + size && (u64)to < at + size)) return PANIC_ROOM;
    if (!sane((const u8 *)at, size)) return PANIC_STRANGE;
    p->size = size; p->text = le32((const u8 *)at + AT_TEXT + 4); return take((u8 *)at, size, to, place);
}
