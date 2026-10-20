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
 * All values big-endian. */
#ifndef H2_BANKS_H
#define H2_BANKS_H
#include <stddef.h>

#include "agg.h"
#include "quant.h"

void banks_write_ground(const uint8_t *til, size_t len, const Quant *q, int reserved,
                        const char *(*outpath)(const char *name));
void banks_write_objects(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name));
#endif
