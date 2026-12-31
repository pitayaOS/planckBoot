/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * recovery.h: Apple's Recovery as a disk for the memory, from a partition of its own (type 50495245-434F-5645-5259-494D41474531). At its first byte: "PIRECOV1", then little-endian u64 bytes of the disk, u32 size of a piece (1048576), u32 number of pieces,
 * then one CRC-32 (IEEE, u32) for each piece, the last one over its real length. The disk itself begins at 1 MiB. recovery-part.py makes and checks such a partition */
#ifndef RECOVERY_H
#define RECOVERY_H
#include "disk.h"
enum { RECOVERY_READ = -1, RECOVERY_NONE = -2, RECOVERY_FORM = -3, RECOVERY_ROOM = -4, RECOVERY_DAMAGED = -5, RECOVERY_VOLUME = -6 };
enum { RECOVERY_PIECE = 0x100000, RECOVERY_PIECES = 2047, RECOVERY_TRIES = 4 };
struct recovery { u64 bytes; u32 pieces, again, piece, tries; };                /* again: reads that had to be repeated; piece: the one that it ended with */
/* The head of the partition at `start` with `size` bytes. `table`: 3 blocks of 4096, for the sums. 0, or one of the above */
int recovery_head(struct disk d, u64 start, u64 size, u8 *table, struct recovery *r);
/* The disk to `to` (aligned to 4096), where there is `room`; behind it zeros up to a page of 16 KiB. A piece whose sum is wrong is read again. `each` is told after every piece, or 0 */
int recovery_load(struct disk d, u64 start, const u8 *table, struct recovery *r, u64 to, u64 room, void (*each)(u32 done, u32 all));
/* The UUID of the volume in the disk that now lies at `at`, as text */
struct recovery_memory { u64 at, bytes; };                                      /* the context of a struct disk that is in the memory already */
int recovery_from_memory(void *memory, u64 byte, void *to, u64 bytes);
struct apfs; int recovery_volume(struct apfs *a, u64 at, u64 bytes, char uuid[37]);
#endif
