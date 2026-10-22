/* The videos to CDXL (see video.h). */
#include "video.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "io.h"
#include "smk.h"

const char *const video_names[] = { "NWCLOGO", "CYLOGO", "H2XINTRO", "WIN", "LOSE", NULL };

static void join(char *buf, size_t size, const char *dir, const char *name)
{
    size_t n = strlen(dir);
    snprintf(buf, size, "%s%s%s", dir, (n && dir[n - 1] != '/' && dir[n - 1] != ':') ? "/" : "", name);
}

static int exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

/* fheroes2 video.cpp: anim, anim2, heroes2/anim, data (any case on a case-sensitive host). */
static int find_video(const char *name, const char *const *dirs, int ndirs, char *path, size_t size)
{
    static const char *const sub[] = { "ANIM", "anim", "ANIM2", "anim2", "HEROES2/ANIM", "heroes2/anim", "DATA", "data", "" };
    char file[64], lower[64], d[600];
    int i, k, c;
    snprintf(file, sizeof file, "%s.SMK", name);
    for (c = 0; file[c]; c++)
        lower[c] = (char)(file[c] >= 'A' && file[c] <= 'Z' ? file[c] + 32 : file[c]);
    lower[c] = 0;
    for (i = 0; i < ndirs; i++)
        for (k = 0; k < (int)(sizeof sub / sizeof *sub); k++) {
            if (sub[k][0])
                join(d, sizeof d, dirs[i], sub[k]);
            else
                snprintf(d, sizeof d, "%s", dirs[i]);
            join(path, size, d, file);
            if (exists(path))
                return 1;
            join(path, size, d, lower);
            if (exists(path))
                return 1;
        }
    return 0;
}

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8), p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }

/* The first audio track as 8-bit signed mono: appended to *pcm. */
static void take_audio(const Smk *s, int t, int8_t **pcm, size_t *n, size_t *cap)
{
    const uint8_t *a = s->audio[t];
    int ch = s->track_channels[t], b16 = s->track_bits[t] == 16;
    size_t k, frames = s->audio_len[t] / (size_t)(ch * (b16 ? 2 : 1));
    if (*n + frames > *cap) {
        *cap = (*n + frames) * 2 + 65536;
        *pcm = realloc(*pcm, *cap);
        if (!*pcm)
            die("out of memory (video sound)");
    }
    for (k = 0; k < frames; k++) {
        int v = 0, c;
        for (c = 0; c < ch; c++) {
            if (b16) {
                const uint8_t *q = a + (k * (size_t)ch + (size_t)c) * 2;
                v += (int16_t)(q[0] | (q[1] << 8)) >> 8;
            } else
                v += a[k * (size_t)ch + (size_t)c] - 128;
        }
        v /= ch;
        (*pcm)[(*n)++] = (int8_t)(v < -128 ? -128 : v > 127 ? 127 : v);
    }
}

/* One output pixel from a sx x sy block of indices: the block's own colour if it has one,
 * else the block pixel closest to the block's average (no colours outside the palette). */
static uint8_t pick(const uint8_t *p, uint32_t stride, int sx, int sy, const uint8_t *pal)
{
    int x, y, n = sx * sy, r = 0, g = 0, b = 0, best = 0, bd = 1 << 30;
    uint8_t c0 = p[0];
    int same = 1;
    for (y = 0; y < sy; y++)
        for (x = 0; x < sx; x++) {
            const uint8_t c = p[y * stride + (uint32_t)x];
            if (c != c0)
                same = 0;
            r += pal[c * 3], g += pal[c * 3 + 1], b += pal[c * 3 + 2];
        }
    if (same)
        return c0;
    r /= n, g /= n, b /= n;
    for (y = 0; y < sy; y++)
        for (x = 0; x < sx; x++) {
            const uint8_t c = p[y * stride + (uint32_t)x];
            int dr = pal[c * 3] - r, dg = pal[c * 3 + 1] - g, db = pal[c * 3 + 2] - b;
            int d = 3 * dr * dr + 4 * dg * dg + 2 * db * db;
            if (d < bd)
                bd = d, best = c;
        }
    return (uint8_t)best;
}

