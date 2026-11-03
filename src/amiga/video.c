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
#include "pointer.h"
#include "text.h"

#define HDR 32
#define VW 320
#define ROWB (VW / 8)
#define RING 32768UL           /* the sound ring: 1.5 s at 22 kHz */
#define LIST_WORDS 1200
#define MAXBUF 3
#define BLANK_BYTES 128        /* the blank list, and the null sprite at BLANK_SPRITE */
#define BLANK_SPRITE 96
#define INFO_CHUNKY 0x80       /* src/conv/video.h CDXL_INFO_CHUNKY: an RTG file's chunky frames */

static UWORD *blank_mem;
static VideoStats vs;
/* video_set_areas: the places a click ends the video at (x, y, w, h on the 640 x 480 screen),
 * the pointer shown; area_hit the one clicked */
static const WORD *areas;
static int nareas, area_hit = -1;
static BOOL with_pointer;
static ULONG test_ms;
static const char *test_prefix;
static const UWORD *test_frames;
static int test_n;

const VideoStats *video_stats(void) { return &vs; }

void video_set_areas(const WORD *rects, int n, BOOL pointer)
{
    areas = rects;
    nareas = rects ? n : 0;
    with_pointer = pointer;
}

int video_area(void) { return area_hit; }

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
static AGA_ONLY BOOL blank_get(void)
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
 * the frame's 256 colours (24-bit through the AGA banks, high then low nibbles). DblPAL: hires
 * pixels (twice the super hires screen's) and every row on two lines (bitplane scan doubling:
 * the modulos alternate, one repeats the row, the other goes on to the next). */
static AGA_ONLY void build_list(UWORD *mem, const UBYTE *planes, UWORD h, const UBYTE *rgb)
{
    Cop c;
    BOOL dbl = disp.mode == DISP_MODE_DBLPAL;
    UWORD vs0 = (UWORD)(DISP_FIRST_LINE + (dbl ? (DISP_FIELD_LINES - 2 * h) / 2 : (256 - h) / 2)), ve = (UWORD)(vs0 + (dbl ? 2 * h : h)), bank,
          i, b3 = 0x0C20; /* BRDRBLNK */
    UWORD diw[3];
    int p;
    if (with_pointer)
        b3 |= DISP_BPLCON3 & 0x00C0; /* the pointer: its sprite pixels as on the game's screens */
    cop_init(&c, mem, LIST_WORDS);
    cop_move(&c, R_FMODE, (UWORD)((with_pointer ? 0x000F : 0x0003) | (dbl ? 0x4000 : 0))); /* 64-bit sprites for the pointer */
    cop_move(&c, R_BPLCON0, dbl ? 0x8211 : 0x0211); /* lores (DblPAL: hires), colour, 8 planes, ECSENA */
    cop_move(&c, R_BPLCON1, DISP_BPLCON1);
    cop_move(&c, R_BPLCON2, 0x0224);
    cop_move(&c, R_BPLCON4, 0x0011);
    if (dbl) {
        /* the screen's window and fetch: 384 pixels a line (as the screen's 704), of the row's 320 */
        display_diw(vs0, ve, &diw[0], &diw[1], &diw[2]);
        cop_move(&c, R_DIWSTRT, diw[0]);
        cop_move(&c, R_DIWSTOP, diw[1]);
        cop_move(&c, R_DIWHIGH, diw[2]);
        cop_move(&c, R_DDFSTRT, DISP_DDFSTRT);
        cop_move(&c, R_DDFSTOP, DISP_DDFSTOP);
        cop_move(&c, R_BPL1MOD, (UWORD)-(ROWB + 8));
        cop_move(&c, R_BPL2MOD, (UWORD)-8);
    } else {
        cop_move(&c, R_DIWSTRT, (UWORD)(((vs0 & 0xFF) << 8) | 0x81));
        cop_move(&c, R_DIWSTOP, (UWORD)(((ve & 0xFF) << 8) | 0xC1));
        cop_move(&c, R_DIWHIGH, (UWORD)(0x2000 | ((ve >> 8) << 8) | (vs0 >> 8)));
        cop_move(&c, R_DDFSTRT, 0x0038);
        cop_move(&c, R_DDFSTOP, 0x00B8);
        cop_move(&c, R_BPL1MOD, 0);
        cop_move(&c, R_BPL2MOD, 0);
    }
    for (p = 0; p < 8; p++)
        cop_ptr(&c, (UWORD)(R_BPLPT + 4 * p), planes + (ULONG)p * ROWB * h);
    for (p = 0; p < 8; p++)
        cop_ptr(&c, (UWORD)(R_SPRPT + 4 * p),
                with_pointer && pointer_sprite(p, 0) ? (UBYTE *)pointer_sprite(p, 0) : (UBYTE *)blank_mem + BLANK_SPRITE);
    if (with_pointer)
        cop_move(&c, R_BPLCON4, 0x00FF); /* sprite colours from 240 (the pointer's 249..251) */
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
    if (with_pointer) { /* the pointer's colours over the video's */
        const UBYTE *q = pal + UI_POINTER_COLOUR * 3;
        cop_move(&c, R_BPLCON3, (UWORD)(b3 | (7 << 13)));
        for (i = 0; i < 3; i++)
            cop_move(&c, (UWORD)(R_COLOR + 2 * (UI_POINTER_COLOUR - 224 + i)),
                     (UWORD)(((q[i * 3] & 0xF0) << 4) | (q[i * 3 + 1] & 0xF0) | (q[i * 3 + 2] >> 4)));
        cop_move(&c, R_BPLCON3, (UWORD)(b3 | (7 << 13) | 0x0200));
        for (i = 0; i < 3; i++)
            cop_move(&c, (UWORD)(R_COLOR + 2 * (UI_POINTER_COLOUR - 224 + i)),
                     (UWORD)(((q[i * 3] & 0x0F) << 8) | ((q[i * 3 + 1] & 0x0F) << 4) | (q[i * 3 + 2] & 0x0F)));
    }
    cop_move(&c, R_BPLCON3, b3);
    cop_end(&c);
}

