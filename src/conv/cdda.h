/* The game CD's music for the hard disk (h2sound -c): the audio tracks read from the CD drive
 * (cdscsi.h) or from an image of the CD, downsampled to 22050 Hz and written as
 * data/cdaudio/NN.h2a (src/common/h2ca.h). Plain C: builds on the host and on AmigaOS. */
#ifndef H2_CDDA_H
#define H2_CDDA_H

#include <stdio.h>

#include "cdscsi.h"

/* What to write: H2CA_PCM8 or H2CA_ADPCM, 1 or 2 channels. */
typedef struct {
    int codec, channels;
    int first, last; /* the CD tracks to copy (2..43 for all) */
    int verbose;
} CddaOpts;

/* Copy the tracks from a raw image of the CD (2352 bytes per sector, the data track first,
 * then the audio tracks, as CD01.img is; or a .cue sheet with such a .bin). Without a cue
 * sheet the tracks are found by the silence between them (at least CDDA_GAP sectors of
 * digital zero), in one pass. 0 on success. */
int cdda_from_image(const char *path, const char *outdir, const CddaOpts *o);
/* Copy them from the CD in a drive (spec as cd_find takes it). 0 on success. */
int cdda_from_drive(const char *spec, const char *outdir, const CddaOpts *o);
/* The cue sheet of a raw image (its tracks as cdda_from_image finds them) to out: for an
 * emulator's CD drive. 0 on success. */
int cdda_write_cue(const char *image, FILE *out);

#define CDDA_GAP 100 /* sectors: 1.33 s */

#endif
