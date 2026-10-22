/* A decoder for Smacker (SMK2/SMK4) videos, the format of the original game's cut scenes
 * (ANIM/ and DATA/ .SMK files). Written from the format's public description (the multimedia
 * wiki's "Smacker" page; fheroes2 plays the same files through libsmacker).
 *
 * The file is streamed: smk_open reads the header, the frame sizes and types and the four
 * video Huffman trees; each smk_next reads one frame's chunk and decodes its palette, its
 * audio tracks and its picture into the decoder's frame buffer (8-bit indices, w x h, which
 * keeps the previous frame's pixels where a frame leaves blocks unchanged).
 *
 * Audio comes out as the file stores it after the DPCM decoding: 8-bit samples unsigned, 16-bit
 * signed little-endian, stereo interleaved; smk_track_* describe each track. */
#ifndef H2_SMK_H
#define H2_SMK_H

#include <stdint.h>
#include <stdio.h>

#define SMK_TRACKS 7

typedef struct {
    uint32_t *tree; /* nodes: SMK_BRANCH | right child, or a leaf value / SMK_CACHE | slot */
    uint32_t size, cap;
    uint16_t cache[3];
} SmkTree16;

typedef struct {
    FILE *f;
    char version;              /* '2' or '4' */
    uint32_t w, h, frames;     /* frames without the ring frame */
    uint32_t us_per_frame;     /* microseconds per frame */
    uint32_t flags;            /* 1: a ring frame follows, 2 / 4: Y doubled / interlaced */
    uint32_t track_rate[SMK_TRACKS];
    uint8_t track_bits[SMK_TRACKS], track_channels[SMK_TRACKS], track_packed[SMK_TRACKS];
    uint32_t *chunk_size;      /* frames + ring frame */
    uint32_t *chunk_off;
    uint8_t *frame_type;
    SmkTree16 tree[4];         /* MMAP, MCLR, FULL, TYPE */
    uint32_t cur;              /* the next frame smk_next decodes */
    int audio_only;            /* set: smk_next leaves the picture alone (a pass over the sound) */
    uint8_t *chunk;            /* one frame's data */
    uint32_t chunk_cap;
    /* the decoded frame */
    uint8_t *pix;              /* w x h palette indices */
    uint8_t pal[768];          /* 8-bit RGB */
    int pal_changed;           /* this frame brought a palette */
    uint8_t *audio[SMK_TRACKS];
    uint32_t audio_len[SMK_TRACKS], audio_cap[SMK_TRACKS];
} Smk;

/* 0 on success; a negative number for a file that is not a Smacker video or is broken. */
int smk_open(Smk *s, const char *path);
void smk_close(Smk *s);
/* Decode frame s->cur (0 .. frames - 1) and advance. 0 on success. */
int smk_next(Smk *s);
/* Back to frame 0 (the picture and palette start black again). */
int smk_rewind(Smk *s);

#endif
