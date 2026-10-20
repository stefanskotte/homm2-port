/* The game's random numbers: a 32-bit xorshift generator (Marsaglia, "Xorshift RNGs", 2003,
 * shifts 13/17/5, period 2^32 - 1) whose whole state is one uint32_t the caller owns, so that
 * a saved game or a replay can reproduce every draw.
 *
 * fheroes2 uses std::mt19937 / PCG32 (engine/rand.cpp); we do not reproduce its sequences, only
 * the ranges and distributions of the draws. */
#ifndef H2_RND_H
#define H2_RND_H

#include <stdint.h>

/* Next 32-bit value; advances *s. A zero state (never reached by xorshift itself) is replaced
 * by a fixed non-zero one, so any seed works. */
uint32_t rnd_next(uint32_t *s);

/* Uniform-ish value in [lo, hi], both inclusive (lo > hi is swapped, as fheroes2 Rand::Get
 * does). Reduced by modulo: the bias is below 2^-16 for the small ranges the game uses. */
uint32_t rnd_range(uint32_t *s, uint32_t lo, uint32_t hi);

#endif
