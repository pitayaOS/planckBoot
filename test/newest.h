/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * newest.h: for tests that need the settings in force without the choice of a stage (that is stage.c's, see stage.py). 0; -1: no bank is whole; -2: the chip does not read */
static int newest(int (*read)(u32, u8 *, u32), u8 *bank, u32 *index, u32 *generation)
{
    int found = -1; u32 g; static u8 one[SETTINGS_BANK];
    for (u32 i = 0; i < SETTINGS_BANKS; i++) {
        const int r = settings_bank(read, i, one, &g); if (r < 0) return -2;
        if (r && (found < 0 || g >= *generation)) { found = i; *index = i; *generation = g; for (u32 k = 0; k < SETTINGS_BANK; k++) bank[k] = one[k]; }
    }
    return found < 0 ? -1 : 0;
}
