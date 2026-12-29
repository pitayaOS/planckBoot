/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0 */
#ifndef MACHINE_H
#define MACHINE_H
#include "disk.h"
/* unique-chip-id: a fingerprint of the board's serial number (in small letters), always the same for a board. NEVER change how it is made: every board would get another ID, and with it another keychain folder */
u64 machine_own_id(const u8 *serial);
/* The number ECID for which Apple's approval was given; -1: it names none, or two different ones */
int ticket_id(const u8 *ticket, u32 size, u64 *id);
/* Whether the approval was given for this one-time number: its property BNCH is the beginning of the number's SHA-384. `hash`: that. 0: yes */
int ticket_nonce(const u8 *ticket, u32 size, const u8 hash[48]);
void sha256(const u8 *data, u64 size, u8 out[32]);
#endif
