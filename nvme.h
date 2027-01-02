/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0 */
#ifndef NVME_H
#define NVME_H
#include "disk.h"

enum { NVME_OK, NVME_ABSENT = -1, NVME_SLOW = -2, NVME_FAILED = -3, NVME_FORM = -4 };
#define NVME_MEMORY (7 * BLOCK)         /* for queues and lists, aligned to 4096; the drive reaches it and everything it reads to at the processor's own addresses */
struct nvme {
    u64 registers; u8 *memory; u64 (*microseconds)(void);
    u32 stride, tail[2], head[2], phase[2], shift, largest, status, id;     /* two queues: commands to the controller, reads. `status`: of the last command that failed */
    u64 blocks;                                                             /* the drive's size, in blocks of 1 << shift bytes */
    u8 serial[20];                                                          /* its serial number as it gives it, letters with blanks behind them */
};
int nvme_start(struct nvme *n, u64 registers, void *memory, u64 (*microseconds)(void));
int nvme_read(void *nvme, u64 byte, void *to, u64 bytes);                   /* a struct disk's read() */
/* The only write in planckBoot, a struct hibernate's write(): an image of macOS's memory is marked as used, and that is on the drive for good. It reads the block at `byte` once more, and writes only if an image waits there and `from` differs from it in nothing but the mark */
int nvme_used(void *nvme, u64 byte, const void *from);
int nvme_stop(struct nvme *n);                                              /* tells the drive to finish, and turns the controller off: from then on it touches no memory */

/* The first byte of the `skip`-th partition, from 0, of a type (16 bytes as on the disk); 0: none, or no sound table */
u64 gpt_find(struct disk disk, const u8 *type, u32 skip, u8 *block);
extern const u8 gpt_apfs[16], gpt_efi[16], gpt_isc[16];
extern const u8 gpt_recovery[16];
extern u64 gpt_bytes;
/* Why gpt_find() has found nothing. NONE: no such table at all, as on a card with Linux, or a blank drive; WHOLE: a sound one without that partition; LARGE: one for sectors of 4096 bytes, which nothing here can use */
enum { GPT_NONE, GPT_WHOLE, GPT_DAMAGED, GPT_LARGE, GPT_UNREAD };
int gpt_look(struct disk disk, u8 *block);
#endif
