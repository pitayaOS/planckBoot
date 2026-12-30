/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * partition.h: the partition PitayaNOR, which stands in for the flash chip if planck.txt says settings=partition. It is the chip byte by byte, 16 MiB, but for the last 8 KiB: there its mark lies twice, which says that it was laid out to the end, and whose it is.
 * It is read whole into the memory, and macOS's driver works on that copy. Nothing here writes to the drive, and nothing here takes the chip in its place */
#ifndef PARTITION_H
#define PARTITION_H
#include "disk.h"
#include "stage.h"
#define PARTITION_SIZE 0x1000000u
enum { PARTITION_OK, PARTITION_READ = -1, PARTITION_TABLE = -2, PARTITION_NONE = -3, PARTITION_MANY = -4, PARTITION_LENGTH = -5, PARTITION_START = -6, PARTITION_UNMARKED = -7, PARTITION_MARK_UNREAD = -8, PARTITION_NEWER = -9, PARTITION_CLASH = -10,
    PARTITION_OTHER = -11, PARTITION_FILLED = -12, PARTITION_ZEROS = -13, PARTITION_UNSURE = -14, PARTITION_FAILING = -15, PARTITION_BANKS = -16, PARTITION_STRANGE = -17, PARTITION_NAMELESS = -18, PARTITION_OWNER = -19, PARTITION_SECTORS = -20, PARTITION_LAST = -20 };
const char *partition_error(int error, const char **advice);                    /* for a person: what is wrong, and what helps */
struct partition {
    u64 start; u32 version, named;                                              /* named: it is this Pi's; else nobody's yet, and blank */
    u32 unread, settings, firmware, banks;                                             /* blocks of 4096 bytes that do not read: all, those among the settings, those of iBoot; and in which banks of the settings, a bit for each. ff stands for them in the memory */
    u8 disk[16], own[16], store[16], drive[40];                                 /* the table's number, the partition's, the store's from the mark; the drive's serial number, a text with zeros behind it */
};
/* The 16 bytes that stand for this Pi, of its serial number, 16 hexadecimal digits. If it is another kind of number: zeros, and PARTITION_OWNER */
int partition_owner(const u8 serial[32], u8 owner[16]);
int partition_find(struct disk d, u8 *block, struct partition *p);              /* in the table at the drive's start. `block`: 4096 bytes, aligned */
int partition_load(struct disk d, struct partition *p, const u8 owner[16], u8 *to);     /* judges the mark, then reads all to `to`, PARTITION_SIZE bytes, aligned to 4096 */
int partition_drive(struct partition *p, const u8 serial[20]);                  /* the drive's serial number as the drive gives it, with blanks behind it */
extern const u8 *partition_contents;                                            /* where it lies, once it is loaded; else 0 */
void partition_move(u8 *to);                                                    /* the copy goes to another place in the memory, aligned to 4096; both may lie over each other */
int partition_read(u32 from, u8 *to, u32 bytes);                                /* as nor_read() */
int partition_settings(const struct partition *p, u8 *bank, u8 *spare, struct stage *s);     /* stage_choose(), and what its answer means here */
int partition_iboot(u8 *block);                                                 /* 1: a copy of iBoot in it is whole, and iboot_approval() tells of that one from now on. `block`: 65536 bytes */
/* Apple's tree, from `tree` to `end`, for the store that was chosen; p = 0: the chip. The other one's node goes away. Answers the tree's new end; 0: it cannot be used, and why */
u8 *partition_tree(u8 *tree, u8 *end, const struct partition *p, const u8 owner[16], const char **why);
#endif
