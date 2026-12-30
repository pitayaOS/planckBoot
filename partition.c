/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * partition.c: see partition.h. The layout, version 1, is PitayaNOR's own (github.com/pitayaOS/PitayaNOR); the partition table: UEFI Specification, "GUID Partition Table" */
#include "partition.h"
#include "boot.h"
#include "machine.h"
#include "settings.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "handoff.c"                            /* for its functions that walk through Apple's tree */
#pragma GCC diagnostic pop

enum { MARKS = 0xffe000, PIECE = 0x100000, FIRMWARE = 0x680000, SETTINGS = 0x700000, UNUSED = 0x800000, HEAD = 0x1000 };      /* where the parts end or begin */
enum { MOST = 16, MOST_ANYWHERE = 64 };                                         /* blocks that do not read, where something lies: with more of them macOS's driver changes nothing; and anywhere, as each takes seconds */
static const u8 type[16] = { 0xc9, 0x7a, 0xd4, 0xdd, 0x5d, 0xc7, 0xfe, 0x45, 0xa2, 0xa2, 0xd4, 0x78, 0x3a, 0x98, 0x5c, 0xae };      /* DDD47AC9-C75D-45FE-A2A2-D4783A985CAE, as on the drive */
const u8 *partition_contents;
static u32 passed;                              /* copies of iBoot that do not count, one bit for each */

#define AGAIN "Switch the power off and on to try again."
#define LAY "It has to be laid out anew, which erases what is in it."
const char *partition_error(int e, const char **advice)
{
    static const struct { const char *why, *advice; } words[] = { { "", "" },
        [-PARTITION_READ] = { "the drive did not read, also when asked again", AGAIN },
        [-PARTITION_TABLE] = { "the drive's partition table is damaged", AGAIN " If it says the same again, the table has to be repaired." },
        [-PARTITION_NONE] = { "it is not on this drive, and planck.txt asks for it", "It has to be laid out first." },
        [-PARTITION_MANY] = { "there is more than one on this drive", "Only one may be left." },
        [-PARTITION_LENGTH] = { "it is not exactly 16 MiB long", LAY },
        [-PARTITION_START] = { "it does not begin at a multiple of 4096 bytes", LAY },
        [-PARTITION_UNMARKED] = { "it was not laid out to the end, or was given up", LAY },
        [-PARTITION_MARK_UNREAD] = { "its mark does not read, also when asked again. It may still be good", AGAIN " Do not lay it out anew before that." },
        [-PARTITION_NEWER] = { "its layout is newer than this planckBoot", "A newer macos.img is needed." },
        [-PARTITION_CLASH] = { "its two marks do not belong together", LAY },
        [-PARTITION_OTHER] = { "it belongs to another Raspberry Pi and holds that one's settings", "Use the drive in that one. For this one the partition has to be laid out anew, and macOS installed again." },
        [-PARTITION_FILLED] = { "it belongs to no Raspberry Pi yet, but it is not empty", LAY },
        [-PARTITION_ZEROS] = { "it is full of zeros, where a new one has ff", LAY },
        [-PARTITION_UNSURE] = { "it belongs to no Raspberry Pi yet, and blocks of it do not read, so nobody can tell whether it is empty", AGAIN },
        [-PARTITION_FAILING] = { "too many of its blocks do not read. The drive may be failing", AGAIN },
        [-PARTITION_BANKS] = { "blocks of the settings do not read, and no older settings are whole", AGAIN },
        [-PARTITION_STRANGE] = { "it holds something that is not a Mac's settings. It is not written over", LAY },
        [-PARTITION_NAMELESS] = { "the drive does not say its serial number, by which macOS finds it again", "This drive can only be used with a flash chip." },
        [-PARTITION_OWNER] = { "the board's firmware names no serial number of 16 digits, so nobody can tell whose it is", "Is bcm2712-rpi-5-b.dtb on FIRMWARE?" },
        [-PARTITION_SECTORS] = { "the drive's sectors have 4096 bytes, and 512 are needed", "Another drive is needed." } };
    if (e > 0 || e < PARTITION_LAST) e = 0;
    *advice = words[-e].advice; return words[-e].why;
}

static int equal(const u8 *a, const u8 *b, u32 n) { while (n--) if (*a++ != *b++) return 0; return 1; }
static void copy(u8 *to, const u8 *from, u32 n) { while (n--) *(volatile u8 *)to++ = *from++; }
static u32 crc(u32 c, const u8 *b, u32 n) { while (n--) { c ^= *b++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xedb88320 : 0); } return c; }
static int get(struct disk d, u64 at, u8 *to) { return d.read(d.context, at, to, BLOCK) && d.read(d.context, at, to, BLOCK); }

