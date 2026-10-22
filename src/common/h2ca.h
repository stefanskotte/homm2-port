/* The game CD's music copied to the hard disk: one file per CD audio track,
 * data/cdaudio/NN.h2a (NN: the CD track number, which is fheroes2's MUS id, 02..43). Written by
 * h2sound -c (src/conv/cdda.c) from the CD or an image of it, streamed to Paula by the game
 * (src/amiga/cdmusic.c). Shared by the converter and the engine.
 *
 * The file, big-endian:
 *   0  "H2CA"
 *   4  u16 version (1)
 *   6  u8  codec: H2CA_PCM8 (signed 8-bit) or H2CA_ADPCM (IMA ADPCM, 4 bits per sample)
 *   7  u8  channels: 1 (mono) or 2 (left, right)
 *   8  u32 sample rate (22050)
 *   12 u32 frames (samples per channel)
 *   16 u32 frames per block (H2CA_BLOCK)
 *   20 u32 bytes per block (all channels)
 *   24 u8  the CD track number; 25..31 zero
 *   32 the blocks. Each block holds H2CA_BLOCK frames, the channels one after the other
 *      (planar, so a block goes to Paula's channel buffers as it is):
 *        PCM8:  per channel H2CA_BLOCK signed bytes
 *        ADPCM: per channel s16 predictor, u8 step index, u8 0, then H2CA_BLOCK / 2 bytes of
 *               4-bit codes, the high nibble first; the decoder's 16-bit output >> 8 is the
 *               8-bit sample
 *      The last block is padded with silence; the frames count says where the music ends.
 * The music starts at the track's first sound and ends at its last (the CD's silent gaps
 * between tracks are left out), so a looped track joins up without a pause. */
#ifndef H2_H2CA_H
#define H2_H2CA_H

#define H2CA_HEADER 32
#define H2CA_BLOCK 2048
#define H2CA_RATE 22050
#define H2CA_PCM8 0
#define H2CA_ADPCM 1
#define H2CA_ADPCM_CH_BYTES (4 + H2CA_BLOCK / 2)

/* IMA ADPCM (the IMA's Recommended Practices for Enhancing Digital Audio Compatibility, 1992). */
static const short h2ca_ima_step[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};
static const signed char h2ca_ima_index[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };

/* The difference a code makes at a step (the reference decoder's shifts and adds). */
static inline int h2ca_ima_diff(int step, int code)
{
    int d = step >> 3;
    if (code & 4)
        d += step;
    if (code & 2)
        d += step >> 1;
    if (code & 1)
        d += step >> 2;
    return code & 8 ? -d : d;
}

#endif
