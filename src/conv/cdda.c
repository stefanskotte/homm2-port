/* The game CD's music for the hard disk (see cdda.h).
 *
 * From 44100 Hz 16-bit stereo to 22050 Hz: a 7-tap half-band low-pass (-1 0 9 16 9 0 -1) / 32
 * on every other sample, which keeps the music up to about 9 kHz and stops most of what would
 * fold back. The CD's music peaks at about -6 dB (two short tracks at full scale), so it is
 * raised by 3/2 (+3.5 dB, the peaks clipped) before it becomes 8-bit: more of Paula's 8 bits for
 * the music. Mono is the mean of the two channels. All integer arithmetic, so the host and the
 * Amiga write the same bytes. */
#include "cdda.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../common/h2ca.h"

#define CHUNK 27 /* sectors read at once */

static void join(char *buf, size_t size, const char *dir, const char *name)
{
    size_t n = strlen(dir);
    if (n && dir[n - 1] != '/' && dir[n - 1] != ':')
        snprintf(buf, size, "%s/%s", dir, name);
    else
        snprintf(buf, size, "%s%s", dir, name);
}

/* ---------------------------------------------------------------- the encoder */

typedef struct {
    FILE *f;
    int codec, ch, track;
    unsigned long frames, bytes;
    long hist[2][7];
    unsigned long pushed;
    short blk[2][H2CA_BLOCK];
    int bn;
    int pred[2], idx[2];
    unsigned long held; /* silent sectors not written yet */
    int started;
    unsigned char out[2 * H2CA_ADPCM_CH_BYTES > 2 * H2CA_BLOCK ? 2 * H2CA_ADPCM_CH_BYTES : 2 * H2CA_BLOCK];
} Enc;

static void be32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)(v >> 24), p[1] = (unsigned char)(v >> 16), p[2] = (unsigned char)(v >> 8), p[3] = (unsigned char)v;
}

static unsigned long block_bytes(const Enc *e)
{
    return (unsigned long)e->ch * (e->codec == H2CA_ADPCM ? H2CA_ADPCM_CH_BYTES : H2CA_BLOCK);
}

static void header(Enc *e, unsigned char *h)
{
    memset(h, 0, H2CA_HEADER);
    memcpy(h, "H2CA", 4);
    h[5] = 1;
    h[6] = (unsigned char)e->codec;
    h[7] = (unsigned char)e->ch;
    be32(h + 8, H2CA_RATE);
    be32(h + 12, e->frames);
    be32(h + 16, H2CA_BLOCK);
    be32(h + 20, block_bytes(e));
    h[24] = (unsigned char)e->track;
}

static int enc_open(Enc *e, const char *path, int codec, int ch, int track)
{
    unsigned char h[H2CA_HEADER];
    memset(e, 0, sizeof *e);
    e->codec = codec, e->ch = ch, e->track = track;
    if (!(e->f = fopen(path, "wb")))
        return -1;
    header(e, h);
    return fwrite(h, 1, H2CA_HEADER, e->f) == H2CA_HEADER ? 0 : -1;
}

static int q8(int v)
{
    v = (v + 128) >> 8;
    return v > 127 ? 127 : v < -128 ? -128 : v;
}

static int ima_code(int *pred, int *idx, int s)
{
    int step = h2ca_ima_step[*idx], diff = s - *pred, code = 0, p;
    if (diff < 0)
        code = 8, diff = -diff;
    if (diff >= step)
        code |= 4, diff -= step;
    if (diff >= step >> 1)
        code |= 2, diff -= step >> 1;
    if (diff >= step >> 2)
        code |= 1;
    p = *pred + h2ca_ima_diff(step, code);
    *pred = p > 32767 ? 32767 : p < -32768 ? -32768 : p;
    *idx += h2ca_ima_index[code];
    *idx = *idx < 0 ? 0 : *idx > 88 ? 88 : *idx;
    return code;
}

