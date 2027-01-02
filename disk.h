/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * disk.h: what the loader's parts for the drive share. No library, no allocation. The loader runs with the MMU off, where an access that is not
 * aligned faults: numbers in structures from the drive are read byte by byte (le16, le32, le64). */
#ifndef DISK_H
#define DISK_H
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long u64;
#define BLOCK 4096u

/* Reads whole blocks of 4096 bytes: `bytes` is a multiple of it, `to` is aligned to it. `byte`: as well, or at least a multiple of the drive's own sectors, as a file begins where its file system puts it. 0: read; anything else: not. */
struct disk { int (*read)(void *context, u64 byte, void *to, u64 bytes); void *context; };

static inline u32 le16(const u8 *p) { return p[0] | (u32)p[1] << 8; }
static inline u32 le32(const u8 *p) { return le16(p) | le16(p + 2) << 16; }
static inline u64 le64(const u8 *p) { return le32(p) | (u64)le32(p + 4) << 32; }
#endif
