/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * hibernate.c: see hibernate.h. The kernel's side of it: hibernate_write_image() in IOHibernateIO.cpp, which writes the image; pal_hib_resume_tramp() and hibernate_kernel_entrypoint(), which take it from here.
 * The file: the head in the first block (deviceBlockSize); the rest of the list of the file's extents, if there are more than two; the kernel's own pieces (hibSegInfo), pages as they were; perhaps a picture of the screen; the map of the memory; the wired pages, packed, up to image1Size. What follows, the kernel reads itself.
 * In the memory the same without the gap behind the head, which is shorter than its block. The MMU is off, so no access may be unaligned: everything behind the head is aligned to 4 bytes, up to the map to 8 */
#include "hibernate.h"
#define PAGE 0x4000u
enum { HEAD = 1608, EXTENT = 16, PIECES = 10, LISTS = 1 << 20, SPARE = 64 };     /* LISTS: the longest list of extents; SPARE: pages that the kernel needs for its tables until the memory is back */
/* struct IOHibernateImageHeader, for arm64 */
enum { SIZE = 0, SIZE1 = 8, CODE_PAGE = 16, CODE_VIRT = 24, CODE_PAGES = 32, CODE_OFFSET = 36, STACK_OFFSET = 40, MAP_SIZE = 48, CODE_SUM = 52, CODE_SUM_FOUND = 64, ENCRYPT_START = 120, PICTURE_SIZE = 136, PICTURE_LIST = 140,
    HANDOFF_PAGE = 160, HANDOFF_PAGES = 164, OPTIONS = 176, CLOCK_OFFSET = 216, ENCRYPT_END = 456, DEVICE_BASE = 464, DEVICE_BLOCK = 472, PIECES_AT = 476, PIECE = 676, LIST_SIZE = 1572, LIST = 1576 };
#define OPTION_ENCRYPTED 0x10u                  /* kIOHibernateOptionHWEncrypt */
#define TAG 0x53000000u                         /* kIOHibernateTagSignature, in front of each page; the bits that have to be so: all above its length */
#define TAG_BITS 0xffff8000u
#define HANDOFF_END 0x686f0000u                 /* kIOHibernateHandoffTypeEnd: the last thing, and here the only one, that the kernel is told */
#define FIRST 17408u                            /* a file never begins before it: the partition table (HIBERNATE_MIN_PHYSICAL_LBA_512) */

static int no(struct hibernate *h, const char *why) { h->why = why; return 0; }
static u32 word(u64 at) { return *(const volatile u32 *)at; }
static u64 up(u64 v) { return (v + PAGE - 1) & ~(u64)(PAGE - 1); }
static void put32(u8 *to, u32 v) { for (int i = 0; i < 4; i++) *(volatile u8 *)(to + i) = v >> 8 * i; }

/* `bytes`: a multiple of 32. Both aligned to 8; they may overlap. Not inlined, as wipe() in one.c: with the caches off each value on the stack costs as much as the copy itself */
static __attribute__((noinline)) void move(u64 to, u64 from, u64 bytes)
{
    const int back = to > from; u64 a, b, c, d; if (back) { to += bytes; from += bytes; }
    for (; bytes; bytes -= 32) {
        if (back) { to -= 32; from -= 32; }
        __asm__ volatile("ldp %0, %1, [%4]\n ldp %2, %3, [%4, #16]\n stp %0, %1, [%5]\n stp %2, %3, [%5, #16]" : "=&r"(a), "=&r"(b), "=&r"(c), "=&r"(d) : "r"(from), "r"(to) : "memory");
        if (!back) { to += 32; from += 32; }
    }
}

/* ---- the file on the drive. `more`: its extents from the third on; the first two are in the head ---- */
static const u8 *extent(const struct hibernate *h, u64 more, u32 i) { return i < 2 ? h->work + LIST + EXTENT * i : (const u8 *)more + EXTENT * (i - 2); }
static int extents(struct hibernate *h, u64 more, u32 from, u32 to, u64 *all)
{
    for (u32 i = from; i < to; i++) {
        const u8 *const e = extent(h, more, i); const u64 start = le64(e), bytes = le64(e + 8);
        if (!bytes || (start | bytes) % BLOCK || start > h->bytes || bytes > h->bytes - start || bytes > h->bytes - *all) return no(h, "a part of its file is not on the drive");
        *all += bytes;
    }
    return 1;
}
static int get(struct hibernate *h, u64 more, u32 count, u64 at, u64 to, u64 bytes)
{
    for (u32 i = 0; bytes && i < count; i++) {
        const u8 *const e = extent(h, more, i); const u64 start = le64(e), length = le64(e + 8); if (at >= length) { at -= length; continue; }
        const u64 n = bytes < length - at ? bytes : length - at;
        if (h->disk.read(h->disk.context, start + at, (void *)to, n)) return no(h, "the drive did not read");
        to += n; bytes -= n; at = 0;
    }
    return !bytes || no(h, "its file is shorter than it says");
}