static int flush_block(Enc *e)
{
    int c, i;
    unsigned char *o = e->out;
    if (!e->bn)
        return 0;
    for (c = 0; c < e->ch; c++) {
        for (i = e->bn; i < H2CA_BLOCK; i++)
            e->blk[c][i] = 0;
        if (e->codec == H2CA_PCM8) {
            for (i = 0; i < H2CA_BLOCK; i++)
                *o++ = (unsigned char)q8(e->blk[c][i]);
        } else {
            *o++ = (unsigned char)(e->pred[c] >> 8), *o++ = (unsigned char)e->pred[c];
            *o++ = (unsigned char)e->idx[c], *o++ = 0;
            for (i = 0; i < H2CA_BLOCK; i += 2) {
                int hi = ima_code(&e->pred[c], &e->idx[c], e->blk[c][i]);
                *o++ = (unsigned char)(hi << 4 | ima_code(&e->pred[c], &e->idx[c], e->blk[c][i + 1]));
            }
        }
    }
    e->frames += (unsigned long)e->bn;
    e->bn = 0;
    e->bytes += block_bytes(e);
    return fwrite(e->out, 1, block_bytes(e), e->f) == block_bytes(e) ? 0 : -1;
}

/* n frames of a sector (s: 16-bit little-endian stereo; NULL: silence) through the filter: the
 * last 6 input samples of each channel are kept between calls. */
