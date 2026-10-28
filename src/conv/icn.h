/* Decoder for ICN sprite collections.
 *
 * ICN layout (little-endian): u16 count; u32 total data size; count x 13-byte headers
 * {s16 offsetX, s16 offsetY, u16 width, u16 height, u8 flags, u32 dataOffset} followed by
 * RLE data. flags bit 0x20 marks a monochrome sprite; the low 5 bits are the adventure
 * map animation frame count. The RLE opcodes are documented in icn.c. */
#ifndef H2_ICN_H
#define H2_ICN_H

#include <stddef.h>
#include <stdint.h>

enum { PX_CLEAR = 0, PX_OPAQUE = 1, PX_SHADOW = 2 };

typedef struct {
    int16_t ox, oy;
    uint16_t w, h;
    uint8_t flags;
    uint8_t *pix;  /* w*h original palette indices where kind == PX_OPAQUE; where PX_SHADOW the
                    * transform: darkening 2 (strong) .. 5 (light); RTG target also lightening 6..9 */
    uint8_t *kind; /* w*h PX_* classes */
} Sprite;

/* Number of sprites in an ICN blob, or -1 if it is malformed. */
int icn_count(const uint8_t *icn, size_t len);

/* Decode sprite i. Returns 0 on success. Free with sprite_free. */
int icn_decode(const uint8_t *icn, size_t len, int i, Sprite *out);
void sprite_free(Sprite *s);

#endif