/* ---- the map of the memory: a bit for each page of a bank, set: what is there may be written over. In `left`, our copy, the bits of the pages that the image brings are set, too: what then is still clear, the kernel needs as it is (its pieces, its stack) ---- */
static u32 bit(const volatile u32 *map, u32 first, u32 page) { return map[(page - first) / 32] & 0x80000000u >> (page - first) % 32; }
static struct hibernate_bank *bank_of(struct hibernate *h, u32 page)
{
    for (u32 i = 0; i < h->banks; i++) if (page >= h->bank[i].first && page <= h->bank[i].last) return &h->bank[i];
    return 0;
}
static int banks(struct hibernate *h, u64 map, u32 size)
{
    static const char what[] = "its map of the memory is damaged"; const u32 count = word(map + 8); u32 at = 12, pages = 0; volatile u32 *left = (volatile u32 *)(h->work + 2 * BLOCK);
    if (word(map) != size || !count || count > sizeof h->bank / sizeof *h->bank) return no(h, what);
    for (h->banks = 0; h->banks < count; h->banks++) {
        if (size - at < 12) return no(h, what);
        struct hibernate_bank *const b = &h->bank[h->banks]; const u32 first = word(map + at), last = word(map + at + 4), words = word(map + at + 8); at += 12;
        if (last < first || last == ~0u || words != (last - first) / 32 + 1 || words > (size - at) / 4 || (h->banks && first <= b[-1].last)) return no(h, what);
        if ((last + 1ull) * PAGE > h->high) return no(h, "it is of a machine with more memory");
        *b = (struct hibernate_bank){ first, last, (const volatile u32 *)(map + at), left }; for (u32 i = 0; i < words; i++) *left++ = b->map[i];
        at += 4 * words; pages += last - first + 1;
    }
    return (at == size && pages == word(map + 4)) || no(h, what);
}
/* Pages that the image brings: each once, and none that the map calls free */
static int brought(struct hibernate *h, u32 page, u32 count)
{
    for (; count; count--, page++) {
        struct hibernate_bank *const b = bank_of(h, page); if (!b || bit(b->left, b->first, page)) return no(h, "it brings a page that its map does not have");
        b->left[(page - b->first) / 32] |= 0x80000000u >> (page - b->first) % 32;
    }
    return 1;
}
static int picture(struct hibernate *h, u64 at, u32 size, u32 list)             /* pairs of page and number, up to a number of 0, then the pages */
{
    u64 pages = 0; u32 i = 0;
    for (;; i += 8) {
        if (list > size || list % 8 || i + 8 > list) break;
        const u32 count = word(at + i + 4); if (!count) return ((u64)list + pages * PAGE == size) || no(h, "its picture of the screen is damaged");
        if (count > size / PAGE) break;
        if (!brought(h, word(at + i), count)) return 0;
        pages += count;
    }
    return no(h, "its picture of the screen is damaged");
}
static int pages(struct hibernate *h, u64 raw, u64 at, u64 size, u32 block)     /* pairs as above, each followed by its pages: a tag with the length, then so many bytes */
{
    static const char what[] = "its packed pages are damaged";
    for (;;) {
        if (size - at < 8) return no(h, what);
        const u32 page = word(raw + at), count = word(raw + at + 4); at += 8;
        if (!count) return size - at < block || no(h, "it is longer than what is in it");
        for (u32 i = 0; i < count; i++) {
            if (size - at < 4 || page + i < page) return no(h, what);
            const u32 tag = word(raw + at), n = tag & ~TAG_BITS; at += 4;
            if ((tag & TAG_BITS) != TAG || !n || n > PAGE || size - at < ((n + 3) & ~3u)) return no(h, what);
            if (!brought(h, page + i, 1)) return 0;
            at += (n + 3) & ~3u;
        }
    }
}

