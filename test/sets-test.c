/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * sets-test, for update.sh: which start files a start goes on with: able(), suited(), other() and what they need, of one.c as they are (SETS_PARTS), with a made-up FIRMWARE, a made-up macOS and made-up answers of image.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../before.h"
#include "../boot.h"
#include "../fat.h"
#include "../image.h"
#include "../nvme.h"
#include "../stage.h"
#include "../handoff.c"
#define TABLE 0x800ul
#define SCRATCH_ROOM 0x20000ul
#define SECOND_MOST 0x10000000u
#define PARTITION_SIZE 0x1000000ul
#define SCRATCH_AT (1ul << 62)
#define VOLUME "Update"
#define ADD "add them"
struct table { char magic[8]; u64 tree[3][2]; char more[4][256]; char build[16]; u32 image; };
struct scratch { struct apfs apfs; u8 queues[8 * BLOCK]; u8 bank[16]; };
static _Alignas(4096) u8 second[3][0x4000], scratch_[sizeof(struct scratch) + SCRATCH_ROOM * 4], own[0x4000], trees[4][2048];
#define SECOND_AT ((u64)second[file_])
static int file_;       /* which of the made-up files was read last: 0, recovery.img; 1, the set's */
static struct { struct scratch *s; struct image file; u32 bytes, shift, lost, final; int is_set; char set[24]; } my; static struct { const char *what, *why, *advice; char named[32]; int trial; } one;
static char said[8192]; static void puts_(const char *s) { strcat(said, s); } static void hex(const char *n, u64 v) { char t[24]; snprintf(t, sizeof t, "%lx", v); puts_(n); puts_(t); }
static int failed(const char *what, const char *why) { one.what = what; one.why = why; one.advice = 0; return 0; }
static int same_text(const char *a, const char *b) { return !strcmp(a, b); } static u32 text(char *to, u32 at, const char *from) { while (*from) to[at++] = *from++; to[at] = 0; return at; }
const u8 gpt_efi[16] = { 1 }; u64 gpt_bytes; u64 gpt_find(struct disk d, const u8 *t, u32 skip, u8 *b) { (void)d; (void)t; (void)skip; (void)b; gpt_bytes = 1; return 4096; }
static struct { const char *fetched, *version, *folder, *set_build, *recovery; int set_error, set_trees, asked, laid; const char *laid_what; } is;
int before_fetched(struct apfs *a, struct disk d, u8 *b, const char *n, u8 *r, char build[16], char version[16]) { (void)a; (void)d; (void)b; (void)n; (void)r; strcpy(version, "28.0"); build[0] = 0; if (!is.fetched) return 0; strcpy(build, is.fetched); return 1; }
int before_version(struct apfs *a, struct disk d, u8 *b, const u8 *bank, const char *v, u8 *r, char version[32]) { (void)a; (void)d; (void)b; (void)bank; (void)v; (void)r; if (!is.version) return 0; strcpy(version, is.version); return strlen(version); }
static void fill(u8 *page, const char *build, int which) { struct table *t = (struct table *)(page + TABLE); memset(t, 0, sizeof *t); memcpy(t->magic, "PISTAGES", 8); strcpy(t->build, build); for (int i = 0; i < 3; i++) if (which >> i & 1) { t->tree[i][0] = (u64)trees[i]; t->tree[i][1] = 200; } }
int fat_large(struct disk d, u64 start, u64 size, const char *name, u8 *to, u32 room, u8 *b, u32 *shift)
{
    (void)d; (void)start; (void)size; (void)to; (void)room; (void)b; *shift = 0; char want[40]; is.asked++; snprintf(want, sizeof want, "%s/MACOS   IMG", is.folder ? is.folder : "-"); if (strcmp(name, want)) return FAT_NO_FILE;
    if (is.set_error < 0) return is.set_error;
    file_ = 1; fill(second[1], is.set_build, is.set_trees); return 0x4000;
}
int image_whole(const u8 *f, u64 n, u64 low, u64 high, struct image *i) { (void)f; (void)n; (void)low; (void)high; memset(i, 0, sizeof *i); return is.set_error > 0 ? -is.set_error : 0; }
const u8 *image_at(const u8 *f, const struct image *i, u64 at, u64 n) { (void)i; (void)at; (void)n; return f + TABLE; }
static int look(struct disk d, u64 args) { (void)d; (void)args; if (!is.recovery) return failed("recovery.img", "is not on FIRMWARE"); file_ = 0; fill(second[0], is.recovery, 3); my.bytes = 0x4000; my.is_set = 0; return 1; }
static int laid(u64 *entry, u64 *args, const char *what) { *entry = 1; *args = (u64)second[file_]; is.laid = file_ + 1; is.laid_what = what; my.bytes = 0; return 1; }
#include SETS_PARTS
static u8 *node_(u8 *p, const char *name, u32 props, u32 kids) { wle(p, 1 + props); wle(p + 4, kids); return add(p + 8, "name", (const u8 *)name, strlen(name) + 1); }
static void plant(u8 *t, const char *set) { memset(t, 0, 2048); u8 v[16] = { 0 }; if (set) strcpy((char *)v, set); u8 *p = node_(t, "device-tree", 0, 1); p = node_(p, "chosen", set != 0, 0); if (set) add(p, "pitaya-set", v, 16); }
static int bad; static void row(const char *what, const char *want)
{
    char have[200]; u64 entry = 0, args = (u64)own; const struct disk d = { 0, 0 }; said[0] = 0; is.laid = is.asked = 0; is.laid_what = "-"; my.bytes = my.is_set = 0; my.final = 0; one.what = one.why = "-"; one.advice = 0; file_ = 0; plant(trees[2], "");
    /* update: able(), then other(), as handoff() does it. macOS: suited() */
    if (what[0] == 'U') { const int fine = able(d, args), on = fine && other(d, &entry, &args, STAGE_UPDATE); snprintf(have, sizeof have, "%d%d %s%s%s%s%s", fine, on, is.laid_what, fine ? "" : " ", fine ? "" : one.what, fine ? "" : ": ", fine ? "" : one.why); }
    else { const int fine = suited(d, &entry, &args, "volume"); h32 n = 0; u8 *const c = child(trees[2], trees[2] + 200, "chosen"); const u8 *const v = prop(c, "pitaya-set", &n, 0); snprintf(have, sizeof have, "%d %s %s%s%s%s", fine, is.laid_what, v ? (const char *)v : "-", fine ? "" : one.what, fine ? "" : ": ", fine ? "" : one.why); }
    if (strcmp(have, want)) { bad = 1; printf("WRONG: %s: %s, not %s\n", what, have, want); }
}
int main(void)
{
    my.s = (struct scratch *)scratch_; const char *const now = "26.3.91.0.0,0", *const older = "25.7.450.0.0,0";
#define SET(f, b, t, e) (is.folder = f, is.set_build = b, is.set_trees = t, is.set_error = e)
    /* ---- macOS ---- */
    fill(own, "26C91", 4); SET(0, "", 0, 0); is.version = now; row("macOS of this image's version, no folder", "1 - "); is.version = older; row("macOS of another version, no folder: macos() says so", "1 - ");
    SET("25G450", "25G450", 4, 0); row("macOS of another version, its set is there", "1 25G450/macos.img 25G450"); is.version = now; row("macOS of this version, another one's set is there", "1 - ");
    SET("26C91", "26C91", 4, 0); row("macOS of this version, and a folder for it", "1 26C91/macos.img 26C91"); one.trial = 1; row("macOS in a start on trial: these files and no others", "1 - "); one.trial = 0;
    is.version = 0; row("macOS whose version nobody knows", "1 - "); is.version = "26.3.91.5.0,0"; row("macOS, a beta", "1 - "); is.version = older;
    SET("25G450", "25G450", 4, FAT_READ); row("macOS, its set does not read", "0 - 25G450/macos.img: the drive did not read"); SET("25G450", "25G450", 4, -IMAGE_DAMAGED); row("macOS, its set is damaged", "0 - 25G450/macos.img: is damaged");
    SET("25G450", "25G450", 4, -IMAGE_OLDER); row("macOS, its set is of another planckBoot", "0 - 25G450/macos.img: was made for another planckBoot than the one that runs"); SET("25G450", "26C91", 4, 0); row("macOS, another set in its folder", "0 - 25G450/macos.img: it is for another macOS than its folder says");
    SET("25G450", "25G450", 2, 0); row("macOS, a set without macOS's tree", "0 - 25G450/macos.img: it has no tree for this start"); is.version = now; SET("26C91", "26C91", 4, -IMAGE_DAMAGED); row("macOS of this version, the folder for it is damaged: this image's own", "1 - ");
    /* ---- the second stage of an update ---- */
    is.recovery = "26C91"; SET(0, "", 0, 0); is.fetched = "26C91"; row("Update of this version: recovery.img", "11 recovery.img"); is.fetched = "27A100"; row("Update to another, no set", "00 - macOS 28.0: it cannot be installed yet: its start files are not on FIRMWARE");
    SET("27A100", "27A100", 6, 0); row("Update to another, its set is there", "11 27A100/macos.img"); is.recovery = 0; row("Update, its set is there, and no recovery.img", "11 27A100/macos.img"); is.recovery = "26C91"; SET("27A100", "27A100", 4, 0); row("Update, a set without that tree", "00 - 27A100/macos.img: it has no tree for this start");
    SET("27A100", "27A100", 6, -IMAGE_DAMAGED); row("Update, its set is damaged", "00 - 27A100/macos.img: is damaged"); is.fetched = "26C91"; SET("26C91", "26C91", 6, -IMAGE_DAMAGED); row("Update of this version, its set is damaged: recovery.img", "11 recovery.img"); SET("26C91", "26C91", 6, 0); row("Update of this version, and a folder for it", "11 26C91/macos.img");
    is.fetched = 0; row("Update of a macOS that does not say its build", "11 recovery.img"); is.recovery = 0; SET(0, "", 0, 0); row("Update without any of them", "00 - recovery.img: is not on FIRMWARE"); is.fetched = "123456789"; is.recovery = "26C91"; row("Update, a build that is no folder's name", "00 - macOS 28.0: it cannot be installed yet: its start files are not on FIRMWARE");
    fill(own, "26C91", 7); is.fetched = "26C91"; is.recovery = 0; row("Update, all trees in this image", "11 -");
    /* ---- Recovery behind a second stage that failed: recovery.img, never the set that was in the memory ---- */
    fill(own, "26C91", 4); is.recovery = "26C91"; is.fetched = "27A100"; SET("27A100", "27A100", 6, 0); u64 entry = 0, args = (u64)own; const struct disk d = { 0, 0 }; my.bytes = my.is_set = 0; if (!able(d, args) || !other(d, &entry, &args, STAGE_UPDATE) || !other(d, &entry, &args, STAGE_RECOVERY) || strcmp(is.laid_what, "recovery.img") || my.final) { bad = 1; puts("WRONG: Recovery behind it"); }
    my.bytes = my.is_set = 0; args = (u64)own; if (!able(d, args) || !other(d, &entry, &args, STAGE_RECOVERY) || strcmp(is.laid_what, "recovery.img")) { bad = 1; puts("WRONG: Recovery in place of it"); }
    /* ---- an image that lies in a folder itself ---- */
    is.version = now; SET("26C91", "26C91", 4, 0); plant(trees[2], "s2"); args = (u64)own; is.asked = 0; is.laid_what = "-"; if (!suited(d, &entry, &args, "volume") || is.asked || strcmp(is.laid_what, "-")) { bad = 1; puts("WRONG: a set of its own looks for another"); }
    if (!bad) puts("fine");
    return bad;
}