int partition_owner(const u8 serial[32], u8 owner[16])
{
    static const char label[] = "PitayaNOR owner\n"; u8 text[sizeof label - 1 + 16], hash[32]; u32 n = 0, k = 0; for (; n < sizeof label - 1; n++) text[n] = label[n];
    for (; k < 16; k++) { u8 c = serial[k]; if (c >= 'A' && c <= 'F') c += 32; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) break; text[n++] = c; }
    const int right = k == 16 && !serial[16]; if (right) sha256(text, n, hash);
    for (k = 0; k < 16; k++) owner[k] = right ? hash[k] : 0;
    return right ? PARTITION_OK : PARTITION_OWNER;
}

/* As gpt_find() in nvme.c, but it tells what is wrong, and takes along what macOS's driver knows the partition by */
int partition_find(struct disk d, u8 *b, struct partition *p)
{
    *p = (struct partition){ 0 }; partition_contents = 0; passed = 0; if (get(d, 0, b)) return PARTITION_READ;
    u8 *const h = b + 512; const u32 size = le32(h + 12), told = le32(h + 16); u64 sectors = 0; u32 found = 0, c = ~0u;
    if (le64(h) != 0x5452415020494645ull) return get(d, BLOCK, b) || le64(b) != 0x5452415020494645ull ? PARTITION_TABLE : PARTITION_SECTORS;
    if (size < 92 || size > 512) return PARTITION_TABLE;
    for (int i = 16; i < 20; i++) h[i] = 0;
    if (~crc(~0u, h, size) != told) return PARTITION_TABLE;
    const u64 table = le64(h + 72); const u32 count = le32(h + 80), sum = le32(h + 88); if (le32(h + 84) != 128 || count > 1024 || count % 4) return PARTITION_TABLE;
    copy(p->disk, h + 56, 16);
    for (u32 i = 0; i < count; i += 4) {                                        /* 512 bytes at a time, wherever the table begins */
        const u64 at = table * 512 + i * 128;
        if ((i == 0 || at % BLOCK == 0) && get(d, at & ~(u64)(BLOCK - 1), b)) return PARTITION_READ;
        const u8 *const row = b + at % BLOCK; c = crc(c, row, 512);
        for (const u8 *q = row; q < row + 512; q += 128) if (equal(q, type, 16) && !found++) { copy(p->own, q + 16, 16); p->start = le64(q + 32); sectors = le64(q + 40) - p->start + 1; }
    }
    if (~c != sum) return PARTITION_TABLE;
    if (found != 1) return found ? PARTITION_MANY : PARTITION_NONE;
    if (sectors != PARTITION_SIZE / 512) return PARTITION_LENGTH;
    p->start *= 512; return p->start % BLOCK ? PARTITION_START : PARTITION_OK;
}

/* ---- the mark. One copy: "PNORMARK", u32 version, u32 0, u64 serial, 16 bytes store, 16 bytes owner, zeros, and at 4092 the CRC-32 of all before it ---- */
enum { SERIAL = 16, STORE = 24, OWNER = 40, REST = 56, SUM = 4092 };
/* 0: not whole; 1: as it has to be; 2: whole, but of a layout that is not known here */
static int whole(const u8 *m)
{
    if (!m || !equal(m, (const u8 *)"PNORMARK", 8) || ~crc(~0u, m, SUM) != le32(m + SUM)) return 0;
    u32 more = le32(m + 12); for (u32 i = REST; i < SUM; i++) more |= m[i];
    return le32(m + 8) == 1 && !more && le64(m + SERIAL) ? 1 : 2;
}
static int named(const u8 *m) { u32 any = 0; for (int i = 0; i < 16; i++) any |= m[OWNER + i]; return any != 0; }
/* What the two copies say; 0 for one that does not read. The whole one with the higher serial counts */
static int judge(const u8 *a, const u8 *b, const u8 *owner, struct partition *p)
{
    const int x = whole(a), y = whole(b); if (!x && !y) return a && b ? PARTITION_UNMARKED : PARTITION_MARK_UNREAD;
    if (x == 2 || y == 2) return PARTITION_NEWER;
    if (x && y && (le64(a + SERIAL) == le64(b + SERIAL) || !equal(a + STORE, b + STORE, 16) || (named(a) && named(b) && !equal(a + OWNER, b + OWNER, 16)))) return PARTITION_CLASH;       /* a name beside none is fine: the driver writes it into one, then into the other */
    const u8 *const m = !x || (y && le64(b + SERIAL) > le64(a + SERIAL)) ? b : a;
    copy(p->store, m + STORE, 16); p->version = le32(m + 8); p->named = named(m); return p->named && !equal(m + OWNER, owner, 16) ? PARTITION_OTHER : PARTITION_OK;
}