int video_convert(const char *name, const char *const *dirs, int ndirs, const char *outdir, const VideoOpts *o,
                  unsigned long *bytes)
{
    char src[700], dst[700], file[64];
    Smk s;
    int8_t *pcm = NULL;
    size_t npcm = 0, cap = 0;
    uint32_t i, j, k, nout, lead, sx, sy, ow, oh, sw, sh, rate = 0, *acut, plane, prev = 0;
    uint64_t to;
    uint8_t *chunky, *chunk;
    int track = -1, t;
    FILE *f;
    *bytes = 0;
    if (!find_video(name, dirs, ndirs, src, sizeof src)) {
        printf("video %s: not found (skipped)\n", name);
        return 1;
    }
    if (smk_open(&s, src)) {
        fprintf(stderr, "h2conv: %s: not a Smacker video\n", src);
        return -1;
    }
    /* the sound first: the first track that has one */
    for (t = 0; t < SMK_TRACKS; t++)
        if (s.track_rate[t] && s.track_packed[t] < 2) {
            track = t;
            rate = s.track_rate[t];
            break;
        }
    if (track >= 0) {
        s.audio_only = 1;
        for (i = 0; i < s.frames; i++) {
            if (smk_next(&s))
                break;
            take_audio(&s, track, &pcm, &npcm, &cap);
        }
        s.audio_only = 0;
        smk_rewind(&s);
    }
    /* the picture: halved while it is bigger than the target (a Y-doubled file's rows are half) */
    sx = sy = 1;
    while (s.w / sx > (uint32_t)o->width || s.h * ((s.flags & 6) ? 2 : 1) / sy > (uint32_t)o->height)
        sx *= 2, sy *= 2;
    if (s.flags & 6)
        sy = sy > 1 ? sy / 2 : 1;
    sw = s.w / sx;
    sh = s.h / sy;
    ow = sw <= 320 ? 320 : (sw + 63) & ~63u; /* the player's lores screen is 320 wide */
    oh = sh;
    plane = ow / 8 * oh;
    /* frames dropped evenly down to the frame rate wanted */
    k = 1;
    if (o->max_fps > 0)
        while (1000000.0 * 1.0 / (s.us_per_frame * (double)k) > o->max_fps + 0.5)
            k++;
    to = (uint64_t)s.us_per_frame * k;
    nout = (s.frames + k - 1) / k;
    lead = (uint32_t)((500000 + to - 1) / to);
    if (lead >= nout)
        lead = nout - 1;
    /* acut[j]: the first sample of output frame j (even: every chunk an even size) */
    acut = xcalloc(nout + 2, sizeof *acut);
    for (j = 0; j <= nout; j++) {
        uint64_t a = rate ? (uint64_t)j * to * rate / 1000000u : 0;
        if (a > npcm)
            a = npcm;
        acut[j] = (uint32_t)(a & ~(uint64_t)1);
    }
    acut[nout] = (uint32_t)npcm; /* the rest with the last */
    chunky = xcalloc(ow, oh);
    chunk = xmalloc(CDXL_HEADER + CDXL_PALETTE + 8 * (size_t)plane + npcm + 16);
    snprintf(file, sizeof file, "%s.cdxl", name);
    join(dst, sizeof dst, outdir, file);
    if (!(f = fopen(dst, "wb")))
        die("cannot create %s", dst);
    printf("video %s: %ux%u, %u frames at %.2f fps, sound %u Hz %.1f s -> %ux%ux8, %u frames at %.2f fps\n", name, s.w, s.h,
           s.frames, 1e6 / s.us_per_frame, rate, rate ? (double)npcm / rate : 0.0, ow, oh, nout, 1e6 / (double)to);
    fflush(stdout);
    for (j = 0; j < nout; j++) {
        uint32_t want = j * k, a0, a1, alen, size, x, y, p;
        uint8_t *h = chunk, *planes;
        while (s.cur <= want)
            if (smk_next(&s)) {
                fprintf(stderr, "h2conv: %s: frame %u is broken\n", src, s.cur);
                break;
            }
        /* the picture, centred in the 64-pixel-aligned width */
        memset(chunky, 0, (size_t)ow * oh);
        for (y = 0; y < sh; y++) {
            const uint8_t *row = s.pix + (size_t)y * sy * s.w;
            uint8_t *out = chunky + (size_t)y * ow + (ow - sw) / 2;
            for (x = 0; x < sw; x++)
                out[x] = pick(row + x * sx, s.w, (int)sx, (int)sy, s.pal);
        }
        /* the sound this chunk carries */
        if (j == 0)
            a0 = 0, a1 = acut[lead + 1 < nout ? lead + 1 : nout];
        else if (j + lead < nout)
            a0 = acut[j + lead], a1 = acut[j + lead + 1];
        else
            a0 = a1 = (uint32_t)npcm;
        alen = a1 > a0 ? a1 - a0 : 0;
        if (alen & 1)
            alen++; /* padded with a zero */
        size = CDXL_HEADER + CDXL_PALETTE + 8 * plane + alen;
        memset(h, 0, CDXL_HEADER);
        h[0] = 0; /* 24-bit colour map */
        h[1] = 0;
        put32(h + 2, size);
        put32(h + 6, prev);
        put32(h + 10, j + 1);
        put16(h + 14, ow);
        put16(h + 16, oh);
        h[19] = 8;
        put16(h + 20, CDXL_PALETTE);
        put16(h + 22, alen);
        put16(h + 24, rate);
        h[26] = (uint8_t)((1000000 + to / 2) / to); /* whole frames per second */
        put16(h + 27, (unsigned)((to + 50) / 100)); /* the exact period, 0.1 ms */
        memcpy(h + CDXL_HEADER, s.pal, CDXL_PALETTE);
        planes = h + CDXL_HEADER + CDXL_PALETTE;
        memset(planes, 0, 8 * (size_t)plane);
        for (y = 0; y < oh; y++) {
            const uint8_t *row = chunky + (size_t)y * ow;
            for (x = 0; x < ow; x++) {
                uint8_t c = row[x], bit = (uint8_t)(0x80 >> (x & 7));
                uint32_t at = y * (ow / 8) + x / 8;
                for (p = 0; p < 8; p++, c >>= 1)
                    if (c & 1)
                        planes[p * plane + at] |= bit;
            }
        }
        if (alen) {
            uint8_t *au = planes + 8 * plane;
            memcpy(au, pcm + a0, a1 - a0);
            if (alen > a1 - a0)
                au[alen - 1] = 0;
        }
        if (fwrite(chunk, 1, size, f) != size)
            die("write error on %s", dst);
        prev = size;
        *bytes += size;
        if (nout >= 40 && (j + 1) % (nout / 4) == 0 && j + 1 < nout) {
            printf("  %u%%\n", (unsigned)((j + 1) * 100 / nout));
            fflush(stdout);
        }
    }
    if (fclose(f))
        die("write error on %s", dst);
    printf("  %s: %lu KB\n", file, *bytes / 1024);
    free(chunk);
    free(chunky);
    free(acut);
    free(pcm);
    smk_close(&s);
    return 0;
}
