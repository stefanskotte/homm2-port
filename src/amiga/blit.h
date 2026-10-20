/* Direct blitter primitives for the 8-plane interleaved AGA display.
 *
 * Call blit_begin() before and blit_end() after a batch: they own the blitter through
 * graphics.library, so the OS is never locked out for long. Every primitive waits for the
 * previous blit only right before it touches the blitter registers, so the CPU prepares
 * the next blit while the current one runs. */
#ifndef H2_BLIT_H
#define H2_BLIT_H

#include <exec/types.h>

#define NPLANES 8

/* Interleaved destination: row y of plane p starts at base + y*line_bytes + p*plane_bytes. */
typedef struct {
    UBYTE *base;
    UWORD plane_bytes; /* bytes in one plane row */
    UWORD line_bytes;  /* plane_bytes * NPLANES */
} Target;

/* Clip rectangle, half-open. x0 and x1 must be multiples of 16 and x0 >= 16. */
typedef struct {
    WORD x0, y0, x1, y1;
} Clip;

void blit_begin(BOOL hog);
void blit_end(void);
void blit_wait(void);

/* Opaque 32x32 interleaved tile at a word-aligned x. */
void blit_tile(const Target *t, WORD x, WORD y, const UWORD *tile);
/* The same done by the CPU, e.g. straight from fast RAM. */
void cpu_tile(const Target *t, WORD x, WORD y, const UWORD *tile);

/* Masked sprite: img and mask are interleaved, w x h pixels, (w+15)/16 words per plane row. */
void blit_sprite(const Target *t, WORD x, WORD y, UWORD w, UWORD h, const UWORD *img, const UWORD *mask,
                 const Clip *c);
/* Shadow: single-plane mask OR-ed into plane 7. */
void blit_shadow(const Target *t, WORD x, WORD y, UWORD w, UWORD h, const UWORD *mask, const Clip *c);

/* Fill a word-aligned rectangle of all planes with colour 0. */
void blit_clear(const Target *t, WORD x, WORD y, UWORD w, UWORD h);
/* Copy a word-aligned rectangle of all planes inside the target (scrolling). */
void blit_copy(const Target *t, WORD sx, WORD sy, WORD dx, WORD dy, UWORD w, UWORD h);

#endif
