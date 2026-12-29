/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * machine.c: which machine this is for Apple's software: unique-chip-id, a Mac's ECID. Apple gives its approval for one such number, so it must stay the same
 * from the first start of the installer on. SHA-256: FIPS 180-4 */
#include "machine.h"

u64 machine_own_id(const u8 *serial)
{
    static const char label[] = "unique-chip-id of a board, 1"; u8 text[sizeof label + 32], hash[32]; u32 n = 0;
    for (; n < sizeof label; n++) text[n] = label[n];                           /* with its zero */
    for (u32 i = 0; i < 32 && serial[i]; i++) text[n++] = serial[i] >= 'A' && serial[i] <= 'Z' ? serial[i] + 32 : serial[i];
    sha256(text, n, hash); return le64(hash);
}

int ticket_id(const u8 *t, u32 size, u64 *id)
{
    int found = 0;
    for (u32 i = 0; i + 6 < size; i++) {                                        /* "ECID", then an INTEGER */
        if (t[i] != 'E' || t[i + 1] != 'C' || t[i + 2] != 'I' || t[i + 3] != 'D' || t[i + 4] != 2) continue;
        const u32 n = t[i + 5]; u64 v = 0; if (!n || n > 9 || n > size - i - 6 || (n == 9 && t[i + 6])) return -1;
        for (u32 k = 0; k < n; k++) v = v << 8 | t[i + 6 + k];
        if (found && v != *id) return -1;
        *id = v; found = 1;
    }
    return found ? 0 : -1;
}

int ticket_nonce(const u8 *t, u32 size, const u8 hash[48])
{
    int found = 0;
    for (u32 i = 0; i + 6 < size; i++) {                                        /* "BNCH", then an OCTET STRING */
        if (t[i] != 'B' || t[i + 1] != 'N' || t[i + 2] != 'C' || t[i + 3] != 'H' || t[i + 4] != 4) continue;
        const u32 n = t[i + 5]; if (n < 20 || n > 48 || n > size - i - 6) return -1;
        for (u32 k = 0; k < n; k++) if (t[i + 6 + k] != hash[k]) return -1;
        found = 1;
    }
    return found ? 0 : -1;
}

#define ROR(x, n) ((x) >> (n) | (x) << (32 - (n)))
void sha256(const u8 *data, u64 size, u8 out[32])
{
    static const u32 k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };
    u32 h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 }, w[64];
    const u64 end = (size + 9 + 63) / 64 * 64;
    for (u64 at = 0; at < end; at += 64) {
        for (u32 i = 0; i < 16; i++) { u32 v = 0; for (u64 j = at + 4 * i; j < at + 4 * i + 4; j++) v = v << 8 | (j < size ? data[j] : j == size ? 0x80 : 0); w[i] = v; }
        if (at + 64 == end) { w[14] = size * 8 >> 32; w[15] = size * 8; }
        for (int i = 16; i < 64; i++) w[i] = (ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ w[i - 2] >> 10) + w[i - 7] + (ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 16];
        u32 s[8]; for (int i = 0; i < 8; i++) s[i] = h[i];
        for (int i = 0; i < 64; i++) {
            const u32 x = s[7] + (ROR(s[4], 6) ^ ROR(s[4], 11) ^ ROR(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[i] + w[i], y = (ROR(s[0], 2) ^ ROR(s[0], 13) ^ ROR(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
            for (int j = 7; j; j--) s[j] = s[j - 1];
            s[4] += x; s[0] = x + y;
        }
        for (int i = 0; i < 8; i++) h[i] += s[i];
    }
    for (int i = 0; i < 32; i++) out[i] = h[i / 4] >> (24 - 8 * (i % 4));
}
