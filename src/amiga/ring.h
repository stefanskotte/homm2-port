/* The scrolling map buffer: 8 separate bitplanes, each a linear ring of RING_ROWS rows of
 * RING_W bytes, so the display can scroll in hardware in both directions forever.
 *
 * Map pixel (x, y) lives at byte (y * RING_W + x / 8) mod RING_N of every plane. Any window
 * of 704 x RING_ROWS map pixels is free of aliases, so it can be held at once: scrolling
 * right reuses the bytes of the column that left on the left (one row down), scrolling
 * down reuses the rows that left at the top. A display line that crosses the end of the ring
 * reads on into a guard area that mirrors the start; the copper then moves the pointers back
 * by RING_N for the following lines. Every blit that touches the start or crosses the end is
 * done twice (at +-RING_N) so the guard areas stay in step.
 *
 * Each plane, guards included, stays inside one 64 KB page, so the copper only has to
 * rewrite the low pointer words at the wrap: 8 MOVEs fit into the horizontal blank. */
#ifndef H2_RING_H
#define H2_RING_H

#include <exec/types.h>

#define RING_W 88    /* bytes per row: 704 pixels, one 64-pixel fetch block more than the view */
#define RING_PX (RING_W * 8)
#define RING_ROWS 528 /* 480 visible lines + room to draw ahead */
#ifdef H2_RTG
/* RTG: one chunky ring in fast RAM, a byte per pixel: map pixel (x, y) at (y * RING_PX + x) mod
 * RING_N. What changes in it is noted (ring_dirty) for the screen on the card. */
#define RING_N ((ULONG)RING_PX * RING_ROWS)
#else
#define RING_N ((ULONG)RING_W * RING_ROWS)
#endif
#define RING_MAX_H 50 /* tallest sprite part */
#define RING_GUARD ((RING_MAX_H + 3) * RING_W)
#define RING_PLANE (RING_GUARD + RING_N + RING_GUARD)

/* The CPU's writes keep a copy of the ring in fast RAM, the mirror (RING_N bytes per plane, no
 * guards): a write compares with it and only what changed goes to chip RAM, the slow part on
 * a 68030 (an animation tick or a hero's step changes a few longwords of each tile it puts
 * again); reads come from it too. The blitter's writes (BLITSTRIPS) do not keep it: the first
 * blit switches it off for good. */
#define RING_DIRTY_MAX 32
typedef struct {
    WORD x0, y0, x1, y1;
} RClip;

typedef struct {
    UBYTE *mem;
    ULONG memsize;
    UBYTE *plane[8]; /* logical byte 0 of each plane (the front guard lies below it) */
    ULONG blits;
    UBYTE *mirror;   /* 8 x RING_N bytes in fast RAM, NULL: none (no memory, or blits done) */
    ULONG chip_writes; /* longwords and words written to chip RAM (statistics) */
#ifdef H2_RTG
    RClip dirty[RING_DIRTY_MAX]; /* changed since ring_flush (map pixels) */
    UWORD ndirty;
#endif
} Ring;

/* (RClip: a clip rectangle in map pixels, half-open; x0 and x1 multiples of 16.) */

BOOL ring_alloc(Ring *r);
void ring_free(Ring *r);

/* Byte offset of map pixel (x, y) in every plane, in [0, RING_N) (RTG: of the pixel). */
static inline ULONG ring_addr(LONG x, LONG y)
{
#ifdef H2_RTG
    LONG a = (y * RING_PX + x) % (LONG)RING_N;
#else
    LONG a = (y * RING_W + (x >> 3)) % (LONG)RING_N;
#endif
    return (ULONG)(a < 0 ? a + (LONG)RING_N : a);
}

#ifdef H2_RTG
/* The rectangle (map pixels) changed in the ring (ring_put_comp and the others note it). */
void ring_dirty(Ring *r, LONG x0, LONG y0, LONG x1, LONG y1);
/* The changed rectangles inside view [vx, vx + w) x [vy, vy + h) written to the screen there
 * (top left at screen (0, 0)), the list emptied. */
void ring_flush(Ring *r, LONG vx, LONG vy, WORD w, WORD h);
/* Map rectangle (mx, my, w, h) from the ring to the screen at (sx, sy). */
void ring_to_screen(Ring *r, LONG mx, LONG my, WORD sx, WORD sy, WORD w, WORD h);
#endif

/* Opaque 32x32 interleaved tile at a tile-aligned map position, clipped to c. */
void ring_tile(Ring *r, WORD x, WORD y, const UWORD *tile, const RClip *c);
/* Colour 0 over the clip rectangle (outside the map). */
void ring_clear(Ring *r, const RClip *c);
/* Masked sprite (interleaved image + one-plane mask, as in the .obj banks). */
void ring_sprite(Ring *r, WORD x, WORD y, UWORD w, UWORD h, const UWORD *img, const UWORD *mask, const RClip *c);
/* Copy a rectangle between the ring and a linear 8-plane bitmap (bpr bytes per row): map
 * pixel x a multiple of 8, wbytes bytes wide. to_ring FALSE reads the ring. RTG: lin[0] chunky,
 * wbytes pixels wide, any x. */
void ring_copy_rect(Ring *r, LONG x, LONG y, UWORD wbytes, UWORD h, UBYTE *const lin[8], UWORD bpr, BOOL to_ring);
/* Shadow: single-plane mask OR-ed into plane 7. */
void ring_shadow(Ring *r, WORD x, WORD y, UWORD w, UWORD h, const UWORD *mask, const RClip *c);

#endif
