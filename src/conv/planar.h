/* Chunky -> Amiga planar conversion for the 8-plane interleaved display.
 *
 * Interleaved layout: for each row, plane 0 words, plane 1 words, ... plane 7 words.
 * A sprite is drawn with one cookie-cut blit (A = mask, B = image, C/D = screen), so its
 * mask is stored interleaved too, repeated for every plane. Shadows are a separate
 * single-plane mask OR-ed into plane 7 (the shadow bit of the 128+128 palette). */
#ifndef H2_PLANAR_H
#define H2_PLANAR_H

#include <stdint.h>

#include "io.h"

#define NPLANES 8

static inline unsigned words_for(unsigned w) { return (w + 15) / 16; }

/* Append an interleaved 8-plane image of w*h chunky pixels (only where keep[] is
 * nonzero, else 0; keep may be NULL). Returns the offset in o where it starts. */
uint32_t planar_put_image(OutBuf *o, const uint8_t *pix, const uint8_t *keep, unsigned w, unsigned h);

/* Append an interleaved mask: bit set where sel[] == value, repeated for all planes
 * when interleaved != 0, else a single plane. */
uint32_t planar_put_mask(OutBuf *o, const uint8_t *sel, uint8_t value, unsigned w, unsigned h, int interleaved);

#endif
