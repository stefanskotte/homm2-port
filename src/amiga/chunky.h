/* The RTG build's drawing into chunky surfaces (one byte per pixel, palette indices, rows pitch
 * bytes apart) in fast RAM: the sprites of the RTG banks (their per-row runs, docs/rtg.md and
 * src/conv/planar.h chunky_put_sprite), clipped, mirrored or not; shadow and light pixels go
 * through the original transform tables (src/common/xform.h). */
#ifndef H2_CHUNKY_H
#define H2_CHUNKY_H

#include <exec/types.h>

#include "assets.h"

typedef struct {
    UBYTE *base; /* pixel (0, 0) */
    ULONG pitch;
    WORD w, h;
} Chunky;

typedef struct {
    WORD x0, y0, x1, y1; /* half open */
} CkClip;

/* Sprite r with its top left at (x, y) (offsets not added), clipped to c (NULL: the surface);
 * mirror: drawn left-right reversed (its top left still at x). */
void ck_sprite(const Chunky *s, const CkClip *c, const SpriteRec *r, WORD x, WORD y, BOOL mirror);
/* The same, only its opaque pixels (CK_IMAGE), only its transform pixels (CK_XFORM: shadows,
 * light), or both. */
#define CK_IMAGE 1
#define CK_XFORM 2
void ck_sprite_part(const Chunky *s, const CkClip *c, const SpriteRec *r, WORD x, WORD y, BOOL mirror, UBYTE what);
/* The same with every opaque pixel turned into colour (a silhouette). */
void ck_sprite_colour(const Chunky *s, const CkClip *c, const SpriteRec *r, WORD x, WORD y, BOOL mirror, UBYTE colour);
/* What lies under the sprite's opaque pixels through transform table t (2..9). */
void ck_sprite_shade(const Chunky *s, const CkClip *c, const SpriteRec *r, WORD x, WORD y, BOOL mirror, UBYTE t);
/* Its opaque pixels through map (NULL: as they are), only where the 4 x 4 ordered dither lets
 * level (0..16) through (16: all), at sprite pixel (u, v) as drawn; xforms: its transform pixels
 * too (all of them). The battle's unit effects (fade, tint, stone). */
void ck_sprite_fx(const Chunky *s, const CkClip *c, const SpriteRec *r, WORD x, WORD y, BOOL mirror, const UBYTE *map,
                  UBYTE level, BOOL xforms);
/* A w x h picture as runs (the RTG sprite format, docs/rtg.md): kind[] 0 clear, 1 opaque (pix[]
 * its colour), 2..9 a transform of that type (pix[] unused). Into out (NULL: only counted);
 * returns the length in bytes. */
ULONG ck_encode(const UBYTE *pix, const UBYTE *kind, UWORD w, UWORD h, UBYTE *out);
/* Whether pixel (u, v) of sprite r is drawn (opaque or a transform), unmirrored. */
BOOL ck_sprite_hit(const SpriteRec *r, WORD u, WORD v);
void ck_fill(const Chunky *s, WORD x, WORD y, WORD w, WORD h, UBYTE colour);
/* w x h pixels from (sx, sy) of src to (dx, dy) of dst (clipped to both). */
void ck_copy(const Chunky *dst, WORD dx, WORD dy, const Chunky *src, WORD sx, WORD sy, WORD w, WORD h);
/* (x, y, w, h) through transform table t (2 strong darkening .. 5, 6..9 lightening). */
void ck_transform(const Chunky *s, WORD x, WORD y, WORD w, WORD h, UBYTE t);
/* (x, y, w, h) through the 256-byte table map. */
void ck_remap(const Chunky *s, WORD x, WORD y, WORD w, WORD h, const UBYTE *map);

#endif
