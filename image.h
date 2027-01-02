/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * image.h: recovery.img, the second file on FIRMWARE: another kernel collection, with the trees and arguments of Recovery and of the installer's second stage. pack.py writes it. macos.img is laid out by head.S before planckBoot runs; this one planckBoot lays over it, only if such a start is wanted.
 * A head of 64 bytes: "PLANCKRC", u32 form, pieces, gaps, CRC-32 of the head and the rows with zeros in this place, u64 entry, boot arguments, top (the end of what it takes), bytes of the file. Rows: pieces {to, from this head, size, crc}, gaps {from, to}, all u64. Sizes are multiples of 32 */
#ifndef IMAGE_H
#define IMAGE_H
#include "disk.h"
#define IMAGE_FORM 2u                           /* as FORM in pack.py. A planckBoot goes on reading each form that was ever published */
enum { IMAGE_NONE = -1, IMAGE_OLDER = -2, IMAGE_NEWER = -3, IMAGE_DAMAGED = -4, IMAGE_ROOM = -5 };
struct image { u32 pieces, gaps, bad, rows, skip, below; u64 entry, args, top; };                  /* bad: the first damaged piece, counted from 1; 0: the head. rows: where the table of the pieces begins; skip, below: pieces and gaps at its beginning that are not laid out */
/* Looks at all of it, every sum included, and changes nothing. `file`: aligned to 32. All that it lays has to be in the memory from `low` to `high` */
int image_look(const u8 *file, u64 bytes, u64 low, u64 high, struct image *i);
/* The same for a complete macos.img, as the firmware loads it (head.S): of another set, for another version of macOS. The planckBoot in it is not laid out, as this one goes on, and has to be one that puts its words in the same places. IMAGE_OLDER: it is not */
#define IMAGE_AGREED "planckB2"                 /* at +0x18 of each planckBoot (launch.c), and AGREED in pack.py */
int image_whole(const u8 *file, u64 bytes, u64 low, u64 high, struct image *i);
const u8 *image_at(const u8 *file, const struct image *i, u64 address, u64 bytes);      /* after image_look() has said 0: what will lie at that address, still in the file; 0: not in one piece */
void image_lay(const u8 *file, const struct image *i, u64 away);                /* after image_look() has said 0. `away`: added to each address, 0 on a board */
#endif
