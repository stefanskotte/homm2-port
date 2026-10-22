/* The CDXL video player (see video.h). fheroes2 reference: game/game_video.cpp ShowVideo. */
#include "video.h"

#include <devices/inputevent.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

#include "../common/layout.h"
#include "assets.h"
#include "audio.h"
#include "display.h"
#include "text.h"

#define HDR 32
#define VW 320
#define ROWB (VW / 8)
#define RING 32768UL           /* the sound ring: 1.5 s at 22 kHz */
#define LIST_WORDS 1200
#define MAXBUF 3
#define BLANK_BYTES 128        /* the blank list, and the null sprite at BLANK_SPRITE */
#define BLANK_SPRITE 96

static UWORD *blank_mem;
static VideoStats vs;
static ULONG test_ms;
static const char *test_prefix;
static const UWORD *test_frames;
static int test_n;

const VideoStats *video_stats(void) { return &vs; }

void video_test(ULONG ms, const char *prefix, const UWORD *frames, int n)
{
    test_ms = ms;
    test_prefix = prefix;
    test_frames = frames;
    test_n = n;
}

static inline ULONG be32(const UBYTE *p) { return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3]; }
static inline UWORD be16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }

static void video_path(char *buf, ULONG size, const char *dir, const char *name)
{
    strncpy(buf, dir, size - 1);
    buf[size - 1] = 0;
    AddPart(buf, "video", size);
    AddPart(buf, name, size);
    strncat(buf, ".cdxl", size - strlen(buf) - 1);
}

BOOL video_available(const char *dir, const char *name)
{
    char path[200];
    BPTR l;
    video_path(path, sizeof path, dir, name);
    if ((l = Lock(path, ACCESS_READ)))
        UnLock(l);
    return l != 0;
}

/* The blank list: no planes, black, the sprites on an empty sprite. Kept until video_free. */
static BOOL blank_get(void)
{
    Cop c;
    int s;
    if (blank_mem)
        return TRUE;
    if (!(blank_mem = AllocMem(BLANK_BYTES, MEMF_CHIP | MEMF_CLEAR)))
        return FALSE;
    cop_init(&c, blank_mem, BLANK_SPRITE / 2);
    cop_move(&c, R_BPLCON0, 0x0200);
    cop_move(&c, R_COLOR, 0x0000);
    for (s = 0; s < 8; s++)
        cop_ptr(&c, (UWORD)(R_SPRPT + 4 * s), (UBYTE *)blank_mem + BLANK_SPRITE);
    cop_end(&c);
    return TRUE;
}

void video_free(void)
{
    if (blank_mem)
        FreeMem(blank_mem, BLANK_BYTES);
    blank_mem = NULL;
}

/* A frame's copper list: 320 x h lores, 8 planes, 64-bit fetch, centred in the PAL screen,
 * the frame's 256 colours (24-bit through the AGA banks, high then low nibbles). */
