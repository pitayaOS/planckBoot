/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0 */
#ifndef FAT_H
#define FAT_H
#include "disk.h"
enum { FAT_READ = -1, FAT_NONE = -2, FAT_DAMAGED = -3, FAT_NO_FILE = -4, FAT_TOO_LONG = -5 };
/* A small file in the root folder of the FAT16 or FAT32 file system that starts at the byte `start`, in a partition of `size` bytes. `name`: its 11 letters as in the folder, "PLANCK  TXT", or, of another length, its long name, "brcmfmac43455-sdio.bin": printable ASCII, at most 64 letters, large and small ones are the same.
 * An answer of 11 letters is always the short one. Its length, at most `room`, or one of the above. FAT_NO_FILE only if the whole folder was read and it is not there. `block`: 4096 bytes, aligned. */
int fat_file(struct disk disk, u64 start, u64 size, const char *name, u8 *to, u32 room, u8 *block);
#endif
