/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * erased-test, for update.sh: a macOS behind "Erase All Content and Settings", with the functions of fetch.c and one.c as they are (ERASED_PARTS):
 *   policy <image of a chip> <policy.img4> <volume group>     what stage.c makes of the chip, and whether that local policy is handed on with the numbers that the kernel gets: "<MACOS or not> <its own name is that of the number in force> <unfit(), or fits>"
 *   ready     whether Recovery can start, with made-up answers of the drive */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../boot.h"
#include "../nvme.h"
#include "../recovery.h"
#include "../settings.h"
#include "../stage.h"
#include "../handoff.c"
#define TABLE 0x800ul
#define SCRATCH_ROOM 0x20000ul
struct table { char magic[8]; u64 tree[3][2]; };
static struct { struct { u8 queues[8 * BLOCK]; } *s; int lost; } my; static const char *what_ = "", *why_ = "";
static int failed(const char *what, const char *why) { what_ = what; why_ = why; return 0; }
const u8 gpt_recovery[16] = { 2 }; u64 gpt_bytes; static struct { int partition, head, file, asked; } is;
u64 gpt_find(struct disk d, const u8 *t, u32 skip, u8 *b) { (void)d; (void)t; (void)skip; (void)b; gpt_bytes = 1; if (is.partition < 0) my.lost = 1; return is.partition > 0 ? 4096 : 0; }
int recovery_head(struct disk d, u64 start, u64 size, u8 *table, struct recovery *r) { (void)d; (void)start; (void)size; (void)table; (void)r; if (is.head == RECOVERY_READ) my.lost = 1; return is.head; }
static int recovery_place(struct disk d, struct disk *from, u64 *start, u64 *size) { u8 b[1]; *from = d; *start = gpt_find(d, gpt_recovery, 0, b); *size = gpt_bytes; return *start ? 1 : failed("Recovery", "its disk is not on this drive"); }
static int look(struct disk d, u64 args) { (void)d; (void)args; is.asked++; return is.file ? 1 : failed("recovery.img", "is not on FIRMWARE"); }
#include ERASED_PARTS
static u8 area[SETTINGS_BANKS * SETTINGS_BANK];
static int chip_read(u32 from, u8 *to, u32 bytes) { memcpy(to, area + (from - SETTINGS_FIRST), bytes); return 0; }
int main(int argc, char **argv)
{
    if (argc == 5 && !strcmp(argv[1], "policy")) {
        static u8 bank[SETTINGS_BANK], spare[SETTINGS_BANK], file[0x8000], tree[1024]; struct stage s; u8 numbers[112], misc[24], group[16], hash[48], own[48]; u32 at, length;
        if (pread(open(argv[2], O_RDONLY), area, sizeof area, SETTINGS_FIRST) != sizeof area || stage_choose(chip_read, bank, spare, &s)) return 2;
        const int size = read(open(argv[3], O_RDONLY), file, sizeof file); if (size <= 0 || img4_manifest(file, size, &at, &length)) return 2;
        for (int i = 0, k = 0; argv[4][i]; i++) if (argv[4][i] != '-') { char two[3] = { argv[4][i], argv[4][i + 1], 0 }; group[k++] = strtoul(two, 0, 16); i++; }
        static const struct { const char *name; u32 v; } kind[] = { { "chip-id", 0xfe00 }, { "board-id", 0x20 }, { "security-domain", 1 }, { "certificate-production-status", 1 }, { "certificate-security-mode", 1 } };
        u8 *p = tree, v[4]; wle(p, 6); wle(p + 4, 0); p = add(p + 8, "name", (const u8 *)"chosen", 7); for (int i = 0; i < 5; i++) { wle(v, kind[i].v); p = add(p, kind[i].name, v, 4); }
        const int kept = boot_policy_state(bank, misc); if (settings_bytes(bank, "boop-storage-nonces", numbers, sizeof numbers) != sizeof numbers) { printf("%d no numbers\n", s.kind == STAGE_MACOS); return 0; }
        sha384(numbers + 16 * boot_policy_slot(misc, kept), 16, hash); u64 id; if (policy_value(file + at, length, "lpnh", own, 48) != 1 || policy_value(file + at, length, "ECID", (u8 *)&id, 8) != 1) return 2;
        const char *const no = unfit(tree, file + at, length, numbers, misc, kept, 0, group, id); printf("%d %d %s\n", s.kind == STAGE_MACOS, !memcmp(own, hash, 48), no ? no : "fits"); return 0;
    }
    static _Alignas(4096) u8 scratch[8 * BLOCK + SCRATCH_ROOM * 2], own[0x1000]; my.s = (void *)scratch; struct table *const t = (struct table *)(own + TABLE); const struct disk d = { 0, 0 }; int bad = 0;
    static const struct { const char *name; int partition, head, file, tree, want, asked; const char *what, *why; } rows[] = {
        { "all is there", 1, 0, 1, 0, 1, 1, "", "" }, { "its tree is in this image", 1, 0, 0, 1, 1, 0, "", "" }, { "no partition, as Apple's eraser leaves it", 0, 0, 1, 1, 0, 0, "Recovery", "its disk is not on this drive" },
        { "an empty partition", 1, RECOVERY_NONE, 1, 1, 0, 0, "Recovery", "its disk was not written" }, { "a damaged head", 1, RECOVERY_FORM, 1, 1, 0, 0, "Recovery", "the head of its disk is damaged" },
        { "no recovery.img", 1, 0, 0, 0, 0, 1, "recovery.img", "is not on FIRMWARE" }, { "the table does not read: not judged", -1, 0, 1, 0, 1, 0, "Recovery", "its disk is not on this drive" }, { "its head does not read: not judged", 1, RECOVERY_READ, 1, 0, 1, 0, "", "" } };
    for (u32 i = 0; i < sizeof rows / sizeof *rows; i++) {
        is.partition = rows[i].partition; is.head = rows[i].head; is.file = rows[i].file; is.asked = my.lost = 0; what_ = why_ = ""; t->tree[0][1] = rows[i].tree; const int r = ready(d, (u64)own) != 0;
        if (r != rows[i].want || is.asked != rows[i].asked || strcmp(what_, rows[i].what) || strcmp(why_, rows[i].why)) { bad = 1; printf("WRONG: %s: %d %d %s: %s\n", rows[i].name, r, is.asked, what_, why_); }
    }
    if (!bad) puts("fine");
    return bad;
}
