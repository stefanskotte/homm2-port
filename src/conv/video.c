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

static int scene_convert(const char *name, const char *const *dirs, int ndirs, const char *outdir, const VideoOpts *o,
                         unsigned long *bytes);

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
    if ((t = scene_convert(name, dirs, ndirs, outdir, o, bytes)) != 1) /* a campaign scene (below) */
        return t;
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
        if (conv_rtg) { /* chunky, in the planes' place (the same size) */
            h[1] = CDXL_INFO_CHUNKY;
            memcpy(planes, chunky, (size_t)ow * oh);
        }
        for (y = 0; y < oh && !conv_rtg; y++) {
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

/* ---------------------------------------------------------------- the campaigns' scenes */

/* fheroes2 plays the campaigns' videos as pairs (campaign_data.cpp, Video::ShowVideo): a short
 * picture loop (PLAY_VIDEO_LOOP, 640 x 480) and either a narration (PLAY_AUDIO: a "W" file whose
 * pictures are not shown) or a small talking head (PLAY_CUTSCENE: a "V" file drawn at an offset
 * over the loop, with its sound); the pair ends with the second. Such a scene becomes one CDXL
 * file named after the second video: the loop's frames once, then frames that show a loop frame
 * again (flag 1: no planes, the picture of frame u16 at byte 30) with the talking head as a patch
 * (flag 2: after the planes, or after the colour map without them: u16 x in bytes, u16 y, u16
 * width in bytes, u16 height, then 8 planes of that rectangle), and the sound of the second
 * video. The frame rate is the loop's (the talking head is sampled at it). The palette is the
 * last video's of the pair (as fheroes2's screen palette). CHOOSEW: the campaign choice (the
 * CHOOSE loop with its short narration; flag 4: the sound plays once, not when the player loops
 * the picture). */
typedef struct {
    const char *name, *loop;
    int16_t x, y;  /* the talking head's place (640 x 480), < 0: a narration only */
    int8_t once;   /* the loop's length, the sound once (CHOOSEW) */
} Scene;

static const Scene scenes[] = {
    { "GOOD01V", "GOOD01", 348, 420, 0 }, { "GOOD02W", "GOOD02", -1, -1, 0 }, { "GOOD03QW", "GOOD03", -1, -1, 0 },
    { "GOOD04W", "GOOD04", -1, -1, 0 },   { "GOOD05V", "GOOD05", 88, 345, 0 }, { "GOOD06AV", "GOOD06", 280, 186, 0 },
    /* fheroes2 gives GOOD06BV no offset (the corner); the place of GOOD06AV on the same loop here */
    { "GOOD06BV", "GOOD06", 280, 186, 0 }, { "GOOD07QW", "GOOD07", -1, -1, 0 }, { "GOOD09W", "GOOD09", -1, -1, 0 },
    { "GOOD10W", "GOOD10", -1, -1, 0 },   { "LIBRARYW", "LIBRARY", -1, -1, 0 }, { "EVIL01V", "EVIL01", 366, 403, 0 },
    { "EVIL02W", "EVIL02", -1, -1, 0 },   { "EVIL03QW", "EVIL03", -1, -1, 0 },  { "EVIL05AV", "EVIL05", 87, 345, 0 },
    { "EVIL05BV", "EVIL05", 87, 345, 0 }, { "RBETRAYV", "EVIL05", 87, 345, 0 }, { "EVIL06AW", "EVIL06", -1, -1, 0 },
    { "EVIL06BW", "EVIL06", -1, -1, 0 },  { "EVIL07W", "EVIL07", -1, -1, 0 },   { "EVIL09W", "EVIL09", -1, -1, 0 },
    { "EVIL11W", "EVIL10", -1, -1, 0 },   { "MIXPOL1", "POL1", -1, -1, 0 },     { "MIXPOL2", "POL2", -1, -1, 0 },
    { "MIXPOL3", "POL3", -1, -1, 0 },     { "MIXPOL4", "POL4", -1, -1, 0 },     { "MIXPOL5", "POL5", -1, -1, 0 },
    { "MIXPOL6", "POL6", -1, -1, 0 },     { "MIXPOL7", "POL7", -1, -1, 0 },     { "MIXPOL8", "POL8", -1, -1, 0 },
    { "MIXDES9", "DES9", -1, -1, 0 },     { "MIXDES10", "DES10", -1, -1, 0 },   { "MIXDES11", "DES11", -1, -1, 0 },
    { "MIXDES12", "DES12", -1, -1, 0 },   { "MIXDES13", "DES13", -1, -1, 0 },   { "MIXDES14", "DES14", -1, -1, 0 },
    { "MIXDES15", "DES15", -1, -1, 0 },   { "MIXWIZ16", "WIZ16", -1, -1, 0 },   { "MIXWIZ17", "WIZ17", -1, -1, 0 },
    { "MIXWIZ18", "WIZ18", -1, -1, 0 },   { "MIXWIZ19", "WIZ19", -1, -1, 0 },   { "MIXWIZ20", "WIZ20", -1, -1, 0 },
    { "MIXVOY21", "VOY21", -1, -1, 0 },   { "MIXVOY22", "VOY22", -1, -1, 0 },   { "MIXVOY23", "VOY23", -1, -1, 0 },
    { "MIXVOY24", "VOY24", -1, -1, 0 },   { "MIXVOY25", "VOY25", -1, -1, 0 },   { "CHOOSEW", "CHOOSE", -1, -1, 1 },
};

/* The picture of the decoder's frame, scaled down by sx, sy, into out (ow wide) at (dx, dy). */
static void scale_into(const Smk *s, uint32_t sx, uint32_t sy, uint8_t *out, uint32_t ow, uint32_t oh, int dx, int dy)
{
    uint32_t x, y, sw = s->w / sx, sh = s->h / sy;
    for (y = 0; y < sh; y++) {
        const uint8_t *row = s->pix + (size_t)y * sy * s->w;
        if ((int)y + dy < 0 || (uint32_t)((int)y + dy) >= oh)
            continue;
        for (x = 0; x < sw; x++)
            if ((int)x + dx >= 0 && (uint32_t)((int)x + dx) < ow)
                out[(size_t)((int)y + dy) * ow + (uint32_t)((int)x + dx)] = pick(row + x * sx, s->w, (int)sx, (int)sy, s->pal);
    }
}

/* Chunky rectangle (x0 bytes .. x0 + bw bytes, rows y0 .. y0 + h) of a w-wide picture to planes. */
static void to_planes(const uint8_t *chunky, uint32_t w, uint32_t x0b, uint32_t y0, uint32_t bw, uint32_t h, uint8_t *planes)
{
    uint32_t x, y, p, plane = bw * h;
    memset(planes, 0, 8 * (size_t)plane);
    if (conv_rtg) { /* chunky: bw * 8 bytes a row */
        for (y = 0; y < h; y++)
            memcpy(planes + (size_t)y * bw * 8, chunky + (size_t)(y0 + y) * w + x0b * 8, (size_t)bw * 8);
        return;
    }
    for (y = 0; y < h; y++)
        for (x = 0; x < bw * 8; x++) {
            uint8_t c = chunky[(size_t)(y0 + y) * w + x0b * 8 + x], bit = (uint8_t)(0x80 >> (x & 7));
            uint32_t at = y * bw + x / 8;
            for (p = 0; p < 8; p++, c >>= 1)
                if (c & 1)
                    planes[p * plane + at] |= bit;
        }
}

static int scene_convert(const char *name, const char *const *dirs, int ndirs, const char *outdir, const VideoOpts *o,
                         unsigned long *bytes)
{
    const Scene *sc = NULL;
    char lsrc[700], isrc[700], dst[700], file[64];
    Smk L, I;
    int8_t *pcm = NULL;
    size_t npcm = 0, cap = 0, i;
    uint32_t sx = 1, sy = 1, ow, oh, plane, nl, nout, lead, j, rate = 0, *acut, prev = 0, to, dur_us;
    uint32_t pbx = 0, pby = 0, pbw = 0, pbh = 0, iw = 0, ih = 0;
    int track = -1, t, ix = 0, iy = 0;
    uint8_t **loop, *chunky, *chunk;
    FILE *f;
    for (i = 0; i < sizeof scenes / sizeof *scenes; i++)
        if (!strcmp(scenes[i].name, name))
            sc = &scenes[i];
    if (!sc)
        return 1; /* not a scene: an ordinary video */
    if (!find_video(sc->loop, dirs, ndirs, lsrc, sizeof lsrc) || !find_video(sc->name, dirs, ndirs, isrc, sizeof isrc)) {
        printf("video %s: %s or %s not found (skipped)\n", name, sc->loop, sc->name);
        return 1;
    }
    if (smk_open(&L, lsrc) || smk_open(&I, isrc)) {
        fprintf(stderr, "h2conv: %s: not a Smacker video\n", name);
        return -1;
    }
    /* the sound: the second video's */
    for (t = 0; t < SMK_TRACKS; t++)
        if (I.track_rate[t] && I.track_packed[t] < 2) {
            track = t;
            rate = I.track_rate[t];
            break;
        }
    if (track >= 0) {
        I.audio_only = 1;
        for (j = 0; j < I.frames; j++) {
            if (smk_next(&I))
                break;
            take_audio(&I, track, &pcm, &npcm, &cap);
        }
        I.audio_only = 0;
        smk_rewind(&I);
    }
    /* the loop's size decides the scale, as for an ordinary video */
    while (L.w / sx > (uint32_t)o->width || L.h * ((L.flags & 6) ? 2 : 1) / sy > (uint32_t)o->height)
        sx *= 2, sy *= 2;
    if (L.flags & 6)
        sy = sy > 1 ? sy / 2 : 1;
    ow = L.w / sx <= 320 ? 320 : ((L.w / sx) + 63) & ~63u;
    oh = L.h / sy;
    plane = ow / 8 * oh;
    to = L.us_per_frame;
    dur_us = I.frames * I.us_per_frame;
    nl = L.frames;
    nout = sc->once ? (nl > (dur_us + to - 1) / to ? nl : (dur_us + to - 1) / to) : (dur_us + to - 1) / to;
    if (nout < 1)
        nout = 1;
    /* the talking head's patch: its rectangle in whole bytes */
    if (sc->x >= 0) {
        uint32_t isx = sx, isy = sx; /* the head is not Y-doubled: the loop's horizontal scale both ways */
        iw = I.w / isx, ih = I.h / isy;
        ix = sc->x / (int)sx, iy = sc->y / (int)sx;
        pbx = (uint32_t)ix / 8;
        pbw = ((uint32_t)ix + iw + 7) / 8 - pbx;
        pby = (uint32_t)iy;
        pbh = ih;
        if (pbx + pbw > ow / 8)
            pbw = ow / 8 - pbx;
        if (pby + pbh > oh)
            pbh = oh - pby;
    }
    /* the loop's pictures, kept for the patches */
    loop = xcalloc(nl, sizeof *loop);
    for (j = 0; j < nl; j++) {
        if (smk_next(&L))
            break;
        loop[j] = xcalloc(ow, oh);
        scale_into(&L, sx, sy, loop[j], ow, oh, (int)(ow - L.w / sx) / 2, 0);
    }
    nl = j;
    if (!nl)
        die("%s: the loop %s has no frames", name, sc->loop);
    lead = (uint32_t)((500000 + to - 1) / to);
    if (lead >= nout)
        lead = nout - 1;
    acut = xcalloc(nout + 2, sizeof *acut);
    for (j = 0; j <= nout; j++) {
        uint64_t a = rate ? (uint64_t)j * to * rate / 1000000u : 0;
        if (a > npcm)
            a = npcm;
        acut[j] = (uint32_t)(a & ~(uint64_t)1);
    }
    acut[nout] = (uint32_t)npcm;
    chunky = xcalloc(ow, oh);
    chunk = xmalloc(CDXL_HEADER + CDXL_PALETTE + 8 * (size_t)plane + 8 + 8 * (size_t)pbw * pbh + npcm + 16);
    snprintf(file, sizeof file, "%s.cdxl", name);
    join(dst, sizeof dst, outdir, file);
    if (!(f = fopen(dst, "wb")))
        die("cannot create %s", dst);
    printf("video %s: scene of %s (%ux%u, %u frames at %.2f fps) and %s (%ux%u%s, %.1f s, sound %u Hz) -> %ux%ux8, %u frames\n",
           name, sc->loop, L.w, L.h, L.frames, 1e6 / L.us_per_frame, sc->name, I.w, I.h, sc->x >= 0 ? " at its place" : ", sound only",
           dur_us / 1e6, rate, ow, oh, nout);
    fflush(stdout);
    for (j = 0; j < nout; j++) {
        uint32_t li = j % nl, a0, a1, alen, size;
        int ref = j >= nl;
        uint8_t *h = chunk, *p;
        const uint8_t *pal = L.pal;
        if (sc->x >= 0) {
            /* the head's frame at this time; its palette is the screen's */
            uint32_t want = (uint32_t)((uint64_t)j * to / I.us_per_frame);
            if (want >= I.frames)
                want = I.frames - 1;
            while (I.cur <= want)
                if (smk_next(&I))
                    break;
            pal = I.pal;
        }
        if (j == 0)
            a0 = 0, a1 = acut[lead + 1 < nout ? lead + 1 : nout];
        else if (j + lead < nout)
            a0 = acut[j + lead], a1 = acut[j + lead + 1];
        else
            a0 = a1 = (uint32_t)npcm;
        if (sc->once && j * to >= dur_us + 1000000u) /* CHOOSEW: no sound past the narration */
            a0 = a1;
        alen = a1 > a0 ? a1 - a0 : 0;
        if (alen & 1)
            alen++;
        memset(h, 0, CDXL_HEADER);
        put32(h + 6, prev);
        put32(h + 10, j + 1);
        put16(h + 14, ow);
        put16(h + 16, oh);
        h[19] = 8;
        put16(h + 20, CDXL_PALETTE);
        put16(h + 22, alen);
        put16(h + 24, rate);
        h[26] = (uint8_t)((1000000 + to / 2) / to);
        put16(h + 27, (unsigned)((to + 50) / 100));
        h[29] = (uint8_t)((ref ? 1 : 0) | (sc->x >= 0 ? 2 : 0) | (sc->once ? 4 : 0));
        put16(h + 30, ref ? li + 1 : 0);
        memcpy(h + CDXL_HEADER, pal, CDXL_PALETTE);
        p = h + CDXL_HEADER + CDXL_PALETTE;
        if (conv_rtg)
            h[1] = CDXL_INFO_CHUNKY;
        if (!ref) {
            uint32_t x, y, q;
            const uint8_t *src = loop[li];
            memset(p, 0, 8 * (size_t)plane);
            if (conv_rtg)
                memcpy(p, src, (size_t)ow * oh);
            for (y = 0; y < oh && !conv_rtg; y++)
                for (x = 0; x < ow; x++) {
                    uint8_t c = src[(size_t)y * ow + x], bit = (uint8_t)(0x80 >> (x & 7));
                    uint32_t at = y * (ow / 8) + x / 8;
                    for (q = 0; q < 8; q++, c >>= 1)
                        if (c & 1)
                            p[q * plane + at] |= bit;
                }
            p += 8 * plane;
        }
        if (sc->x >= 0) {
            /* the loop frame under the head, the head over it */
            memcpy(chunky, loop[li], (size_t)ow * oh);
            scale_into(&I, sx, sx, chunky, ow, oh, ix, iy);
            put16(p, pbx), put16(p + 2, pby), put16(p + 4, pbw), put16(p + 6, pbh);
            to_planes(chunky, ow, pbx, pby, pbw, pbh, p + 8);
            p += 8 + 8 * (size_t)pbw * pbh;
        }
        if (alen) {
            memcpy(p, pcm + a0, a1 - a0);
            if (alen > a1 - a0)
                p[alen - 1] = 0;
            p += alen;
        }
        size = (uint32_t)(p - h);
        put32(h + 2, size);
        if (fwrite(chunk, 1, size, f) != size)
            die("write error on %s", dst);
        prev = size;
        *bytes += size;
    }
    if (fclose(f))
        die("write error on %s", dst);
    printf("  %s: %lu KB\n", file, *bytes / 1024);
    for (j = 0; j < nl; j++)
        free(loop[j]);
    free(loop);
    free(chunk);
    free(chunky);
    free(acut);
    free(pcm);
    smk_close(&L);
    smk_close(&I);
    return 0;
}
