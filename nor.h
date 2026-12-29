/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0 */
#ifndef NOR_H
#define NOR_H
#include "disk.h"
enum { NOR_OK, NOR_NO_CONTROLLER = -1, NOR_STUCK = -2, NOR_NO_CHIP = -3 };
/* `rp1`: where the processor sees RP1's registers. Pins 8 to 11 become the chip's; the controller stays off between two reads */
int nor_start(u64 rp1, u64 (*microseconds)(void), u32 *identity);
int nor_read(u32 from, u8 *to, u32 bytes);
#endif