int partition_load(struct disk d, struct partition *p, const u8 owner[16], u8 *to)
{
    u8 *const marks[2] = { to + MARKS, to + MARKS + BLOCK }; int there[2];
    for (int i = 0; i < 2; i++) if (!(there[i] = !get(d, p->start + MARKS + i * BLOCK, marks[i]))) p->unread++;
    const int r = judge(there[0] ? marks[0] : 0, there[1] ? marks[1] : 0, owner, p); if (r) return r;
    for (u32 at = 0, n; at < MARKS; at += n) {
        n = MARKS - at < PIECE ? MARKS - at : PIECE; if (!d.read(d.context, p->start + at, to + at, n)) continue;
        /* Once more, block by block. One that does not read is no reason to stop: a cut of the power during a save can leave that, and macOS's driver writes the block anew. Whatever lay there, ff ends no bank and no copy of iBoot rightly */
        for (u32 i = at; i < at + n; i += BLOCK) {
            if (!d.read(d.context, p->start + i, to + i, BLOCK)) continue;
            if (d.read(d.context, 0, to + i, BLOCK)) return PARTITION_READ;     /* not this place alone, but the whole drive */
            for (u32 k = 0; k < BLOCK; k++) to[i + k] = 0xff;
            p->unread++; p->firmware += i < FIRMWARE; if (i >= SETTINGS && i < UNUSED) { p->settings++; p->banks |= 1u << (i - SETTINGS) / SETTINGS_BANK; }
            if (p->firmware + p->settings > MOST || p->unread > MOST_ANYWHERE) return PARTITION_FAILING;
        }
    }
    for (int i = 0; i < 2; i++) for (u32 k = 0; !there[i] && k < BLOCK; k++) marks[i][k] = 0xff;
    if (!p->named) {                                                            /* nobody's: only blank, and only if that is certain */
        if (p->firmware || p->settings || p->unread > (u32)(!there[0] + !there[1])) return PARTITION_UNSURE;
        u64 any = 0, all = ~0ul; for (const u64 *v = (const u64 *)to; v < (const u64 *)(to + MARKS); v++) { any |= *v; all &= *v; }
        if (~all) return any ? PARTITION_FILLED : PARTITION_ZEROS;
    }
    partition_contents = to; return PARTITION_OK;
}

int partition_drive(struct partition *p, const u8 serial[20])
{
    u32 n = 0; while (n < 20 && serial[n]) n++;
    while (n && serial[n - 1] == ' ') n--;
    for (u32 i = 0; i < sizeof p->drive; i++) p->drive[i] = i < n ? serial[i] : 0;
    return n ? PARTITION_OK : PARTITION_NAMELESS;
}

/* The mark's place reads as ff, as macOS's driver has it, too, and so does the head of a copy of iBoot that does not count */
void partition_move(u8 *to)
{
    const volatile u64 *const from = (const volatile u64 *)partition_contents; volatile u64 *const there = (volatile u64 *)to; const u32 n = PARTITION_SIZE / 8;
    if (to < partition_contents) for (u32 i = 0; i < n; i++) there[i] = from[i]; else if (to > partition_contents) for (u32 i = n; i--;) there[i] = from[i];
    partition_contents = to;
}
int partition_read(u32 from, u8 *to, u32 bytes)
{
    if (!partition_contents || from > PARTITION_SIZE || bytes > PARTITION_SIZE - from) return -1;
    for (; bytes--; from++) *to++ = from >= MARKS || (from < 2 * HEAD && passed >> from / HEAD & 1) ? 0xff : partition_contents[from];
    return 0;
}

/* No bank is whole, and something among them does not read. If that is in one bank alone and all others are blank, the power went at the very first save: nothing older was ever there, and only a start heals the block. Else somebody's settings are lost */
static int first_save(const struct partition *p)
{
    if (p->banks & (p->banks - 1)) return 0;
    for (u32 i = 0; i < SETTINGS_BANKS; i++) for (u32 b = 0; b < SETTINGS_BANK && !(p->banks >> i & 1); b++) if (partition_contents[SETTINGS + i * SETTINGS_BANK + b] != 0xff) return 0;
    return 1;
}
int partition_settings(const struct partition *p, u8 *bank, u8 *spare, struct stage *s)
{
    const int r = stage_choose(partition_read, bank, spare, s);
    if (r != -2 && (r || s->fresh) && p->settings) { if (r || !first_save(p)) return PARTITION_BANKS; s->why = "the first save of the settings was cut off"; }
    return r == -2 ? PARTITION_READ : r ? PARTITION_STRANGE : PARTITION_OK;
}