#ifdef H2_RTG
/* Everything outside the picture is pen 0 once the screen is cleared (a bigger mode's surround,
 * the rows above and below), but a video's own palette may have any colour there (H2XINTRO's is
 * near white). So the screen is cleared to the frame's darkest pen instead, when that pen changes:
 * no frame's pixels are touched. rtg_surround: the pen it is cleared to now. */
static UWORD rtg_surround;
static void rtg_dark_surround(const UBYTE *rgb)
{
    UWORD i, pen = 0, best = (UWORD)rgb[0] + rgb[1] + rgb[2];
    for (i = 1; best && i < 256; i++) {
        const UBYTE *q = rgb + i * 3;
        UWORD l = (UWORD)q[0] + q[1] + q[2];
        if (l < best)
            best = l, pen = i;
    }
    if (pen != rtg_surround) {
        display_clear((UBYTE)pen);
        rtg_surround = pen;
    }
}

/* RTG: a frame (chunky, VW x h) shown: its palette, then its pixels doubled to 640 x 2h in the
 * middle of the screen (the rows the video leaves black once, at the start). */
static UBYTE *dbl_row; /* two rows of 640 */
static void rtg_present(const UBYTE *pix, UWORD h, const UBYTE *rgb)
{
    UWORD y, x;
    WORD top = (WORD)((480 - 2 * h) / 2);
    if (!dbl_row && !(dbl_row = AllocVec(2 * 640, MEMF_ANY)))
        return;
    rtg_dark_surround(rgb);
    display_palette(rgb);
    for (y = 0; y < h; y++) {
        const UBYTE *s = pix + (ULONG)y * VW;
        UBYTE *d = dbl_row;
        for (x = 0; x < VW; x++, d += 2)
            d[0] = d[1] = s[x];
        CopyMem(dbl_row, dbl_row + 640, 640);
        display_write(dbl_row, 640, 0, (WORD)(top + 2 * y), 640, 2);
    }
    display_pointer_show(with_pointer);
    display_pointer_update();
}
#endif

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
#ifdef H2_RTG
/* RTG: the masks a byte per pixel (sub_bpr pixels a row, at pixel column sub_x). */
static BOOL sub_prepare(const VideoSub *s)
{
    UBYTE *scratch, *pl[8], *g;
    UWORD w = 0, h = 2, x0;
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
    sub_bpr = w;
    if (x0 + sub_bpr > VW)
        sub_bpr = (UWORD)(VW - x0);
    sub_h = h, sub_x = x0, sub_y = (UWORD)s->y;
    psize = (ULONG)sub_bpr * h;
    if (!(scratch = AllocVec(psize * 3, MEMF_ANY | MEMF_CLEAR)))
        return FALSE;
    for (p = 0; p < 8; p++)
        pl[p] = scratch;
    y = 1;
    for (k = 0; k < s->lines && k < VIDEO_SUB_LINES; k++) {
        UWORD tw = text_width(s->text[k], s->font[k]);
        text_draw(pl, sub_bpr, (WORD)((w - tw) / 2), y, s->text[k], s->font[k], UI_TEXT_WHITE);
        y = (WORD)(y + text_height(s->font[k]) + 2);
    }
    g = scratch + psize;
    for (k = 0; k < (int)psize; k++) {
        UBYTE c = scratch[k];
        g[k] = (UBYTE)(c && pal[c * 3] + pal[c * 3 + 1] + pal[c * 3 + 2] > 3 * 96);
    }
    sub_edge = scratch + 2 * psize;
    for (y = 0; y < (WORD)h; y++)
        for (x = 0; x < (WORD)sub_bpr; x++) {
            int dy, dx, on = 0;
            if (g[(ULONG)y * sub_bpr + x])
                continue;
            for (dy = -1; dy <= 1 && !on; dy++)
                for (dx = -1; dx <= 1 && !on; dx++) {
                    int yy = y + dy, xx = x + dx;
                    if (yy >= 0 && yy < h && xx >= 0 && xx < sub_bpr && g[(ULONG)yy * sub_bpr + xx])
                        on = 1;
                }
            sub_edge[(ULONG)y * sub_bpr + x] = (UBYTE)on;
        }
    memcpy(scratch, g, psize); /* the glyphs at the start: sub_free frees it */
    sub_glyph = scratch;
    return TRUE;
}