static void build_list(UWORD *mem, const UBYTE *planes, UWORD h, const UBYTE *rgb)
{
    Cop c;
    UWORD vs0 = (UWORD)(DISP_FIRST_LINE + (256 - h) / 2), ve = (UWORD)(vs0 + h), bank, i, b3 = 0x0C20; /* BRDRBLNK */
    int p;
    cop_init(&c, mem, LIST_WORDS);
    cop_move(&c, R_FMODE, 0x0003);
    cop_move(&c, R_BPLCON0, 0x0211); /* lores, colour, 8 planes, ECSENA */
    cop_move(&c, R_BPLCON1, 0);
    cop_move(&c, R_BPLCON2, 0x0224);
    cop_move(&c, R_BPLCON4, 0x0011);
    cop_move(&c, R_DIWSTRT, (UWORD)(((vs0 & 0xFF) << 8) | 0x81));
    cop_move(&c, R_DIWSTOP, (UWORD)(((ve & 0xFF) << 8) | 0xC1));
    cop_move(&c, R_DIWHIGH, (UWORD)(0x2000 | ((ve >> 8) << 8) | (vs0 >> 8)));
    cop_move(&c, R_DDFSTRT, 0x0038);
    cop_move(&c, R_DDFSTOP, 0x00B8);
    cop_move(&c, R_BPL1MOD, 0);
    cop_move(&c, R_BPL2MOD, 0);
    for (p = 0; p < 8; p++)
        cop_ptr(&c, (UWORD)(R_BPLPT + 4 * p), planes + (ULONG)p * ROWB * h);
    for (p = 0; p < 8; p++)
        cop_ptr(&c, (UWORD)(R_SPRPT + 4 * p), (UBYTE *)blank_mem + BLANK_SPRITE);
    for (bank = 0; bank < 8; bank++) {
        const UBYTE *q = rgb + bank * 32 * 3;
        cop_move(&c, R_BPLCON3, (UWORD)(b3 | (bank << 13)));
        for (i = 0; i < 32; i++, q += 3)
            cop_move(&c, (UWORD)(R_COLOR + 2 * i), (UWORD)(((q[0] & 0xF0) << 4) | (q[1] & 0xF0) | (q[2] >> 4)));
        q = rgb + bank * 32 * 3;
        cop_move(&c, R_BPLCON3, (UWORD)(b3 | (bank << 13) | 0x0200));
        for (i = 0; i < 32; i++, q += 3)
            cop_move(&c, (UWORD)(R_COLOR + 2 * i), (UWORD)(((q[0] & 0x0F) << 8) | ((q[1] & 0x0F) << 4) | (q[2] & 0x0F)));
    }
    cop_move(&c, R_BPLCON3, b3);
    cop_end(&c);
}

/* ---------------------------------------------------------------- the subtitle */

static UBYTE *sub_glyph, *sub_edge; /* masks, sub_bpr bytes x sub_h rows, at byte column sub_x */
static UWORD sub_bpr, sub_h, sub_x, sub_y;

static void sub_free(void)
{
    FreeVec(sub_glyph);
    sub_glyph = sub_edge = NULL;
}

/* The text drawn once with the game's fonts into scratch planes; its light pixels are the
 * glyphs, a black contour around them (fheroes2 Subtitle: CreateContour). */
