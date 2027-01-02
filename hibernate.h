/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * hibernate.h: iBoot's part in Apple's hibernation. macOS has written its memory into a file and switched the machine off; the setting boot-image says where on the drive that file begins. The part of it that the kernel needs to go on is read, checked and put back, and the kernel is entered where the image says. The image's form is XNU's (IOHibernatePrivate.h, CREDITS.md).
 * An image is good for one time: the file systems on the drive go on from there, and a second start from it would destroy them. So it is marked as used before anything of it runs, and also if it is not taken. */
#ifndef HIBERNATE_H
#define HIBERNATE_H
#include "disk.h"
#define HIBERNATE_WORK 0x100000u                /* bytes for hibernate.c itself: two blocks, and a bit for each page of the memory */
#define HIBERNATE_SIGNATURE 88u                 /* where the signature is in the first block, and its two values: an image that waits, and one that is used or was never finished */
#define HIBERNATE_WAITS 0x73696d65u
#define HIBERNATE_USED 0x7a7a7a7au

/* READY: all is right, and the image is marked as used. NONE: there is no image that waits. REFUSED: it is not taken, and marked as used. STAYS: it is not taken, but could not be marked, or its first block does not read, so that nobody knows whether it waits. Then NOTHING may start from this drive */
enum { HIBERNATE_READY, HIBERNATE_NONE, HIBERNATE_REFUSED, HIBERNATE_STAYS };
struct hibernate_room { u64 from, to; };
struct hibernate_bank { u32 first, last; const volatile u32 *map; volatile u32 *left; };
struct hibernate {
    struct disk disk; u64 bytes;                /* the drive, and its size */
    int (*write)(void *context, u64 byte, const void *from);        /* one block, and until it lies on the drive for good. 0: done. Without this function no image is taken. `context` is the disk's */
    struct hibernate_room room[2], own[2];      /* room: memory in which nobody has anything, for the image. own: the loader's, and nothing goes there */
    u64 low, high;                              /* the memory in which the kernel's pieces may lie */
    u64 away;                                   /* added to each address, 0 on a board */
    u8 *work;                                   /* HIBERNATE_WORK bytes, aligned to BLOCK */
    u64 (*counter)(void);                       /* the system counter, which the kernel reads too */
    /* answers */
    const char *why;                            /* what was wrong */
    u64 entry, size; u32 page, conflicts;       /* where the kernel is entered, and with which number: the page of the image's head. conflicts: pages that the kernel first has to put aside, as the image lies on them */
    int marked;                                 /* the entry's page has the mark for EL2 (leave.S) */
    /* hibernate.c's own */
    struct hibernate_bank bank[4]; u32 banks;
    struct { u64 to, bytes; } piece[10]; u64 pieces;
};
/* `where`: boot-image. `other`: 0, or why this start is not for the image. Up to its answer nothing is written but the rooms, `work` and the image's mark */
int hibernate(struct hibernate *h, const char *where, const char *other);
void hibernate_lay(const struct hibernate *h);  /* after READY: the kernel's pieces to their places. What lay there is lost. Then the caller goes to `entry` */
int hibernate_unwanted(const u8 *arguments);    /* 1: boot-image=0 is among the boot arguments */
#endif
