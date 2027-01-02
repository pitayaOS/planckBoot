/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0 */
#ifndef SETTINGS_H
#define SETTINGS_H
#include "disk.h"
#define SETTINGS_FIRST 0x700000u                /* a real Mac's place and sizes, and our tree's */
#define SETTINGS_BANK 0x10000u
#define SETTINGS_BANKS 16u
/* A variable's text, at most `room` with the zero; its length, or -1. Not for values with bytes that need to be written in another way */
int settings_text(const u8 *bank, const char *name, char *to, u32 room);
/* A variable's bytes, whatever they are; their number, or -1 if it is not there or longer than `room` */
int settings_bytes(const u8 *bank, const char *name, u8 *to, u32 room);
/* Whether there is a variable of that name, whatever is in it */
int settings_there(const u8 *bank, const char *name);
/* Takes a variable out of the bank, which stays whole; how many there were. The chip is not touched: the kernel writes the bank, without it, the next time that it writes anything */
int settings_drop(u8 *bank, const char *name);
/* The board's own serial number from the firmware's (flattened) tree, the root's property serial-number: 8 to 20 letters and digits, the rest of the 32 bytes
 * zero. Its length, or -1. `room`: how far the tree may be read. The number is never printed. */
int board_serial(const u8 *fdt, u32 room, u8 out[32]);
/* The address of its network connector, from the firmware's node ethernet@...: 0, or -1 if it has none that can be one device's. Never printed, too. */
int board_address(const u8 *fdt, u32 room, u8 out[6]);
/* The fingerprint of the approval that the iBoot in force on the chip carries: of the two copies the one whose header has the higher number, as Apple's flasher
 * writes them. `block`: 65536 bytes. -1: there is none that is whole; -2: the chip does not read */
int iboot_approval(int (*read)(u32 from, u8 *to, u32 bytes), u8 *block, u8 hash[48], u32 *generation);
void sha384(const u8 *data, u64 size, u8 out[48]);
int settings_bank(int (*read)(u32 from, u8 *to, u32 bytes), u32 i, u8 *bank, u32 *generation);      /* one bank: 1 if it is whole, 0 if not after three tries; -2: the chip does not read */
void settings_fresh(u8 *bank);                                                                      /* a whole bank with no variable in it, generation 0, as the kernel takes it for a new machine */
int settings_take(u8 *bank, const u8 *from, const char *name);                                       /* a variable as another bank has it, whatever its bytes, into the part of the same name (common, system), in place of one that is there. 0: done; -1: it is not in `from`, or there is no room */
int settings_put(u8 *bank, const char *name, const char *value);                                    /* a variable of printable letters, in place of one with that name; -1: no room */
const u8 *fdt_value(const u8 *fdt, u32 room, const char *in, const char *want, u32 most, u32 *length);
#endif
