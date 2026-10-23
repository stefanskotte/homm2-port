/* 8 chunky pixels <-> 8 plane bytes by an 8x8 bit matrix transpose (Hacker's Delight
 * transpose8): a few shifts and masks on two longwords instead of 64 single-bit steps.
 * HoMM2 for Amiga, GPL-2.0-or-later. */
#ifndef H2_C2P_H
#define H2_C2P_H

#include <exec/types.h>

/* Byte i of x:y (x first, most significant first) is row i, bit 7 - j its column j; out,
 * rows and columns swapped. */
static inline void transpose8(ULONG *px, ULONG *py)
{
    ULONG x = *px, y = *py, t;
    t = (x ^ (x >> 7)) & 0x00AA00AAUL, x = x ^ t ^ (t << 7);
    t = (y ^ (y >> 7)) & 0x00AA00AAUL, y = y ^ t ^ (t << 7);
    t = (x ^ (x >> 14)) & 0x0000CCCCUL, x = x ^ t ^ (t << 14);
    t = (y ^ (y >> 14)) & 0x0000CCCCUL, y = y ^ t ^ (t << 14);
    t = (x & 0xF0F0F0F0UL) | ((y >> 4) & 0x0F0F0F0FUL);
    y = ((x << 4) & 0xF0F0F0F0UL) | (y & 0x0F0F0F0FUL);
    *px = t, *py = y;
}

/* Chunky pixels c[0..7] (pixel 0 leftmost) to the 8 plane bytes pb[0..7]. */
static inline void c2p8(const UBYTE c[8], UBYTE pb[8])
{
    ULONG x = ((ULONG)c[0] << 24) | ((ULONG)c[1] << 16) | ((ULONG)c[2] << 8) | c[3];
    ULONG y = ((ULONG)c[4] << 24) | ((ULONG)c[5] << 16) | ((ULONG)c[6] << 8) | c[7];
    transpose8(&x, &y);
    pb[7] = (UBYTE)(x >> 24), pb[6] = (UBYTE)(x >> 16), pb[5] = (UBYTE)(x >> 8), pb[4] = (UBYTE)x;
    pb[3] = (UBYTE)(y >> 24), pb[2] = (UBYTE)(y >> 16), pb[1] = (UBYTE)(y >> 8), pb[0] = (UBYTE)y;
}

#endif