/* The copy with the higher number first, as with a chip, but one counts only if its approval names just what lies there. A damaged one is passed over from then on, so macOS is told the approval of the one that counts. One such sum is less work than those over Apple's lists of programs, which each start of macOS makes (fetch.c) */
int partition_iboot(u8 *block)
{
    u8 hash[48]; u32 number[2], at, length, bad = 0; int right = 0;
    for (u32 i = 0; i < 2; i++) { passed = 2 >> i; if (iboot_approval(partition_read, block, hash, &number[i])) number[i] = 0; }      /* each by itself; 0: its head or its form is wrong */
    while (!right && (number[0] || number[1])) {
        const u32 i = number[1] > number[0]; const u8 *const f = partition_contents + le32(partition_contents + i * HEAD + 12);
        right = !img4_manifest(f, 0x330000, &at, &length) && !approved(f, 0x330000, "illb", f + at, length); if (!right) { bad |= 1 << i; number[i] = 0; }
    }
    passed = bad; return right;
}

/* ---- the tree ---- */
static u8 *room(u8 *node, const char *name, u32 size) { h32 n = 0; const u8 *v = prop(node, name, &n, 0); return v && n == size ? (u8 *)v : 0; }
static u8 *take_out(u8 *parent, const char *name, u8 *e)
{
    u8 *const node = child(parent, e, name); if (!node) return e;
    const u8 *from = node_end(node, e, 0); u8 *to = node; while (from < e) *(volatile u8 *)to++ = *from++;
    u8 *const end = to; while (to < e) *(volatile u8 *)to++ = 0;
    wle(parent + 4, le(parent + 4) - 1); return end;
}
static void number(u8 *to, u64 v) { for (int i = 0; i < 8; i++) to[i] = v >> 8 * i; }

u8 *partition_tree(u8 *tree, u8 *e, const struct partition *p, const u8 owner[16], const char **why)
{
    static const char *const said[] = { "chip: planck.txt says settings=chip", "partition: planck.txt says settings=partition" }; u8 *chosen, *to;
    *why = "not whole"; if (!node_end(tree, e, 0) || !(chosen = child(tree, e, "chosen"))) return 0;
    if ((to = room(chosen, "pitaya-nor-owner", 16))) copy(to, owner, 16); else if (p) { *why = "no room for pitaya-nor-owner"; return 0; }
    if ((to = room(chosen, "nor-choice", 128))) for (u32 i = 0, on = 1; i < 128; i++) { on = on && said[p != 0][i]; to[i] = on ? said[p != 0][i] : 0; }
    if (!p) return take_out(tree, "pitaya-nor", e);
    u8 *const node = child(tree, e, "pitaya-nor"), place[16], start[8], size[8], version[8]; static const u8 none[128]; if (!node) { *why = "it has no node pitaya-nor, so its macOS cannot use the partition"; return 0; }
    number(place, (u64)partition_contents); number(place + 8, PARTITION_SIZE); number(start, p->start); number(size, PARTITION_SIZE); number(version, p->version);
    const struct { const char *name; const u8 *from; u32 size; } told[] = { { "memory", place, 16 }, { "drive-serial", p->drive, 40 }, { "disk-uuid", p->disk, 16 }, { "partition-uuid", p->own, 16 }, { "partition-start", start, 8 }, { "partition-size", size, 8 },
        { "store-id", p->store, 16 }, { "layout-version", version, 4 }, { "state", none, 4 }, { "reason", none, 128 } };                       /* state 0: good. planckBoot starts nothing with another one */
    for (u32 i = 0; i < sizeof told / sizeof *told; i++) { if (!(to = room(node, told[i].name, told[i].size))) { *why = "no room in its node pitaya-nor"; return 0; } copy(to, told[i].from, told[i].size); }
    u8 *const io = child(tree, e, "arm-io"), *const rp1 = io ? child(io, e, "rp1") : 0; return rp1 ? take_out(rp1, "spi0", e) : e;                 /* macOS's driver refuses to work beside a chip */
}
