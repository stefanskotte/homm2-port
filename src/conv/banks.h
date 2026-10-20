/* The global graphics banks the engine loads at runtime (it reads the MP2 maps itself):
 *
 * ground.bin   "H2GR", u16 count, u16 32; count x 1024 bytes: the GROUND32.TIL tiles,
 *              32x32, interleaved 8 planes (row: plane 0 longword .. plane 7 longword);
 *              then count bytes: each tile's average colour, for the radar.
 *              Flipped tiles are flipped by the engine.
 * <ICN>.obj    one per object ICN of the adventure map (mp2_icn_name): "H2OB", u16 count,
 *              u16 0; count x 24-byte records {s16 ox, s16 oy, u16 w, u16 h,
 *              u8 animation frames (low 5 bits of the ICN flags), u8 0, u16 0,
 *              u32 img, u32 mask, u32 shadow}; u32 blob length; blob.
 *              img: interleaved 8-plane image, (w+15)/16 words per plane row;
 *              mask/shadow: one plane each, same row size. Offsets point into the blob,
 *              0xFFFFFFFF if absent; a sprite's parts are contiguous, img first.
 * fog.bin     "H2FG", u16 count (38), u16 32; count x 1280-byte entries, each a 32x32 cell:
 *              1024 bytes image, interleaved 8 planes as in ground.bin (row: plane 0
 *              longword .. plane 7 longword), 0 where not opaque; 32 x u32 mask (opaque
 *              pixels: replace); 32 x u32 shadow (pixels to darken: set plane 7).
 *              Entries 0..3: TIL CLOF32 0..3 (opaque, the full-fog tiles);
 *              entries 4..37: ICN CLOP32 0..33 (the soft cloud edges) placed at their
 *              offsets in the cell. Mirroring (fheroes2 "revert") flips the whole cell
 *              horizontally; the engine does it. Bit 31 = leftmost pixel.
 * All values big-endian. */
#ifndef H2_BANKS_H
#define H2_BANKS_H
#include <stddef.h>

#include "agg.h"
#include "quant.h"

void banks_write_ground(const uint8_t *til, size_t len, const Quant *q, int reserved,
                        const char *(*outpath)(const char *name));
/* fog.bin from CLOF32.TIL and CLOP32.ICN (see above). */
void banks_write_fog(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name));
void banks_write_objects(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name));
/* Only part (0 .. parts - 1) of the banks: the installer converts in steps to show progress. */
void banks_write_objects_part(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name),
                              unsigned part, unsigned parts);
#endif