static BOOL sub_prepare(const VideoSub *s)
{
    UBYTE *scratch, *pl[8];
    UWORD w = 0, h = 2, x0, bx;
    ULONG psize;
    WORD y, x;
    int k, p;
    for (k = 0; k < s->lines && k < VIDEO_SUB_LINES; k++) {
        UWORD tw = text_width(s->text[k], s->font[k]);
        if (tw > w)
            w = tw;
        h = (UWORD)(h + text_height(s->font[k]) + 2);
    }
    w = (UWORD)(w + 2);
    x0 = (UWORD)(s->x - w / 2 < 0 ? 0 : s->x - w / 2 + w > VW ? VW - w : s->x - w / 2);
    bx = (UWORD)(x0 / 8);
    sub_bpr = (UWORD)((x0 - bx * 8 + w + 7) / 8);
    if (bx + sub_bpr > ROWB)
        sub_bpr = (UWORD)(ROWB - bx);
    sub_h = h;
    sub_x = bx;
    sub_y = (UWORD)s->y;
    psize = (ULONG)sub_bpr * h;
    if (!(scratch = AllocVec(psize * 10, MEMF_ANY | MEMF_CLEAR)))
        return FALSE;
    for (p = 0; p < 8; p++)
        pl[p] = scratch + p * psize;
    y = 1;
    for (k = 0; k < s->lines && k < VIDEO_SUB_LINES; k++) {
        UWORD tw = text_width(s->text[k], s->font[k]);
        text_draw(pl, sub_bpr, (WORD)(x0 - bx * 8 + (w - tw) / 2), y, s->text[k], s->font[k], UI_TEXT_WHITE);
        y = (WORD)(y + text_height(s->font[k]) + 2);
    }
    sub_glyph = scratch;               /* plane 0's place: the masks are built over planes 0, 1 */
    sub_edge = scratch + 8 * psize;    /* the 9th and 10th plane's room */
    {
        UBYTE *g = scratch + 9 * psize;
        memset(g, 0, psize);
        for (y = 0; y < (WORD)h; y++)
            for (x = 0; x < (WORD)(sub_bpr * 8); x++) {
                ULONG at = (ULONG)y * sub_bpr + (ULONG)(x >> 3);
                UBYTE bit = (UBYTE)(0x80 >> (x & 7)), c = 0;
                for (p = 0; p < 8; p++)
                    if (pl[p][at] & bit)
                        c |= (UBYTE)(1 << p);
                if (c && pal[c * 3] + pal[c * 3 + 1] + pal[c * 3 + 2] > 3 * 96)
                    g[at] |= bit;
            }
        memset(sub_edge, 0, psize);
        for (y = 0; y < (WORD)h; y++)
            for (x = 0; x < (WORD)(sub_bpr * 8); x++) {
                int dy, dx, on = 0;
                ULONG at = (ULONG)y * sub_bpr + (ULONG)(x >> 3);
                UBYTE bit = (UBYTE)(0x80 >> (x & 7));
                if (g[at] & bit)
                    continue;
                for (dy = -1; dy <= 1 && !on; dy++)
                    for (dx = -1; dx <= 1 && !on; dx++) {
                        int yy = y + dy, xx = x + dx;
                        if (yy >= 0 && yy < h && xx >= 0 && xx < sub_bpr * 8 &&
                            (g[(ULONG)yy * sub_bpr + (ULONG)(xx >> 3)] & (0x80 >> (xx & 7))))
                            on = 1;
                    }
                if (on)
                    sub_edge[at] |= bit;
            }
        memcpy(scratch, g, psize); /* the glyphs where plane 0 was */
    }
    return TRUE;
}

/* Over a frame's planes, in its own palette's whitest and blackest colours. */
static void sub_draw(UBYTE *planes, UWORD h, const UBYTE *rgb)
{
    int white = 0, black = 0, bw = -1, bb = 1 << 20, i, p;
    UWORD y, b;
    for (i = 0; i < 256; i++) {
        int l = rgb[i * 3] + rgb[i * 3 + 1] + rgb[i * 3 + 2];
        if (l > bw)
            bw = l, white = i;
        if (l < bb)
            bb = l, black = i;
    }
    for (y = 0; y < sub_h && sub_y + y < h; y++) {
        const UBYTE *g = sub_glyph + (ULONG)y * sub_bpr, *e = sub_edge + (ULONG)y * sub_bpr;
        for (p = 0; p < 8; p++) {
            UBYTE *row = planes + (ULONG)p * ROWB * h + (ULONG)(sub_y + y) * ROWB + sub_x;
            UBYTE wb = (UBYTE)((white >> p) & 1 ? 0xFF : 0), kb = (UBYTE)((black >> p) & 1 ? 0xFF : 0);
            for (b = 0; b < sub_bpr; b++)
                row[b] = (UBYTE)((row[b] & (UBYTE) ~(g[b] | e[b])) | (g[b] & wb) | (e[b] & kb));
        }
    }
}

/* ---------------------------------------------------------------- playing */

static BPTR fh;
static UBYTE *ring;
static ULONG wpos, rate, t_audio;
static BOOL sound;

static ULONG played(void)
{
    return sound ? (ULONG)((unsigned long long)us_since(t_audio) * rate / 1000000ULL) : 0;
}

/* Sound bytes of a frame into the ring at its place in the stream; what is past already is
 * dropped (the pictures stay in step). */
