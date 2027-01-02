/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0 */
#ifndef FAT_H
#define FAT_H
#include "disk.h"
enum { FAT_READ = -1, FAT_NONE = -2, FAT_DAMAGED = -3, FAT_NO_FILE = -4, FAT_TOO_LONG = -5, FAT_SCATTERED = -6, FAT_SMALL = -7 };
/* A `name` may have one folder before it, with a slash: "26C91/PASSWORDIMG". A folder's name has at most 8 letters and digits, large and small ones are the same; it is not there: FAT_NO_FILE. All else is as said here of the root folder */
/* A small file in the root folder of the FAT16 or FAT32 file system that starts at the byte `start`, in a partition of `size` bytes. `name`: its 11 letters as in the folder, "PLANCK  TXT", or, of another length, its long name, "brcmfmac43455-sdio.bin": printable ASCII, at most 64 letters, large and small ones are the same.
 * A name of 11 letters is always the short one. One that fits into eight letters and three has to be asked for so: macOS writes no long name for it, also if its letters are small. Its length, at most `room`, or one of the above. FAT_NO_FILE only if the whole folder was read and it is not there. `block`: 4096 bytes, aligned. */
int fat_file(struct disk disk, u64 start, u64 size, const char *name, u8 *to, u32 room, u8 *block);
/* The same for a large file. `to`: aligned to 4096, with room for `room` + 4096 bytes. The file begins at to + *shift, less than 4096 */
int fat_large(struct disk disk, u64 start, u64 size, const char *name, u8 *to, u32 room, u8 *block, u32 *shift);
/* A file of up to 4 GiB as a disk of its own, for what reads it piece by piece and checks each (recovery.h). FAT_SCATTERED: it lies in more than FAT_RUNS pieces; FAT_SMALL: the file system's clusters are smaller than 4096 bytes. 0: `r` can be read with fat_part() */
#ifdef FEW
enum { FAT_RUNS = 8 };                                                         /* a test */
#else
enum { FAT_RUNS = 1024 };
#endif
struct fat_runs { struct disk disk; u64 bytes, room; u32 runs; struct { u64 at, bytes; } run[FAT_RUNS]; };       /* bytes: its length; room: with the rest of its last cluster */
int fat_runs(struct disk disk, u64 start, u64 size, const char *name, u8 *block, struct fat_runs *r);
int fat_part(void *runs, u64 byte, void *to, u64 bytes);                        /* a struct disk's read(): all multiples of 4096 */
#endif