/* ---- the kernel's own pieces, in the order of their addresses. `raw`: where the file is ---- */
static int touches(const struct hibernate_room *r, u64 from, u64 to) { return from < r->to && to > r->from; }
static int pieces(struct hibernate *h, u64 raw)
{
    const u8 *const b = h->work; const u32 code = le32(b + CODE_PAGE), offset = le32(b + CODE_OFFSET), all = le32(b + CODE_PAGES), at = le32(b + PIECES_AT); const u64 stack = (u64)code * PAGE + le32(b + STACK_OFFSET);
    const struct hibernate_bank *const home = bank_of(h, code); u32 last = 0, count = 0, sum = 0; if (!home) return no(h, "the kernel's code is outside of the memory");
    h->entry = 0;
    for (int i = 0; i < PIECES; i++) {
        const u32 page = le32(b + PIECE + 16 * i + 4), n = le32(b + PIECE + 16 * i + 8); h->piece[i].to = (u64)page * PAGE; h->piece[i].bytes = (u64)n * PAGE; if (!n) continue;
        const u64 from = h->piece[i].to, to = from + h->piece[i].bytes;
        if (page < home->first || page > home->last || n > home->last - page + 1 || from < h->low || to > h->high) return no(h, "a piece of the kernel is outside of the memory");
        for (int k = 0; k < 2; k++) if (touches(&h->own[k], from, to)) return no(h, "a piece of the kernel would lie on the boot loader");
        if (page < last || n > all - count) return no(h, "the kernel's pieces do not fit together");
        for (u32 k = 0; k < n; k++) if (bit(home->left, home->first, page + k)) return no(h, "a piece of the kernel is not kept free for it");
        if (page == code && offset / PAGE < n && offset % 4 == 0) { h->entry = from + offset; h->marked = le64((const u8 *)raw + at + (u64)count * PAGE + (offset & ~0xfffu) + 8) == 0x324c457461554e58ull; }      /* XNUatEL2 */
        last = page + n; count += n;
    }
    if (count != all) return no(h, "the kernel's pieces do not fit together");
    if (!h->entry) return no(h, "it does not say where the kernel is entered");
    if (stack % 16 || stack - 16 < h->low || (stack - 16) / PAGE < home->first || (stack - 16) / PAGE > home->last || bit(home->left, home->first, (stack - 16) / PAGE)) return no(h, "the kernel has no stack");
    for (u32 i = 0; i < all; i++) sum += word(raw + at + (u64)i * PAGE + 4 * ((le64(b + CODE_VIRT) + i) & (PAGE / 4 - 1)));      /* hibernate_sum_page() */
    return sum == le32(b + CODE_SUM) || no(h, "the sum of the kernel's pieces is wrong");
}

/* Where the image is to be in the memory: in a room, with a page more for the handoff, and on none that the kernel needs as it is. Where the image itself brings pages, the kernel has to put them aside first; so as few of those as possible */
static int place(struct hibernate *h, u64 size)
{
    const u32 want = up(size) / PAGE + 1; u32 best = ~0u; u64 free = 0;
    for (u32 i = 0; i < h->banks; i++) {
        const u32 base = h->bank[i].first, last = h->bank[i].last; const volatile u32 *const map = h->bank[i].map, *const left = h->bank[i].left;
        for (u32 k = 0, n = last - base + 1; k < n; k += 32) { u32 w = map[k / 32]; if (n - k < 32) w &= ~(~0u >> (n - k)); for (; w; w &= w - 1) free++; }
        for (int r = 0; r < 2; r++) {
            const u64 first = up(h->room[r].from) / PAGE, end = h->room[r].to / PAGE; u32 used = 0;
            for (u64 page = first > base ? first : base, start = page; best && page < end && page <= last; page++) {
                if (!bit(left, base, page)) { start = page + 1; used = 0; continue; }
                used += !bit(map, base, page); if (page - start == want) used -= !bit(map, base, start++);
                if (page - start + 1 == want && used < best) { best = used; h->page = start; }
            }
        }
    }
    h->conflicts = best; return (best != ~0u && free - (want - best) >= (u64)best + best / 512 + SPARE) || no(h, "there is no room for it in the memory");
}