static int enc_frames(Enc *e, const unsigned char *s, int n)
{
    long x[2][6 + CD_FRAMES_PER_SECTOR];
    int c, i, ch = e->ch;
    for (c = 0; c < ch; c++)
        for (i = 0; i < 6; i++)
            x[c][i] = e->hist[c][i + 1];
    for (i = 0; i < n; i++) {
        long l = s ? (short)(s[4 * i] | s[4 * i + 1] << 8) : 0, r = s ? (short)(s[4 * i + 2] | s[4 * i + 3] << 8) : 0;
        if (ch == 1)
            x[0][6 + i] = (l + r) / 2;
        else
            x[0][6 + i] = l, x[1][6 + i] = r;
    }
    for (i = 0; i < n; i++) {
        if (++e->pushed & 1)
            continue;
        for (c = 0; c < ch; c++) {
            const long *h = x[c] + i; /* h[0..6]: the 7 newest samples */
            long v = (16 * h[3] + 9 * (h[2] + h[4]) - (h[0] + h[6])) * 3 / 64;
            e->blk[c][e->bn] = (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        if (++e->bn == H2CA_BLOCK && flush_block(e))
            return -1;
    }
    for (c = 0; c < ch; c++)
        for (i = 0; i < 7; i++)
            e->hist[c][i] = x[c][n - 1 + i];
    return 0;
}

static int sector_silent(const unsigned char *s)
{
    const uint32_t *w = (const uint32_t *)(const void *)s; /* the buffers are long aligned */
    int i;
    for (i = 0; i < CD_SECTOR / 4; i++)
        if (w[i])
            return 0;
    return 1;
}

/* One CD sector: the silence before the first sound and after the last is left out. */
static int enc_sector(Enc *e, const unsigned char *s)
{
    if (sector_silent(s)) {
        if (e->started)
            e->held++;
        return 0;
    }
    for (; e->held; e->held--)
        if (enc_frames(e, NULL, CD_FRAMES_PER_SECTOR))
            return -1;
    e->started = 1;
    return enc_frames(e, s, CD_FRAMES_PER_SECTOR);
}

static int enc_close(Enc *e)
{
    unsigned char h[H2CA_HEADER];
    int rc = flush_block(e);
    header(e, h); /* the frames: the padding of the last block is not music */
    if (fseek(e->f, 0, SEEK_SET) || fwrite(h, 1, H2CA_HEADER, e->f) != H2CA_HEADER)
        rc = -1;
    if (fclose(e->f))
        rc = -1;
    e->f = NULL;
    return rc;
}

/* ---------------------------------------------------------------- tracks */

typedef struct {
    const CddaOpts *o;
    const char *outdir;
    Enc enc;
    int track, open; /* the track being written */
    unsigned long sectors;
    long t_start;
    unsigned long total_bytes;
    int done;
} Rip;

static int rip_begin(Rip *r, int track)
{
    char path[512], name[16];
    r->track = track;
    r->open = 0;
    r->sectors = 0;
    if (track < r->o->first || track > r->o->last)
        return 0;
    snprintf(name, sizeof name, "%02d.h2a", track);
    join(path, sizeof path, r->outdir, name);
    if (enc_open(&r->enc, path, r->o->codec, r->o->channels, track)) {
        fprintf(stderr, "h2sound: cannot write %s\n", path);
        return -1;
    }
    r->open = 1;
    return 0;
}

static int rip_end(Rip *r)
{
    unsigned long frames;
    int rc;
    if (!r->open)
        return 0;
    r->open = 0;
    rc = enc_close(&r->enc);
    frames = r->enc.frames;
    r->total_bytes += r->enc.bytes + H2CA_HEADER;
    r->done++;
    printf("h2sound: CD track %02d: %lu.%lu s, %lu KB\n", r->track, frames / H2CA_RATE, frames % H2CA_RATE * 10 / H2CA_RATE,
           (r->enc.bytes + H2CA_HEADER + 1023) / 1024);
    fflush(stdout);
    if (rc)
        fprintf(stderr, "h2sound: write error on CD track %d\n", r->track);
    return rc;
}

static void summary(const Rip *r)
{
    printf("h2sound: %d CD tracks, %lu KB (%s, %s, 22050 Hz)\n", r->done, (r->total_bytes + 1023) / 1024,
           r->o->codec == H2CA_ADPCM ? "4-bit ADPCM" : "8-bit", r->o->channels == 2 ? "stereo" : "mono");
}

/* ---------------------------------------------------------------- images */

static const unsigned char sync_pattern[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };

static int read_at(FILE *f, unsigned long lba, unsigned n, unsigned char *buf)
{
    /* fseek takes a long: a CD image is below 2 GB */
    if (fseek(f, (long)(lba * CD_SECTOR), SEEK_SET))
        return -1;
    return fread(buf, CD_SECTOR, n, f) == n ? 0 : -1;
}

/* The first sector after the data track of a raw image, its size in sectors. */
static int image_layout(FILE *f, unsigned long *audio, unsigned long *total)
{
    unsigned char s[CD_SECTOR];
    unsigned long v, lba;
    long size;
    if (fseek(f, 0, SEEK_END) || (size = ftell(f)) <= 0)
        return -1;
    *total = (unsigned long)size / CD_SECTOR;
    if (read_at(f, 16, 1, s) || memcmp(s, sync_pattern, 12) || memcmp(s + 17, "CD001", 5)) {
        if (!fseek(f, 16 * 2048L, SEEK_SET) && fread(s, 1, 8, f) == 8 && !memcmp(s + 1, "CD001", 5))
            fprintf(stderr, "h2sound: the image has 2048 byte sectors: only the data track, no CD audio\n");
        else
            fprintf(stderr, "h2sound: not a raw (2352 bytes per sector) image of the CD\n");
        return -1;
    }
    v = (unsigned long)s[16 + 80] | (unsigned long)s[16 + 81] << 8 | (unsigned long)s[16 + 82] << 16 | (unsigned long)s[16 + 83] << 24;
    for (lba = v > 0 ? v - 1 : 0; lba < *total; lba++)
        if (read_at(f, lba, 1, s) || memcmp(s, sync_pattern, 12))
            break;
    *audio = lba;
    if (*audio >= *total) {
        fprintf(stderr, "h2sound: the image has only the data track, no CD audio\n");
        return -1;
    }
    return 0;
}

/* The audio area of an image in one pass: a track starts at the first sound after a silence
 * of CDDA_GAP sectors (or the data track) and ends at the next such silence. cb gets each
 * track's start and end (the end with its trailing silence cut). The data track's run-out
 * sectors right after it are not a track: the first audio track follows the 2 s pregap. */
typedef int (*SegFn)(void *ctx, int track, unsigned long start, unsigned long end, const unsigned char *s, unsigned long lba);

static int segment(FILE *f, unsigned long a, unsigned long n, SegFn fn, void *ctx)
{
    static unsigned char buf[CHUNK * CD_SECTOR];
    unsigned long lba = a, start = 0, last = 0, zrun = 0; /* the first track too comes after a gap: the
                                                                   * sectors right after the data track are its run-out */
    int track = 1, in = 0;
    while (lba < n) {
        unsigned k = n - lba < CHUNK ? (unsigned)(n - lba) : CHUNK, i;
        if (read_at(f, lba, k, buf)) {
            fprintf(stderr, "h2sound: cannot read the image at sector %lu\n", lba);
            return -1;
        }
        for (i = 0; i < k; i++, lba++) {
            const unsigned char *s = buf + i * CD_SECTOR;
            if (sector_silent(s)) {
                if (++zrun == CDDA_GAP && in) {
                    in = 0;
                    if (fn(ctx, track, start, last + 1, NULL, 0)) /* the end */
                        return -1;
                }
            } else if (!in && zrun < CDDA_GAP) {
                zrun = 0; /* sound without the gap before it (the data track's run-out) */
                continue;
            } else {
                if (!in) {
                    in = 1;
                    start = lba;
                    track++;
                    if (fn(ctx, track, start, 0, NULL, 0)) /* a start */
                        return -1;
                }
                zrun = 0;
                last = lba;
            }
            if (in && fn(ctx, track, start, 0, s, lba))
                return -1;
        }
    }
    if (in)
        return fn(ctx, track, start, last + 1, NULL, 0);
    return 0;
}

static int rip_seg(void *ctx, int track, unsigned long start, unsigned long end, const unsigned char *s, unsigned long lba)
{
    Rip *r = ctx;
    (void)start, (void)lba;
    if (s)
        return r->open && enc_sector(&r->enc, s) ? -1 : 0;
    if (end)
        return rip_end(r);
    return rip_begin(r, track);
}

/* A cue sheet: its single BINARY file and the tracks' INDEX 01 (track ends: the next start). */
static int parse_cue(const char *cue, char *bin, size_t binsize, CdToc *toc)
{
    char line[512], *p, *q;
    FILE *f = fopen(cue, "r");
    int track = 0;
    if (!f)
        return -1;
    memset(toc, 0, sizeof *toc);
    bin[0] = 0;
    while (fgets(line, sizeof line, f)) {
        for (p = line; *p == ' ' || *p == '\t'; p++)
            ;
        if (!strncmp(p, "FILE", 4) && (q = strchr(p, '"'))) {
            char name[256], *e = strchr(q + 1, '"');
            size_t n = e ? (size_t)(e - q - 1) : 0;
            if (!n || n >= sizeof name || bin[0])
                continue;
            memcpy(name, q + 1, n);
            name[n] = 0;
            if (strchr(name, ':') || name[0] == '/')
                snprintf(bin, binsize, "%s", name);
            else { /* next to the cue sheet */
                const char *sep = strrchr(cue, '/'), *col = strrchr(cue, ':');
                size_t d = sep && (!col || sep > col) ? (size_t)(sep - cue + 1) : col ? (size_t)(col - cue + 1) : 0;
                snprintf(bin, binsize, "%.*s%s", (int)d, cue, name);
            }
        } else if (!strncmp(p, "TRACK", 5)) {
            track = atoi(p + 5);
            if (track < 1 || track >= CD_MAX_TRACKS - 1)
                track = 0;
            else {
                toc->audio[track] = strstr(p, "AUDIO") != NULL;
                if (!toc->first)
                    toc->first = track;
                toc->last = track;
            }
        } else if (!strncmp(p, "INDEX 01", 8) && track) {
            int m = 0, s = 0, fr = 0;
            if (sscanf(p + 8, "%d:%d:%d", &m, &s, &fr) == 3)
                toc->start[track] = (unsigned long)((m * 60 + s) * 75 + fr);
        }
    }
    fclose(f);
    return bin[0] && toc->first ? 0 : -1;
}

/* Tracks of a table of contents through read (an image or a drive). */
typedef int (*ReadFn)(void *src, unsigned long lba, unsigned n, unsigned char *buf);

static int rip_toc(const CdToc *toc, ReadFn rd, void *src, Rip *r)
{
    static unsigned char buf[CHUNK * CD_SECTOR];
    int t;
    for (t = toc->first; t <= toc->last; t++) {
        unsigned long lba;
        if (!toc->audio[t] || t < r->o->first || t > r->o->last)
            continue;
        if (rip_begin(r, t))
            return -1;
        for (lba = toc->start[t]; lba < toc->end[t];) {
            unsigned k = toc->end[t] - lba < CHUNK ? (unsigned)(toc->end[t] - lba) : CHUNK, i;
            if (rd(src, lba, k, buf)) {
                fprintf(stderr, "h2sound: cannot read the CD at sector %lu (track %d)\n", lba, t);
                enc_close(&r->enc);
                return -1;
            }
            for (i = 0; i < k; i++)
                if (enc_sector(&r->enc, buf + i * CD_SECTOR))
                    return -1;
            lba += k;
        }
        if (rip_end(r))
            return -1;
    }
    return 0;
}

static int file_read(void *src, unsigned long lba, unsigned n, unsigned char *buf) { return read_at(src, lba, n, buf); }

static int ends_with(const char *s, const char *e)
{
    size_t a = strlen(s), b = strlen(e), i;
    if (a < b)
        return 0;
    for (i = 0; i < b; i++)
        if ((s[a - b + i] | 0x20) != (e[i] | 0x20))
            return 0;
    return 1;
}

int cdda_from_image(const char *path, const char *outdir, const CddaOpts *o)
{
    Rip r;
    FILE *f;
    int rc;
    memset(&r, 0, sizeof r);
    r.o = o, r.outdir = outdir;
    if (ends_with(path, ".cue")) {
        static CdToc toc;
        char bin[512];
        int t;
        long size;
        if (parse_cue(path, bin, sizeof bin, &toc)) {
            fprintf(stderr, "h2sound: cannot read the cue sheet %s\n", path);
            return 20;
        }
        if (!(f = fopen(bin, "rb"))) {
            fprintf(stderr, "h2sound: cannot open %s\n", bin);
            return 20;
        }
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        for (t = toc.first; t <= toc.last; t++)
            toc.end[t] = t < toc.last ? toc.start[t + 1] : (unsigned long)size / CD_SECTOR;
        rc = rip_toc(&toc, file_read, f, &r);
    } else {
        unsigned long a, n;
        if (!(f = fopen(path, "rb"))) {
            fprintf(stderr, "h2sound: cannot open %s\n", path);
            return 20;
        }
        if (image_layout(f, &a, &n)) {
            fclose(f);
            return 20;
        }
        if (o->verbose)
            printf("h2sound: %s: data track sectors 0..%lu, audio %lu..%lu\n", path, a - 1, a, n - 1);
        rc = segment(f, a, n, rip_seg, &r);
        if (r.open)
            rip_end(&r);
    }
    fclose(f);
    summary(&r);
    if (rc || !r.done) {
        if (!rc)
            fprintf(stderr, "h2sound: no CD audio tracks %d..%d in %s\n", o->first, o->last, path);
        return 20;
    }
    return 0;
}

static int drive_read(void *src, unsigned long lba, unsigned n, unsigned char *buf) { return cd_read_audio(src, lba, n, buf); }

int cdda_from_drive(const char *spec, const char *outdir, const CddaOpts *o)
{
    static CdToc toc;
    char dev[64];
    unsigned long unit;
    CdDrive *d;
    Rip r;
    int rc, t, n = 0;
    memset(&r, 0, sizeof r);
    r.o = o, r.outdir = outdir;
    if (!cd_find(spec, dev, sizeof dev, &unit)) {
        fprintf(stderr, "h2sound: %s is not a CD drive or a CD in one\n", spec);
        return 20;
    }
    if (!(d = cd_open(dev, unit))) {
        fprintf(stderr, "h2sound: cannot open %s unit %lu\n", dev, unit);
        return 20;
    }
    if (cd_read_toc(d, &toc)) {
        fprintf(stderr, "h2sound: cannot read the CD's table of contents (%s unit %lu: %s)\n", dev, unit, cd_error(d));
        cd_close(d);
        return 20;
    }
    for (t = toc.first; t <= toc.last; t++)
        n += toc.audio[t];
    printf("h2sound: %s unit %lu: tracks %d..%d, %d audio\n", dev, unit, toc.first, toc.last, n);
    fflush(stdout);
    rc = rip_toc(&toc, drive_read, d, &r);
    if (rc)
        fprintf(stderr, "h2sound: %s\n", cd_error(d));
    cd_close(d);
    summary(&r);
    return rc || !r.done ? 20 : 0;
}

/* ---------------------------------------------------------------- the cue sheet */

typedef struct {
    FILE *out;
} Cue;

static int cue_seg(void *ctx, int track, unsigned long start, unsigned long end, const unsigned char *s, unsigned long lba)
{
    Cue *c = ctx;
    (void)lba;
    if (s || end)
        return 0;
    fprintf(c->out, "  TRACK %02d AUDIO\n    INDEX 01 %02lu:%02lu:%02lu\n", track, start / 4500, start / 75 % 60, start % 75);
    return 0;
}

int cdda_write_cue(const char *image, FILE *out)
{
    unsigned long a, n;
    Cue c;
    const char *base = strrchr(image, '/');
    FILE *f = fopen(image, "rb");
    int rc;
    if (!f) {
        fprintf(stderr, "h2sound: cannot open %s\n", image);
        return 20;
    }
    if (image_layout(f, &a, &n)) {
        fclose(f);
        return 20;
    }
    fprintf(out, "FILE \"%s\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n", base ? base + 1 : image);
    c.out = out;
    rc = segment(f, a, n, cue_seg, &c);
    fclose(f);
    return rc ? 20 : 0;
}
