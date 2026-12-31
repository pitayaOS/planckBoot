/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * stage.h: what a start of the one image has to be, by the settings alone. No drive, no tree, nothing written: only bytes in, bytes out (test/stage.py) */
#ifndef STAGE_H
#define STAGE_H
#include "disk.h"
enum { STAGE_RECOVERY, STAGE_UPDATE, STAGE_FIRST, STAGE_MACOS, STAGE_STOP };    /* Apple's Recovery; the installer's second stage; the first start after it; macOS */
enum { STAGE_MOST = 3, STAGE_DEAD = 6, STAGE_RECOVERIES = 12 };                 /* starts that came to nothing, until Recovery comes in their place; whose kernel saved nothing at all, one behind the other, until it stops; of Recovery without the power off in between, until it stops */
struct stage {
    int kind, fresh;                    /* fresh: the kernel gets settings without a variable, else those of the bank `from` */
    u32 newest, generation, from;       /* the number of the bank in force, which the kernel is told whatever contents it gets: it writes the next one */
    u32 failed;                         /* attempts at this stage that the settings tell of */
    const char *why;                    /* what decided */
    char asked[24];                     /* the word with which macOS asks for Recovery (recovery-boot-mode), its letters alone; "": it does not */
    char mark[32], boot[128], alt[128]; /* of the bank in force: our own note (STAGE_NOTE), boot-volume, alt-boot-volume (or "::<group>", if only the installer's target is known); "" if not there */
};
/* Reads all banks. `bank`: 65536 bytes, the contents for the kernel afterwards; `spare`: as many. 0: chosen; -1: there is something in the chip, but no whole bank: nothing of it may be overwritten; -2: the chip does not read */
int stage_choose(int (*read)(u32 from, u8 *to, u32 bytes), u8 *bank, u8 *spare, struct stage *s);

/* The end of repeated failure. What is known of the starts just before this one comes from two places. The first: a record in the memory below the kernel's own, which outlives a reset, but not a cut of the power; it counts only if it is of the start right before this one, by the
 * count of the board's firmware (`count`, starts since the power came on; 0: it does not say, then only the settings' own story counts). The second, if that is gone: a note in the settings, which the kernel saves with everything else the first time that it writes:
 * "<stage meant><stage started> <count when that began> <count at that start> <image, 8 hexadecimal digits>" */
#define STAGE_NOTE "pi-loader-starts"
struct stage_past { int meant, started; u32 times, dead; };                     /* meant: -1, nothing is known; times: starts of the same kind, one behind the other; dead: starts, one behind the other, whose kernel saved nothing */
struct stage_record { u8 magic[8]; u32 count, generation, image, meant, started, times, dead, sum; };    /* image: a number of macos.img (pack.py). What another one did does not count: it may have been mended */
int stage_recall(const struct stage_record *r, u32 count, u32 generation, u32 image, struct stage_past *p);      /* 1: it is whole, and of the start before this one */
void stage_read_note(const char *mark, u32 count, u32 image, struct stage_past *p);
/* 1: the settings were saved in the start before this one, as far as can be told. The firmware counts some restarts twice, so one start that saved nothing may be none.
 * 0: more of them saved nothing, or nothing is known, as after the power was off */
int stage_next(const struct stage_past *p);
/* The stage to start: `wanted`, STAGE_RECOVERY in its place, or STAGE_STOP. `came`: starts that came to nothing; `now`: what the next start has to know */
int stage_limit(const struct stage_past *p, int wanted, u32 failed, u32 *came, struct stage_past *now);
void stage_record(const struct stage_past *now, u32 count, u32 generation, u32 image, struct stage_record *r);
void stage_note(const struct stage_past *now, u32 count, u32 image, char note[32]);        /* "" if the firmware does not count */

/* planck.txt on FIRMWARE: one line settings=chip or settings=partition, and besides it only empty ones and lines with #. 1: the chip; 2: the partition; -1: anything else */
int stage_config(const u8 *text, u32 size);
/* The text between <string> and </string> behind <key>name</key>, in a property list of text; its length, -1: not there */
int stage_string(const u8 *text, u32 size, const char *name, char *to, u32 room);
#endif
