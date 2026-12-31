/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * contents-test <chip> <stage> <file to write>, for stage.py: contents() of one.c as it is (CONTENTS_PARTS): the settings that the kernel of a stage gets */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "../settings.h"
#include "../stage.h"
static struct { struct { u8 bank[SETTINGS_BANK]; } *s; } my; static u8 area[SETTINGS_BANKS * SETTINGS_BANK];
static int chip_read(u32 from, u8 *to, u32 bytes) { if (from < SETTINGS_FIRST || from + bytes > SETTINGS_FIRST + sizeof area) return -1; memcpy(to, area + (from - SETTINGS_FIRST), bytes); return 0; }
static void puts_(const char *s) { fputs(s, stderr); }
static void hex(const char *name, u64 v) { fprintf(stderr, "%s%llx", name, (unsigned long long)v); }
#include CONTENTS_PARTS
int main(int argc, char **argv)
{
    static u8 bank[SETTINGS_BANK], spare[SETTINGS_BANK]; struct stage s; my.s = (void *)bank; if (argc != 4) return 2;
    const int fd = open(argv[1], O_RDONLY); if (fd < 0 || pread(fd, area, sizeof area, SETTINGS_FIRST) != sizeof area || stage_choose(chip_read, bank, spare, &s)) return 2;
    contents(&s, argv[2][0] - '0', 1, ""); FILE *f = fopen(argv[3], "wb"); if (!f) return 2;
    fwrite(bank, 1, sizeof bank, f); return fclose(f) != 0;
}
