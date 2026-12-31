/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0 */
#ifndef APFS_H
#define APFS_H
#include "disk.h"

enum { APFS_OK, APFS_READ = -1, APFS_DAMAGED = -2, APFS_NONE = -3, APFS_UNKNOWN = -4, APFS_NO_VOLUME = -5, APFS_ENCRYPTED = -6, APFS_NOT_FOUND = -7, APFS_NO_FILE = -8, APFS_COMPRESSED = -9 };
const char *apfs_error(int error);

#define APFS_LEVELS 8                   /* of a tree; four hold more than any drive */
struct apfs_file { u64 stream, size; };
struct apfs {
    struct disk disk;
    u64 start, blocks, xid, objects;    /* first byte of the partition; blocks of the container; its newest transaction; the root of its object map */
    u64 volume_objects, files;          /* the volume's object map's root; its file tree's root, a virtual object */
    int folds;                          /* names: upper and lower case are the same */
    u32 levels, at[APFS_LEVELS];        /* where next() goes on in the file tree */
    u8 path[APFS_LEVELS][BLOCK] __attribute__((aligned(4096))), one[BLOCK] __attribute__((aligned(4096)));
};

int apfs_open(struct apfs *a, struct disk disk, u64 start);                     /* the container in the partition that starts at the byte `start` */
/* The first volume with that name (0: any), role (0: any) and group (16 bytes; 0: any) */
#define APFS_SYSTEM 1u
#define APFS_PREBOOT 0x10u
#define APFS_DATA 0x40u
int apfs_look(struct apfs *a, const char *volume, u32 role, const u8 *group);
int apfs_sealed(const struct apfs *a);                                          /* whether the volume that apfs_look() has just found carries a seal */
int apfs_locked(const struct apfs *a);                                          /* whether that volume is encrypted, so that macOS needs a password before it can use it */
int apfs_mount(struct apfs *a, const char *volume, u32 role);                   /* as it is now; no snapshot */
int apfs_find(struct apfs *a, const char *path, struct apfs_file *file);        /* a regular file; names of ASCII only; links are not followed */
/* Reads from `offset`, a multiple of 4096, into `to`, aligned to it. Only whole blocks: `bytes` is rounded up, and there must be room for that. */
int apfs_read(struct apfs *a, const struct apfs_file *file, u64 offset, void *to, u64 bytes);
#endif
