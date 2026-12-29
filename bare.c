/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * bare.c: the functions that the compiler calls by itself, also without a library. Byte by byte: with the MMU off no access may be unaligned, and nothing large goes through here */
void *memset(void *to, int v, unsigned long n) { volatile unsigned char *t = to; while (n--) *t++ = v; return to; }
void *memcpy(void *to, const void *from, unsigned long n) { volatile unsigned char *t = to; const unsigned char *f = from; while (n--) *t++ = *f++; return to; }