static void push_audio(const UBYTE *src, ULONG len, BOOL started)
{
    ULONG at, n;
    if (!sound || !len)
        return;
    if (started) {
        ULONG p = played() + rate / 50;
        if (wpos < p) {
            ULONG skip = p - wpos;
            if (skip >= len) {
                wpos += len;
                return;
            }
            src += skip, len -= skip, wpos += skip;
        }
        while (wpos + len > played() + RING - 64) /* far ahead: wait (does not happen) */
            display_wait_frame();
    }
    while (len) {
        at = wpos % RING;
        n = RING - at < len ? RING - at : len;
        CopyMem((APTR)src, ring + 2 + at, n);
        src += n, len -= n, wpos += n;
    }
}

static BOOL input_skip(void)
{
    struct Window *w = display_window();
    struct IntuiMessage *m;
    BOOL hit = FALSE;
    if (!w)
        return FALSE;
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        if ((m->Class == IDCMP_MOUSEBUTTONS && (m->Code == SELECTDOWN || m->Code == MENUDOWN)) ||
            (m->Class == IDCMP_RAWKEY && !(m->Code & IECODE_UP_PREFIX)))
            hit = TRUE;
        ReplyMsg((struct Message *)m);
    }
    return hit;
}

static void test_shot(ULONG frame)
{
    int i;
    char path[64];
    BPTR f;
    for (i = 0; i < test_n; i++)
        if (test_frames[i] == frame && test_prefix) {
            snprintf(path, sizeof path, "HOMM2:out/shot.%s%02d", test_prefix, i);
            if ((f = Open(path, MODE_NEWFILE))) {
                FPuts(f, "0");
                Close(f);
            }
        }
}

