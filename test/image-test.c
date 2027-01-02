/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * image-test, for pack-test.py: image-test <recovery.img> <low> <high> <file to write>     WHOLE=1: a complete macos.img, image_whole()
 *   its input, a line for each case: <n> <byte>:<value>...  the first n bytes of the file, with these bytes changed. `sum`: and with a new sum in the head. Answers for each: image_look()'s word, the piece; for the first line, if it is right, the memory from low to top goes to the file */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../image.h"
static u32 plain(u32 c, const u8 *b, u64 n) { while (n--) { c ^= *b++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xedb88320 : 0); } return c; }
int main(int argc, char **argv)
{
    if (argc != 5) return 2;
    FILE *f = fopen(argv[1], "rb"); if (!f) return 2; fseek(f, 0, SEEK_END); const u64 size = ftell(f), low = strtoul(argv[2], 0, 0), high = strtoul(argv[3], 0, 0); rewind(f); u8 *const whole = malloc(size); if (fread(whole, 1, size, f) != size) return 2; fclose(f);
    u64 found = 0; static char line[100000]; for (int n = 0; fgets(line, sizeof line, stdin); n++) {
        char *w = strtok(line, " \n"); const u64 most = strtoul(w, 0, 0); void *v; if (posix_memalign(&v, 4096, most ? most : 1)) return 2;
        u8 *const b = v; memset(b, 0, most); memcpy(b, whole, most < size ? most : size); int anew = 0;                              /* exactly so much, so that an access behind it is seen */
        for (; (w = strtok(0, " \n"));) { char *const c = strchr(w, ':'); if (!c) anew = 1; else if (strtoul(w, 0, 0) < most) b[strtoul(w, 0, 0)] = strtoul(c + 1, 0, 0); }
        if (anew) { const u64 all = 64 + 32ul * le32(b + 12) + 16ul * le32(b + 16); memset(b + 20, 0, 4); const u32 s = ~plain(~0u, b, all < most ? all : most); for (int i = 0; i < 4; i++) b[20 + i] = s >> 8 * i; }
        struct image i; memset(&i, 0, sizeof i); const int r = (getenv("WHOLE") ? image_whole : image_look)(b, most, low, high, &i); printf("%d %u %lx %lx %lx\n", r, i.bad, i.entry, i.args, i.top);
        if (!n && !r) { const u64 room = i.top - low; if (posix_memalign(&v, 16384, room)) return 2; memset(v, 0xee, room); image_lay(b, &i, (u64)v - low); for (u64 a = 0; a + 64 <= room; a += 32) { const u8 *const p = image_at(b, &i, low + a, 64); if (p && memcmp(p, (u8 *)v + a, 64)) { printf("image_at differs\n"); return 3; } found += p != 0; } if (!found || image_at(b, &i, i.top, 32) || image_at(b, &i, low - 32, 32) || !image_at(b, &i, i.args, 64)) { printf("image_at is wrong\n"); return 3; } FILE *o = fopen(argv[4], "wb"); if (!o || fwrite(v, 1, room, o) != room) return 2; fclose(o); free(v); }
        free(b);
    }
    free(whole); return 0;
}