static int look(struct hibernate *h, u64 byte)
{
    static const char form[] = "its head is damaged, or of another version of macOS"; const u8 *const b = h->work;
    const u64 size = h->size = le64(b + SIZE1); const u32 block = le32(b + DEVICE_BLOCK), list = le32(b + LIST_SIZE), code = le32(b + CODE_PAGES), shot = le32(b + PICTURE_SIZE), map = le32(b + MAP_SIZE); u64 raw = 0, all = 0;
    if (le64(b + ENCRYPT_START) || le64(b + ENCRYPT_END) || (le32(b + OPTIONS) & OPTION_ENCRYPTED)) return no(h, "it is encrypted, and nobody has its key");
    if (block < BLOCK || block > 1 << 20 || block & (block - 1) || list < 2 * EXTENT || list > LISTS || list % EXTENT || le64(b + LIST) != byte || le64(b + DEVICE_BASE)) return no(h, form);
    if (size % block || size > le64(b + SIZE) || code > size / PAGE || shot % 8 || map % 4 || map < 28 || map > HIBERNATE_WORK - 2 * BLOCK) return no(h, form);
    const u32 count = list / EXTENT, rest = list - 2 * EXTENT; const u64 at = block + rest + (u64)code * PAGE, first = at + shot, packed = first + map;
    if (packed > size || le32(b + PIECES_AT) != block + rest) return no(h, form);

    for (int i = 0; i < 2; i++) { const u64 from = up(h->room[i].from); if (h->room[i].to > from && h->room[i].to - from >= size) raw = from; }
    if (!raw) return no(h, "there is no room for it in the memory");
    raw += h->away; const u64 more = raw + block, next = block + ((rest + BLOCK - 1) & ~(u64)(BLOCK - 1));
    if (!extents(h, 0, 0, count == 2 ? 1 : 2, &all)) return 0;
    if (all < next) return no(h, "its file is in too many small parts");        /* the first two have to hold the list of the others */
    if (!get(h, 0, count == 2 ? 1 : 2, block, more, next - block) || (count > 3 && !extents(h, more, 2, count - 1, &all))) return 0;
    const u8 *const last = extent(h, more, count - 1); if (le64(last) || le64(last + 8)) return no(h, form);
    if (all < le64(b + SIZE)) return no(h, "its file is shorter than it says");
    if (!get(h, more, count - 1, next, raw + next, size - next)) return 0;

    if (!banks(h, raw + first, map) || (shot && !picture(h, raw + at, shot, le32(b + PICTURE_LIST))) || !pages(h, raw, packed, size, block) || !pieces(h, raw) || !place(h, size)) return 0;
    const u64 to = (u64)h->page * PAGE + h->away, hand = to + up(size); u8 *const head = (u8 *)to;
    h->pieces = to + HEAD + rest; move(to + HEAD, more, size - block);
    for (u32 i = 0; i < HEAD; i++) *(volatile u8 *)(head + i) = b[i];
    for (u32 i = 0; i < PAGE; i += 8) *(volatile u64 *)(hand + i) = 0;
    put32((u8 *)hand, HANDOFF_END); put32(head + HANDOFF_PAGE, h->page + up(size) / PAGE); put32(head + HANDOFF_PAGES, 1);
    put32(head + CODE_SUM_FOUND, le32(b + CODE_SUM));
    /* What the kernel adds to the counter for its continuous time: until now the field has that time when the image was written (lastHibContTime). For the time without power nothing is added */
    const u64 clock = le64(b + CLOCK_OFFSET) - h->counter(); put32(head + CLOCK_OFFSET, clock); put32(head + CLOCK_OFFSET + 4, clock >> 32);
    return 1;
}

static int spend(struct hibernate *h, u64 byte)
{
    u8 *const b = h->work, *const after = b + BLOCK; int same = 1; put32(b + HIBERNATE_SIGNATURE, HIBERNATE_USED);
    if (!h->write || h->write(h->disk.context, byte, b) || h->disk.read(h->disk.context, byte, after, BLOCK)) return 0;
    for (u32 i = 0; i < BLOCK; i++) same &= b[i] == after[i];
    return same;
}

int hibernate(struct hibernate *h, const char *where, const char *other)
{
    u64 byte = 0; int n = 0; h->why = "boot-image names no place on the drive";
    for (;; n++) { const char c = where[n]; const u32 v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 16; if (v == 16 || n == 16) break; byte = byte << 4 | v; }
    if (!n || (where[n] && where[n] != ':') || byte % BLOCK || byte < FIRST || byte >= h->bytes || h->bytes - byte < BLOCK) return HIBERNATE_NONE;      /* behind the colon: a number for the key of an encrypted image */
    if (h->disk.read(h->disk.context, byte, h->work, BLOCK)) { h->why = "the drive did not read"; return HIBERNATE_STAYS; }
    if (le32(h->work + HIBERNATE_SIGNATURE) != HIBERNATE_WAITS) { h->why = "the image is used, or was never finished"; return HIBERNATE_NONE; }
    if (!h->write) { h->why = "a session on this kind of drive cannot be marked as used"; return HIBERNATE_STAYS; }
    const int good = other ? no(h, other) : look(h, byte);
    if (!spend(h, byte)) { if (good) h->why = "it could not be marked as used on the drive"; return HIBERNATE_STAYS; }
    if (good) h->why = "";
    return good ? HIBERNATE_READY : HIBERNATE_REFUSED;
}

void hibernate_lay(const struct hibernate *h)
{
    u64 from = h->pieces;
    for (int i = 0; i < PIECES; i++) { move(h->piece[i].to + h->away, from, h->piece[i].bytes); from += h->piece[i].bytes; }
}

int hibernate_unwanted(const u8 *line)
{
    static const char w[] = "boot-image=0";
    for (u32 i = 0; line[i]; i++) { u32 k = 0; while (w[k] && line[i + k] == (u8)w[k]) k++; if (!w[k] && (!i || line[i - 1] == ' ') && (!line[i + k] || line[i + k] == ' ')) return 1; }
    return 0;
}
