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

/* The RTG target's sprite (docs/rtg.md): per row, runs of { u8 skip, u8 n, ... } up to a skip
 * byte of 0xFF: skip transparent pixels, then n < 0x80: n pixel bytes follow; n >= 0x80: n - 0x80
 * pixels transformed through table t - 2 of xform.h, one byte t follows. kind[] is PX_*, pix[]
 * the palette index where opaque and the transform where PX_SHADOW (icn.h). Returns the offset
 * in o where it starts. (An RTG bank record's mask field holds the runs' length in bytes.) */
uint32_t chunky_put_sprite(OutBuf *o, const uint8_t *pix, const uint8_t *kind, unsigned w, unsigned h);

#endif