static void sub_draw(UBYTE *pix, UWORD h, const UBYTE *rgb)
{
    int white = 0, black = 0, bw = -1, bb = 1 << 20, i;
    UWORD y, x;
    for (i = 0; i < 256; i++) {
        int l = rgb[i * 3] + rgb[i * 3 + 1] + rgb[i * 3 + 2];
        if (l > bw)
            bw = l, white = i;
        if (l < bb)
            bb = l, black = i;
    }
    for (y = 0; y < sub_h && sub_y + y < h; y++) {
        const UBYTE *g = sub_glyph + (ULONG)y * sub_bpr, *e = sub_edge + (ULONG)y * sub_bpr;
        UBYTE *row = pix + (ULONG)(sub_y + y) * VW + sub_x;
        for (x = 0; x < sub_bpr; x++)
            if (g[x])
                row[x] = (UBYTE)white;
            else if (e[x])
                row[x] = (UBYTE)black;
    }
}
#else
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

#endif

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
        if (nareas) { /* only a click on an area (or its number key) ends it */
            int i;
            if (m->Class == IDCMP_MOUSEMOVE || m->Class == IDCMP_MOUSEBUTTONS) {
                if (with_pointer)
                    pointer_move(m->MouseX, m->MouseY);
                if (m->Class == IDCMP_MOUSEBUTTONS && m->Code == SELECTDOWN)
                    for (i = 0; i < nareas && !hit; i++)
                        if (m->MouseX >= areas[i * 4] && m->MouseX < areas[i * 4] + areas[i * 4 + 2] && m->MouseY >= areas[i * 4 + 1] &&
                            m->MouseY < areas[i * 4 + 1] + areas[i * 4 + 3])
                            area_hit = i, hit = TRUE;
            } else if (m->Class == IDCMP_RAWKEY && !(m->Code & IECODE_UP_PREFIX) && m->Code >= 0x01 && m->Code < 0x01 + nareas) {
                area_hit = m->Code - 0x01; /* the keys 1, 2, ... */
                hit = TRUE;
            }
        } else if ((m->Class == IDCMP_MOUSEBUTTONS && (m->Code == SELECTDOWN || m->Code == MENUDOWN)) ||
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

/* The scenes' frames (h2conv's campaign scenes, src/conv/video.c): byte 29 of a frame's header
 * has 1 (no planes: the picture of frame be16(30) again), 2 (a patch after the planes: u16 x in
 * bytes, y, width in bytes, height, 8 planes of it), 4 (the sound plays once). offs[]: the file
 * offsets of the frames read so far (frame number - 1), for the pictures shown again. */
#define OFFS 512
static ULONG fpos, offs[OFFS];
static UBYTE *tailbuf;

static void apply_patch(const UBYTE *p, UBYTE *planes, ULONG h)
{
    UWORD bx = be16(p), y = be16(p + 2), bw = be16(p + 4), ph = be16(p + 6), r;
    const UBYTE *d = p + 8;
    int q;
    if (bx + bw > ROWB || y + ph > h)
        return;
#ifdef H2_RTG /* chunky: bw * 8 pixels a row at pixel bx * 8 */
    for (q = 0, r = 0; r < ph; r++)
        CopyMem((APTR)(d + (ULONG)r * bw * 8), planes + (ULONG)(y + r) * VW + bx * 8, (ULONG)bw * 8);
    (void)q;
    return;
#endif
    for (q = 0; q < 8; q++)
        for (r = 0; r < ph; r++)
            CopyMem((APTR)(d + ((ULONG)q * ph + r) * bw), planes + (ULONG)q * ROWB * h + (ULONG)(y + r) * ROWB + bx, bw);
}

static ULONG patch_size(const UBYTE *p) { return 8 + 8UL * be16(p + 4) * be16(p + 6); }

/* The frame whose header is in next into m (header, colour map, planes; with a patch applied),
 * the header after it into next (*have_next); *aud: its sound. FALSE if the file is bad. */
static BOOL read_chunk(UBYTE *m, UBYTE *next, ULONG palsize, ULONG h, ULONG chunk0, BOOL *have_next, const UBYTE **aud)
{
    ULONG sz = be32(next + 2), frame = be32(next + 10), planes = 8UL * ROWB * h, after;
    UBYTE f = next[29];
    LONG got;
    *have_next = FALSE;
    if (sz > chunk0 || sz < HDR + palsize + ((f & 1) ? 0 : planes))
        return FALSE;
    if (frame >= 1 && frame <= OFFS)
        offs[frame - 1] = fpos;
    CopyMem(next, m, HDR);
    if (!(f & 1)) {
        got = Read(fh, m + HDR, sz);
        if (got < (LONG)(sz - HDR))
            return FALSE;
        *aud = m + HDR + palsize + planes;
        if (f & 2) {
            apply_patch(*aud, m + HDR + palsize, h);
            *aud += patch_size(*aud);
        }
        if (got == (LONG)sz) {
            CopyMem(m + sz, next, HDR);
            *have_next = next[19] == 8;
        }
    } else {
        UWORD ref = be16(m + 30);
        ULONG tail = sz - HDR - palsize;
        if (!tailbuf && !(tailbuf = AllocVec(chunk0 + HDR, MEMF_ANY)))
            return FALSE;
        if (Read(fh, m + HDR, palsize) != (LONG)palsize)
            return FALSE;
        got = Read(fh, tailbuf, tail + HDR);
        if (got < (LONG)tail)
            return FALSE;
        if (got == (LONG)(tail + HDR)) {
            CopyMem(tailbuf + tail, next, HDR);
            *have_next = next[19] == 8;
        }
        after = fpos + sz + (*have_next ? HDR : 0);
        /* the picture of the frame shown again (a loop frame read before) */
        if (ref < 1 || ref > OFFS || ref >= frame || Seek(fh, (LONG)(offs[ref - 1] + HDR + palsize), OFFSET_BEGINNING) < 0 ||
            Read(fh, m + HDR + palsize, planes) != (LONG)planes || Seek(fh, (LONG)after, OFFSET_BEGINNING) < 0)
            return FALSE;
        *aud = tailbuf;
        if (f & 2) {
            apply_patch(*aud, m + HDR + palsize, h);
            *aud += patch_size(*aud);
        }
    }
    fpos += sz;
    return TRUE;
}

int video_play(const char *dir, const char *name, int flags, const VideoSub *sub)
{
    char path[200];
    UBYTE hdr[HDR], next[HDR];
    UBYTE *buf[MAXBUF] = { NULL }, *skipbuf = NULL;
    UWORD *list[MAXBUF] = { NULL };
    ULONG bufsize = 0, chunk0, palsize, h, period, t0 = 0, kt = 0, frame_no = 0, shows[2] = { 0, 0 }, read_avg = 0, skipsize;
    BOOL have_next, skipped = FALSE, sub_on = FALSE, no_audio = FALSE, silenced = FALSE;
    const UBYTE *aud = NULL;
    int nbuf = 0, b, i, rc = VIDEO_DONE;
    ULONG chip0 = AvailMem(MEMF_CHIP);
    memset(&vs, 0, sizeof vs);
    video_path(path, sizeof path, dir, name);
    if (!(fh = Open(path, MODE_OLDFILE)))
        return VIDEO_MISSING;
#ifdef H2_RTG
#define FRAMES_OF_BUILD(i) ((i) & INFO_CHUNKY)
#else
#define FRAMES_OF_BUILD(i) (!((i) & INFO_CHUNKY))
#endif
    if (Read(fh, hdr, HDR) != HDR || hdr[0] > 1 || hdr[19] != 8 || be16(hdr + 14) != VW || be16(hdr + 16) > 256 ||
        (palsize = be16(hdr + 20)) != (hdr[0] == 0 ? 768UL : 512UL) || !FRAMES_OF_BUILD(hdr[1])) {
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
#ifdef H2_RTG
    display_claim();
    display_blank();
    rtg_surround = 0;
#else
    if (!blank_get())
        goto nomem;
    display_show(blank_mem, blank_mem);
#endif
    sound = FALSE;
    ring = NULL;
    if (rate && !(ring = AllocMem(RING + 2, MEMF_CHIP | MEMF_CLEAR)))
        goto nomem;
    if (!(skipbuf = AllocVec(skipsize + 16, MEMF_ANY)))
        goto nomem;
    for (nbuf = 0; nbuf < MAXBUF; nbuf++) {
        if (AvailMem(MEMF_CHIP | MEMF_LARGEST) < bufsize + 64 * 1024 && nbuf >= 2)
            break; /* leave some for the system */
#ifdef H2_RTG /* (the frames go to the card from fast RAM: no copper lists) */
        if (!(buf[nbuf] = AllocMem(bufsize, MEMF_ANY))) {
#else
        if (!(buf[nbuf] = AllocMem(bufsize, MEMF_CHIP)) || !(list[nbuf] = AllocMem(LIST_WORDS * 2, MEMF_CHIP))) {
#endif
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
    fpos = 0;
    area_hit = -1;

    /* reads the frame whose header is in next into buf[b], and the header after it */
#define READ_FRAME(b_)                                                                                              \
    do {                                                                                                            \
        ULONG tr_ = now(), got_;                                                                                    \
        ok = read_chunk(buf[b_], next, palsize, h, chunk0, &have_next, &aud);                                       \
        if (!ok)                                                                                                    \
            break;                                                                                                  \
        got_ = us_since(tr_);                                                                                       \
        vs.read_us += got_, vs.read_bytes += be32(buf[b_] + 2);                                                     \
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
            push_audio(aud, be16(m + 22), FALSE);
            if (sub && sub->start_ms == 0) {
                sub_on = TRUE;
                sub_draw(m + HDR + palsize, (UWORD)h, m + HDR);
            }
#ifndef H2_RTG
            build_list(list[0], m + HDR + palsize, (UWORD)h, m + HDR);
#endif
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
#ifdef H2_RTG
            rtg_present(buf[b] + HDR + palsize, (UWORD)h, buf[b] + HDR);
#else
            display_show(list[b], list[b]);
#endif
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
            if (sound && !silenced && played() >= wpos) { /* all the sound played: the ring quiet */
                memset(ring + 2, 0, RING);
                silenced = TRUE;
            }
            if (!have_next) {
                if (!(flags & VIDEO_LOOP))
                    break;
                if (Seek(fh, 0, OFFSET_BEGINNING) < 0 || Read(fh, next, HDR) != HDR)
                    break;
                have_next = TRUE;
                fpos = 0;
                frame_no = 0;
                vs.loops++;
                if (hdr[29] & 4)
                    no_audio = TRUE; /* the sound once (the campaign choice) */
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
                    if (be32(next + 10) <= OFFS)
                        offs[be32(next + 10) - 1] = fpos;
                    fpos += sz;
                    got = Read(fh, skipbuf, au + HDR);
                    if (got < (LONG)au)
                        break;
                    push_audio(no_audio ? NULL : skipbuf, no_audio ? 0 : au, started);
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
                push_audio(no_audio ? NULL : aud, no_audio ? 0 : be16(m + 22), started);
                if (sub && (kt + 1) * period / 1000 >= sub->start_ms)
                    sub_on = TRUE;
                if (sub_on)
                    sub_draw(m + HDR + palsize, (UWORD)h, m + HDR);
#ifndef H2_RTG
                build_list(list[b], m + HDR + palsize, (UWORD)h, m + HDR);
#endif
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
#ifdef H2_RTG
    { /* black before the clear: the video's pen 0 may be any colour */
        static const UBYTE black[256 * 3];
        display_palette(black);
    }
    display_blank();
    FreeVec(dbl_row);
    dbl_row = NULL;
#endif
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
    FreeVec(tailbuf);
    tailbuf = NULL;
    video_set_areas(NULL, 0, FALSE); /* the areas are for one video */
    Close(fh);
    fh = 0;
    wpos = 0;
    input_skip(); /* the click that ended it */
    return rc;
}