int video_play(const char *dir, const char *name, int flags, const VideoSub *sub)
{
    char path[200];
    UBYTE hdr[HDR], next[HDR];
    UBYTE *buf[MAXBUF] = { NULL }, *skipbuf = NULL;
    UWORD *list[MAXBUF] = { NULL };
    ULONG bufsize = 0, chunk0, palsize, h, period, t0 = 0, kt = 0, frame_no = 0, shows[2] = { 0, 0 }, read_avg = 0, skipsize;
    BOOL have_next, skipped = FALSE, sub_on = FALSE;
    int nbuf = 0, b, i, rc = VIDEO_DONE;
    ULONG chip0 = AvailMem(MEMF_CHIP);
    memset(&vs, 0, sizeof vs);
    video_path(path, sizeof path, dir, name);
    if (!(fh = Open(path, MODE_OLDFILE)))
        return VIDEO_MISSING;
    if (Read(fh, hdr, HDR) != HDR || hdr[0] > 1 || hdr[19] != 8 || be16(hdr + 14) != VW || be16(hdr + 16) > 256 ||
        (palsize = be16(hdr + 20)) != (hdr[0] == 0 ? 768UL : 512UL)) {
        Close(fh);
        return VIDEO_BAD;
    }
    h = be16(hdr + 16);
    chunk0 = be32(hdr + 2);
    rate = be16(hdr + 24) ? audio_stream_rate() : 0;
    period = be16(hdr + 27) ? (ULONG)be16(hdr + 27) * 100 : hdr[26] ? 1000000UL / hdr[26] : 66667;
    if (chunk0 < HDR + palsize + 8 * ROWB * h) {
        Close(fh);
        return VIDEO_BAD;
    }
    bufsize = chunk0 + HDR; /* a frame and the next one's header */
    skipsize = chunk0 - HDR - palsize - 8 * ROWB * h + HDR;
    /* the memory: blank list, sound ring, three frame buffers (two if chip RAM is short) */
    if (!blank_get())
        goto nomem;
    display_show(blank_mem, blank_mem);
    sound = FALSE;
    ring = NULL;
    if (rate && !(ring = AllocMem(RING + 2, MEMF_CHIP | MEMF_CLEAR)))
        goto nomem;
    if (!(skipbuf = AllocVec(skipsize + 16, MEMF_ANY)))
        goto nomem;
    for (nbuf = 0; nbuf < MAXBUF; nbuf++) {
        if (AvailMem(MEMF_CHIP | MEMF_LARGEST) < bufsize + 64 * 1024 && nbuf >= 2)
            break; /* leave some for the system */
        if (!(buf[nbuf] = AllocMem(bufsize, MEMF_CHIP)) || !(list[nbuf] = AllocMem(LIST_WORDS * 2, MEMF_CHIP))) {
            if (buf[nbuf])
                FreeMem(buf[nbuf], bufsize);
            buf[nbuf] = NULL;
            break;
        }
    }
    if (nbuf < 2)
        goto nomem;
    vs.buffers = (UWORD)nbuf;
    vs.chip = chip0 - AvailMem(MEMF_CHIP);
    if (sub && sub->lines && text_height(UI_FONT_SMALL) && !sub_prepare(sub))
        sub = NULL;
    memcpy(next, hdr, HDR);
    have_next = TRUE;

    /* reads the frame whose header is in next into buf[b], and the header after it */
#define READ_FRAME(b_)                                                                                              \
    do {                                                                                                            \
        ULONG sz_ = be32(next + 2), want_, got_, tr_ = now();                                                       \
        UBYTE *m_ = buf[b_];                                                                                        \
        have_next = FALSE;                                                                                          \
        if (sz_ < HDR + palsize + 8 * ROWB * h || sz_ > chunk0) {                                                   \
            ok = FALSE;                                                                                             \
            break;                                                                                                  \
        }                                                                                                           \
        CopyMem(next, m_, HDR);                                                                                     \
        want_ = sz_;                                                                                                \
        got_ = (ULONG)Read(fh, m_ + HDR, want_);                                                                    \
        if ((LONG)got_ < (LONG)(sz_ - HDR)) {                                                                       \
            ok = FALSE;                                                                                             \
            break;                                                                                                  \
        }                                                                                                           \
        if (got_ == want_) {                                                                                        \
            CopyMem(m_ + sz_, next, HDR);                                                                           \
            have_next = next[19] == 8;                                                                              \
        }                                                                                                           \
        got_ = us_since(tr_);                                                                                       \
        vs.read_us += got_, vs.read_bytes += sz_;                                                                   \
        if (got_ > vs.read_worst_us)                                                                                \
            vs.read_worst_us = got_;                                                                                \
        read_avg = read_avg ? (read_avg * 7 + got_) / 8 : got_;                                                     \
    } while (0)

    {
        BOOL ok = TRUE, started = FALSE;
        b = 0;
        READ_FRAME(0);
        if (!ok)
            rc = VIDEO_BAD;
        else {
            UBYTE *m = buf[0];
            push_audio(m + HDR + palsize + 8 * ROWB * h, be16(m + 22), FALSE);
            if (sub && sub->start_ms == 0) {
                sub_on = TRUE;
                sub_draw(m + HDR + palsize, (UWORD)h, m + HDR);
            }
            build_list(list[0], m + HDR + palsize, (UWORD)h, m + HDR);
            vs.frames = 1;
            if (ring)
                sound = audio_stream_start(ring, RING + 2);
            vs.sound = sound;
            t_audio = t0 = now();
            started = TRUE;
        }
        while (ok) {
            ULONG due = kt * period, el;
            /* the frame in buf[b] at its time (the list takes effect at the next display frame) */
            while ((el = us_since(t0)) + 10000 < due) {
                if (input_skip()) {
                    skipped = TRUE;
                    break;
                }
                display_wait_frame();
            }
            if (skipped)
                break;
            display_show(list[b], list[b]);
            shows[1] = shows[0];
            shows[0] = display_frames();
            vs.shown++;
            if (el > due + 20000)
                vs.late++;
            test_shot(kt);
            if (input_skip()) {
                skipped = TRUE;
                break;
            }
            if (test_ms && us_since(t0) / 1000 >= test_ms)
                break;
            if (!have_next) {
                if (!(flags & VIDEO_LOOP))
                    break;
                if (Seek(fh, 0, OFFSET_BEGINNING) < 0 || Read(fh, next, HDR) != HDR)
                    break;
                have_next = TRUE;
                frame_no = 0;
                vs.loops++;
            }
            /* the frames that cannot be on time are dropped: their sound only */
            for (;;) {
                ULONG nd = (kt + 2) * period;
                el = us_since(t0);
                if (!have_next || el + read_avg <= nd || vs.dropped > vs.shown * 4)
                    break;
                {
                    ULONG sz = be32(next + 2), au = be16(next + 22), skip = sz - HDR - au;
                    LONG got;
                    if (sz > chunk0 || Seek(fh, (LONG)skip, OFFSET_CURRENT) < 0)
                        break;
                    got = Read(fh, skipbuf, au + HDR);
                    if (got < (LONG)au)
                        break;
                    push_audio(skipbuf, au, started);
                    have_next = got == (LONG)(au + HDR) && skipbuf[au + 19] == 8;
                    if (have_next)
                        CopyMem(skipbuf + au, next, HDR);
                    kt++, frame_no++, vs.dropped++;
                }
                if (!have_next)
                    break;
            }
            if (!have_next) {
                if (flags & VIDEO_LOOP)
                    continue;
                break;
            }
            /* the next buffer: free once the list shown before the last one is no longer shown */
            b = (b + 1) % nbuf;
            while (display_frames() <= (nbuf == 2 ? shows[0] : shows[1]))
                display_wait_frame();
            READ_FRAME(b);
            if (!ok)
                break;
            {
                UBYTE *m = buf[b];
                push_audio(m + HDR + palsize + 8 * ROWB * h, be16(m + 22), started);
                if (sub && (kt + 1) * period / 1000 >= sub->start_ms)
                    sub_on = TRUE;
                if (sub_on)
                    sub_draw(m + HDR + palsize, (UWORD)h, m + HDR);
                build_list(list[b], m + HDR + palsize, (UWORD)h, m + HDR);
            }
            kt++, frame_no++;
            if (frame_no + 1 > vs.frames)
                vs.frames = frame_no + 1;
        }
        /* the last frame stays: until the sound has played (at most a second more), or with
         * VIDEO_WAIT until a click */
        if (!skipped) {
            ULONG t1 = now();
            for (;;) {
                if (input_skip()) {
                    skipped = TRUE;
                    break;
                }
                if (sound && played() >= wpos) {
                    audio_stream_stop();
                    sound = FALSE;
                }
                if (!(flags & VIDEO_WAIT) && (!sound || us_since(t1) > 1000000))
                    break;
                if ((flags & VIDEO_WAIT) && test_ms && us_since(t0) / 1000 >= test_ms)
                    break;
                display_wait_frame();
            }
        }
    }
#undef READ_FRAME
    vs.ms = us_since(t0) / 1000;
    vs.fps10 = vs.ms ? vs.shown * 10000 / vs.ms : 0;
    if (skipped && rc == VIDEO_DONE)
        rc = VIDEO_SKIPPED;
    goto out;
nomem:
    rc = VIDEO_NOMEM;
out:
    audio_stream_stop();
    sound = FALSE;
    if (blank_mem) {
        display_show(blank_mem, blank_mem);
        display_wait_frame();
        display_wait_frame();
    }
    sub_free();
    for (i = 0; i < MAXBUF; i++) {
        if (buf[i])
            FreeMem(buf[i], bufsize);
        if (list[i])
            FreeMem(list[i], LIST_WORDS * 2);
    }
    if (ring)
        FreeMem(ring, RING + 2);
    ring = NULL;
    FreeVec(skipbuf);
    Close(fh);
    fh = 0;
    wpos = 0;
    input_skip(); /* the click that ended it */
    return rc;
}
