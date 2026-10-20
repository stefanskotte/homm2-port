#include "rnd.h"

uint32_t rnd_next(uint32_t *s)
{
    uint32_t x = *s ? *s : 0x9E3779B9u;

    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

uint32_t rnd_range(uint32_t *s, uint32_t lo, uint32_t hi)
{
    uint32_t span;

    if (lo > hi) {
        uint32_t t = lo;
        lo = hi;
        hi = t;
    }
    span = hi - lo + 1; /* 0 means the full 32-bit range */
    return span ? lo + rnd_next(s) % span : rnd_next(s);
}
