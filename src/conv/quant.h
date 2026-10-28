/* Reduces the game's 256-colour palette to the Amiga "128 + 128 shadow" layout.
 *
 * New palette layout:
 *   0          black
 *   1..17      the 17 colour-cycling entries, copied exactly (cycled at runtime)
 *   18..127    110 colours chosen by weighted k-means over the art's colour usage
 *              (fewer when entries are reserved: see quant_build)
 *   128..255   entry i-128, darkened the way the original shadow transform does it
 * A shadow is then just bit 7 set: a single-bitplane OR blit into plane 7. */
#ifndef H2_QUANT_H
#define H2_QUANT_H

#include <stdint.h>

#define Q_FIRST_CYCLE 1
#define Q_NUM_CYCLE 17
#define Q_FIRST_FREE (Q_FIRST_CYCLE + Q_NUM_CYCLE)
#define Q_BASE 128

typedef struct {
    uint8_t rgb[256][3]; /* 8-bit RGB of the new palette */
    uint8_t map[256];    /* original index -> new index (0..127) */
    double mean_err, max_err;
} Quant;

/* Cycling ranges of the original palette: {start, length, forward}. */
extern const uint8_t q_cycle_sets[4][3];

/* pal6: original palette (768 bytes, 6-bit components).
 * hist: how often each original index is used by the art.
 * dark: original strong-darkening transform (orig index -> orig index), or NULL to
 *       approximate it by halving the colour.
 * reserve: base entries kept out of the art at the top (128 - reserve .. 127), and with them
 *       their shadows (256 - reserve .. 255): the sprite panel's colours go there. */
void quant_build(const uint8_t *pal6, const uint32_t hist[256], const uint8_t *dark, int reserve, Quant *q);

/* The RTG target's "quantisation": the original palette as it is (map the identity). */
void quant_identity(const uint8_t *pal6, Quant *q);
/* Original palette entry i is one of the colour-cycling entries (q_cycle_sets). */
int quant_is_cycle(int i);

#endif
