#include "dialog.h"

#include <exec/memory.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "assets.h"
#include "chunky.h"
#include "text.h"

#define BOX_W 244       /* fheroes2 boxAreaWidthPx */
#define WINDOW_W (BOX_W + (16 + 6) * 2)
#define ACTIVE_H 35     /* fheroes2 activeAreaHeight */
#define BUTTON_AREA_H 40
#define SPACER 10
#define NORMAL_LINE 17  /* font.bin line spacing of the normal font */
#define SMALL_LINE 11

/* BUYBUILD.ICN pieces: right top, right middle, right bottom, left top, left middle, left bottom. */
enum { RT = 0, RM = 1, RB = 2, LT = 4, LM = 5, LB = 6 };

static const SpriteRec *piece(UWORD bank, UWORD index)
{
    LONG id = sprite_id(bank, index);
    return id < 0 ? NULL : &sprites[id];
}

static WORD wid(UWORD bank, UWORD index)
{
    const SpriteRec *r = piece(bank, index);
    return r ? (WORD)r->w : 0;
}

static WORD hgt(UWORD bank, UWORD index)
{
    const SpriteRec *r = piece(bank, index);
    return r ? (WORD)r->h : 0;
}

static WORD max3(WORD a, WORD b, WORD c)
{
    return a > b ? (a > c ? a : c) : (b > c ? b : c);
}

#ifdef H2_RTG
/* Rows sy0..sy1 of a sprite with its top left at (x, y) of the canvas (chunky: plane[0], bpr
 * bytes per row), its own offsets ignored; clipped. */
static void blit_rows(Canvas *cv, const SpriteRec *r, WORD x, WORD y, WORD sy0, WORD sy1)
{
    Chunky c;
    CkClip k;
    if (!r)
        return;
    c.base = cv->plane[0], c.pitch = cv->bpr, c.w = (WORD)cv->w, c.h = (WORD)cv->h;
    k.x0 = 0, k.y0 = y, k.x1 = (WORD)cv->w, k.y1 = (WORD)(y + sy1 - sy0);
    ck_sprite(&c, &k, r, x, (WORD)(y - sy0), FALSE);
}
#else
/* 8 bits of a bit row of n bytes from bit off (any value; outside reads as 0). */
static inline UBYTE bits8(const UBYTE *row, LONG n, LONG off)
{
    LONG b = off >= 0 ? off >> 3 : -((7 - off) >> 3);
    if (b >= 0 && b + 1 < n) /* inside the row */
        return (UBYTE)(((UWORD)(row[b] << 8) | row[b + 1]) >> (8 - (off - b * 8)));
    UWORD sh = (UWORD)(off - b * 8);
    UWORD v = (UWORD)(((b >= 0 && b < n) ? row[b] : 0) << 8 | ((b + 1 >= 0 && b + 1 < n) ? row[b + 1] : 0));
    return (UBYTE)(v >> (8 - sh));
}

/* blit_rows byte by byte (any size). */
static void blit_rows_bytes(Canvas *cv, const SpriteRec *r, WORD x, WORD y, WORD sy0, WORD sy1)
{
    UWORD srow = r->srow;
    WORD sy, bx0, bx1, bx;
    int p;
    if (!r)
        return;
    if (sy1 > (WORD)r->h)
        sy1 = (WORD)r->h;
    bx0 = x < 0 ? 0 : (WORD)(x >> 3);
    bx1 = (WORD)((x + (WORD)r->w + 7) >> 3);
    if (bx1 > (WORD)cv->bpr)
        bx1 = (WORD)cv->bpr;
    for (sy = sy0; sy < sy1; sy++) {
        WORD dy = (WORD)(y + sy - sy0);
        ULONG o = (ULONG)dy * cv->bpr;
        if (dy < 0 || dy >= (WORD)cv->h)
            continue;
        for (bx = bx0; bx < bx1; bx++) {
            LONG off = (LONG)bx * 8 - x;
            if (r->img != NO_DATA) {
                UBYTE m = bits8(r->fast + r->mask + (ULONG)sy * srow, srow, off);
                if (m == 0xFF) {
                    const UBYTE *s = r->fast + r->img + (ULONG)sy * srow * 8;
                    for (p = 0; p < 8; p++, s += srow)
                        cv->plane[p][o + bx] = bits8(s, srow, off);
                } else if (m) {
                    const UBYTE *s = r->fast + r->img + (ULONG)sy * srow * 8;
                    for (p = 0; p < 8; p++, s += srow)
                        cv->plane[p][o + bx] = (UBYTE)((cv->plane[p][o + bx] & ~m) | (bits8(s, srow, off) & m));
                }
            }
            if (r->shadow != NO_DATA)
                cv->plane[7][o + bx] |= bits8(r->fast + r->shadow + (ULONG)sy * srow, srow, off);
        }
    }
}

/* out[k] = bits8(row, n, off + 8 * k) for k < cnt: a shift per byte, the bounds checked only
 * at the row's ends. */
static void shift_row(const UBYTE *row, LONG n, LONG off, UBYTE *out, int cnt)
{
    LONG b = off >= 0 ? off >> 3 : -((7 - off) >> 3);
    UWORD sh = (UWORD)(off - b * 8), rs = (UWORD)(8 - sh);
    int k = 0, k1;
    /* the bytes reaching left of the row (b < 0), then those inside, then past its end */
    for (; k < cnt && b + k < 0; k++) {
        LONG j = b + k + 1;
        out[k] = sh && j >= 0 && j < n ? (UBYTE)(row[j] >> rs) : 0;
    }
    k1 = (int)(n - 1 - b); /* while byte b + k + 1 lies inside */
    if (k1 > cnt)
        k1 = cnt;
    if (!sh)
        for (; k < k1; k++)
            out[k] = row[b + k];
    else {
        const UBYTE *q = row + b;
        for (; k < k1; k++)
            out[k] = (UBYTE)((q[k] << sh) | (q[k + 1] >> rs));
    }
    for (; k < cnt; k++) {
        LONG j = b + k;
        out[k] = j >= 0 && j < n ? (UBYTE)(row[j] << sh) : 0;
    }
}

/* d[k] through mask byte m[k] from bits8(row, n, off + 8 * k), k < cnt: shift_row and the
 * masked merge in one pass (the bounds checked at the row's ends only). */
static void merge_row(UBYTE *d, const UBYTE *row, LONG n, LONG off, const UBYTE *m, int cnt)
{
    LONG b = off >= 0 ? off >> 3 : -((7 - off) >> 3);
    UWORD sh = (UWORD)(off - b * 8), rs = (UWORD)(8 - sh);
    int k = 0, k1;
#define MERGE(v) do { UBYTE mk = m[k], vv = (v); if (mk == 0xFF) d[k] = vv; else if (mk) d[k] = (UBYTE)((d[k] & ~mk) | (vv & mk)); } while (0)
    for (; k < cnt && b + k < 0; k++) {
        LONG j = b + k + 1;
        MERGE(sh && j >= 0 && j < n ? (UBYTE)(row[j] >> rs) : 0);
    }
    k1 = (int)(n - 1 - b);
    if (k1 > cnt)
        k1 = cnt;
    if (!sh)
        for (; k < k1; k++)
            MERGE(row[b + k]);
    else {
        const UBYTE *q = row + b;
        for (; k < k1; k++)
            MERGE((UBYTE)((q[k] << sh) | (q[k + 1] >> rs)));
    }
    for (; k < cnt; k++) {
        LONG j = b + k;
        MERGE(j >= 0 && j < n ? (UBYTE)(row[j] << sh) : 0);
    }
#undef MERGE
}

/* Rows sy0..sy1 of a sprite with its top left at (x, y) of the canvas, its own offsets
 * ignored; clipped. Image through its mask, shadow pixels darkened (bit 7). A row at a time:
 * its mask, then each plane, shifted to the canvas' bytes once (shift_row). */
static void blit_rows(Canvas *cv, const SpriteRec *r, WORD x, WORD y, WORD sy0, WORD sy1)
{
    UBYTE mrow[96], vrow[96];
    UWORD srow;
    WORD sy, bx0, bx1, k, cnt;
    LONG off0;
    int p;
    if (!r)
        return;
    srow = r->srow;
    if (sy1 > (WORD)r->h)
        sy1 = (WORD)r->h;
    bx0 = x < 0 ? 0 : (WORD)(x >> 3);
    bx1 = (WORD)((x + (WORD)r->w + 7) >> 3);
    if (bx1 > (WORD)cv->bpr)
        bx1 = (WORD)cv->bpr;
    cnt = (WORD)(bx1 - bx0);
    off0 = (LONG)bx0 * 8 - x;
    if (cnt <= 0)
        return;
    if (cnt > (WORD)sizeof mrow) {
        blit_rows_bytes(cv, r, x, y, sy0, sy1);
        return;
    }
    for (sy = sy0; sy < sy1; sy++) {
        WORD dy = (WORD)(y + sy - sy0);
        ULONG o = (ULONG)dy * cv->bpr + bx0;
        if (dy < 0 || dy >= (WORD)cv->h)
            continue;
        if (r->img != NO_DATA) {
            const UBYTE *s = r->fast + r->img + (ULONG)sy * srow * 8;
            BOOL any = FALSE;
            shift_row(r->fast + r->mask + (ULONG)sy * srow, srow, off0, mrow, cnt);
            for (k = 0; k < cnt && !any; k++)
                any = mrow[k] != 0;
            if (any)
                for (p = 0; p < 8; p++, s += srow)
                    merge_row(cv->plane[p] + o, s, srow, off0, mrow, cnt);
        }
        if (r->shadow != NO_DATA) {
            UBYTE *d = cv->plane[7] + o;
            shift_row(r->fast + r->shadow + (ULONG)sy * srow, srow, off0, vrow, cnt);
            for (k = 0; k < cnt; k++)
                d[k] |= vrow[k];
        }
    }
}

#endif

static void blit(Canvas *cv, const SpriteRec *r, WORD x, WORD y)
{
    if (r)
        blit_rows(cv, r, x, y, 0, (WORD)r->h);
}

void canvas_blit(Canvas *cv, const void *sprite_rec, WORD x, WORD y)
{
    blit(cv, (const SpriteRec *)sprite_rec, x, y);
}

void canvas_sprite(Canvas *cv, UWORD bank, UWORD index, WORD x, WORD y, BOOL offsets)
{
    const SpriteRec *r = piece(bank, index);
    if (r)
        blit(cv, r, (WORD)(x + (offsets ? r->ox : 0)), (WORD)(y + (offsets ? r->oy : 0)));
}

/* Greedy word wrap of s into lines no wider than w. */
static int wrap(Dialog *d, const char *s, WORD w, int font)
{
    int n = 0;
    while (*s && n < DLG_MAX_LINES) {
        char line[64];
        int len = 0, last_space = -1, k;
        while (*s == ' ')
            s++;
        while (s[len] && s[len] != '\n' && len < 63) {
            line[len] = s[len];
            line[len + 1] = 0;
            if (s[len] == ' ')
                last_space = len;
            if (text_width(line, font) > (UWORD)w) {
                if (last_space > 0)
                    len = last_space;
                break;
            }
            len++;
        }
        for (k = 0; k < len; k++)
            d->lines[n][k] = s[k];
        d->lines[n][len] = 0;
        n++;
        s += len;
        if (*s == '\n')
            s++;
    }
    return n;
}

BOOL dialog_layout(Dialog *d, const DlgSpec *s, WORD screen_h)
{
    WORD lw = max3(wid(BANK_BUYBUILD, LT), wid(BANK_BUYBUILD, LM), wid(BANK_BUYBUILD, LB));
    WORD rw = max3(wid(BANK_BUYBUILD, RT), wid(BANK_BUYBUILD, RM), wid(BANK_BUYBUILD, RB));
    WORD top = hgt(BANK_BUYBUILD, RT), bottom = hgt(BANK_BUYBUILD, RB), h, middle, icon_h = 0;
    int i;

    memset(d, 0, sizeof *d);
    d->spec = s;
    d->pressed = DLG_NONE;
    d->nlines = wrap(d, s->body ? s->body : "", BOX_W, UI_FONT_NORMAL);
    d->line_h = NORMAL_LINE, d->font = UI_FONT_NORMAL;
    d->title_h = s->title ? NORMAL_LINE + SPACER : 0;
    for (i = 0; i < s->nicons; i++) {
        WORD ih = hgt(s->icons[i].bank, s->icons[i].index) + SMALL_LINE + 4;
        if (ih > icon_h)
            icon_h = ih;
    }
    d->icon_h = icon_h;
    if (s->icons_wrap && s->nicons > 4)
        icon_h = (WORD)(2 * icon_h + 4);
    for (;;) {
        /* The text height, as fheroes2 sizes a Dialog::Message box. */
        h = (WORD)(s->top_h + d->title_h + d->nlines * d->line_h + (icon_h ? SPACER + icon_h : 0) + SPACER);
        if (s->buttons != DLG_NO_BUTTONS)
            h += BUTTON_AREA_H;
        middle = h <= 2 * ACTIVE_H ? 0 : (WORD)(h - 2 * ACTIVE_H);
        if (top + middle + bottom <= screen_h || d->font == UI_FONT_SMALL)
            break;
        /* taller than the screen (the map above the panel): a long map text in the small font */
        d->nlines = wrap(d, s->body ? s->body : "", BOX_W, UI_FONT_SMALL);
        d->line_h = SMALL_LINE, d->font = UI_FONT_SMALL;
    }

    d->cv.w = (UWORD)(((lw + rw) + 8 + 15) & ~15); /* room to align x to a byte */
    d->cv.h = (UWORD)(top + middle + bottom);
#ifdef H2_RTG
    d->cv.bpr = d->cv.w; /* chunky: a byte per pixel */
#else
    d->cv.bpr = (UWORD)(d->cv.w / 8);
#endif
    d->x = (WORD)(((640 - WINDOW_W) / 2 - (lw - WINDOW_W / 2)) & ~7);
    d->y = (WORD)((screen_h - (WORD)d->cv.h) / 2);
    if (d->y < 0)
        d->y = 0;
    d->area_x = (WORD)((WINDOW_W - BOX_W) / 2 + lw - WINDOW_W / 2);
    d->area_y = (WORD)(top - ACTIVE_H);
    d->area_w = BOX_W;
    d->area_h = (WORD)(2 * ACTIVE_H + middle);
    d->top_y = (WORD)(d->area_y + 2);
    d->body_y = (WORD)(d->area_y + s->top_h + d->title_h + 2);
    d->icons_y = (WORD)(d->body_y + d->nlines * d->line_h + SPACER);

    d->nbuttons = s->buttons == DLG_NO_BUTTONS ? 0 : s->buttons == DLG_OK ? 1 : 2;
    d->button_w = wid(BANK_SYSTEM, s->buttons == DLG_YES_NO ? 5 : s->buttons == DLG_LEARN ? 9 : 1);
    d->button_h = hgt(BANK_SYSTEM, s->buttons == DLG_YES_NO ? 5 : s->buttons == DLG_LEARN ? 9 : 1);
    d->button_y = (WORD)(d->area_y + d->area_h - d->button_h);
    if (d->nbuttons == 1)
        d->button_x[0] = (WORD)(d->area_x + (BOX_W - d->button_w) / 2);
    else if (s->buttons == DLG_LEARN) { /* DialogSelectSecondary: 20 pixels either side of the middle */
        d->button_x[0] = (WORD)(d->area_x + BOX_W / 2 - d->button_w - 20);
        d->button_x[1] = (WORD)(d->area_x + BOX_W / 2 + 20);
    } else {
        d->button_x[0] = (WORD)(d->area_x + 10);
        d->button_x[1] = (WORD)(d->area_x + BOX_W - 10 - d->button_w);
    }

#ifdef H2_RTG
    d->cv.mem = AllocVec((ULONG)d->cv.bpr * d->cv.h, MEMF_ANY | MEMF_CLEAR);
    if (!d->cv.mem)
        return FALSE;
    d->cv.plane[0] = d->cv.mem;
#else
    d->cv.mem = AllocVec((ULONG)d->cv.bpr * d->cv.h * 8, MEMF_ANY | MEMF_CLEAR);
    if (!d->cv.mem)
        return FALSE;
    for (i = 0; i < 8; i++)
        d->cv.plane[i] = d->cv.mem + (ULONG)i * d->cv.bpr * d->cv.h;
#endif
    return TRUE;
}

static void draw_buttons(Dialog *d)
{
    int b;
    for (b = 0; b < d->nbuttons; b++) {
        /* SYSTEM.ICN: 1 OKAY, 3 CANCEL, 5 YES, 7 NO, 9 LEARN; pressed is the next image */
        UWORD base = d->spec->buttons == DLG_YES_NO ? (UWORD)(b ? 7 : 5) : d->spec->buttons == DLG_LEARN ? 9 : (UWORD)(b ? 3 : 1);
        blit(&d->cv, piece(BANK_SYSTEM, (UWORD)(base + (d->pressed == b))), d->button_x[b], d->button_y);
    }
}

void dialog_render(Dialog *d)
{
    const DlgSpec *s = d->spec;
    WORD lw = max3(wid(BANK_BUYBUILD, LT), wid(BANK_BUYBUILD, LM), wid(BANK_BUYBUILD, LB));
    WORD top = hgt(BANK_BUYBUILD, RT), y, left, i;
    WORD middle = (WORD)(d->area_h - 2 * ACTIVE_H);

    /* The frame: top, middle pieces in 35-line chunks from their 10th line, bottom. */
    blit(&d->cv, piece(BANK_BUYBUILD, LT), (WORD)(lw - wid(BANK_BUYBUILD, LT)), 0);
    blit(&d->cv, piece(BANK_BUYBUILD, RT), lw, 0);
    y = top;
    for (left = middle; left > 0; left -= ACTIVE_H, y += ACTIVE_H) {
        WORD n = left >= ACTIVE_H ? ACTIVE_H : left;
        const SpriteRec *l = piece(BANK_BUYBUILD, LM), *r = piece(BANK_BUYBUILD, RM);
        if (l)
            blit_rows(&d->cv, l, (WORD)(lw - (WORD)l->w), y, 10, (WORD)(10 + n));
        if (r)
            blit_rows(&d->cv, r, lw, y, 10, (WORD)(10 + n));
    }
    blit(&d->cv, piece(BANK_BUYBUILD, LB), (WORD)(lw - wid(BANK_BUYBUILD, LB)), (WORD)(top + middle));
    blit(&d->cv, piece(BANK_BUYBUILD, RB), lw, (WORD)(top + middle));

    if (s->title)
        text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, (WORD)(d->area_y + 2 + s->top_h), BOX_W, NORMAL_LINE, s->title,
                      UI_FONT_NORMAL, UI_TEXT_YELLOW, UI_ALIGN_CENTRE);
    for (i = 0; i < d->nlines; i++)
        text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, (WORD)(d->body_y + i * d->line_h), BOX_W, d->line_h,
                      d->lines[i], d->font, UI_TEXT_WHITE, UI_ALIGN_CENTRE);
    /* Icons spread evenly across the box, captions centred under them. */
    for (i = 0; i < s->nicons; i++) {
        const SpriteRec *r = piece(s->icons[i].bank, s->icons[i].index);
        int two = s->icons_wrap && s->nicons > 4, row = two && i >= (s->nicons + 1) / 2;
        int per = two ? (row ? s->nicons - (s->nicons + 1) / 2 : (s->nicons + 1) / 2) : s->nicons;
        int k = row ? i - (s->nicons + 1) / 2 : i;
        WORD cell = (WORD)(BOX_W / per), cx = (WORD)(d->area_x + cell * k + cell / 2);
        WORD iy = (WORD)(d->icons_y + (row ? d->icon_h + 4 : 0));
        /* icons stand on a common base line, as Resource::BoxSprite draws them */
        WORD by = (WORD)(iy + d->icon_h - SMALL_LINE - 4);
        if (s->choice && s->chosen && *s->chosen == i)
            r = piece(s->icons[i].bank, s->icons[i].sel_index);
        if (r) {
            WORD ix = (WORD)(cx - (WORD)r->w / 2), iy2 = (WORD)(by - (WORD)r->h);
            blit(&d->cv, r, ix, iy2);
            d->icon_x[i] = ix, d->icon_y[i] = iy2, d->icon_w[i] = (WORD)r->w, d->icon_hh[i] = (WORD)r->h;
            /* SecondarySkillsBar::RedrawItem's texts: the name 5 lines down, the level at 53 */
            if (s->icons[i].top)
                text_draw_box(d->cv.plane, d->cv.bpr, ix, (WORD)(iy2 + 5), (WORD)r->w, SMALL_LINE, s->icons[i].top, UI_FONT_SMALL,
                              UI_TEXT_WHITE, UI_ALIGN_CENTRE);
            if (s->icons[i].bottom)
                text_draw_box(d->cv.plane, d->cv.bpr, ix, (WORD)(iy2 + (r->h > 60 ? 53 : (WORD)r->h - SMALL_LINE)), (WORD)r->w,
                              SMALL_LINE, s->icons[i].bottom, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE);
        }
        text_draw_box(d->cv.plane, d->cv.bpr, (WORD)(cx - cell / 2), (WORD)(by + 2), cell,
                      SMALL_LINE, s->icons[i].caption, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE);
    }
    draw_buttons(d);
}

int dialog_hit(const Dialog *d, WORD sx, WORD sy)
{
    int b;
    WORD x = (WORD)(sx - d->x), y = (WORD)(sy - d->y);
    for (b = 0; b < d->nbuttons; b++)
        if (x >= d->button_x[b] && x < d->button_x[b] + d->button_w && y >= d->button_y && y < d->button_y + d->button_h)
            return b;
    if (d->spec->choice)
        for (b = 0; b < d->spec->nicons; b++)
            if (d->icon_w[b] && x >= d->icon_x[b] && x < d->icon_x[b] + d->icon_w[b] && y >= d->icon_y[b] &&
                y < d->icon_y[b] + d->icon_hh[b])
                return DLG_ICON(b);
    return DLG_NONE;
}

void dialog_press(Dialog *d, int b)
{
    if (b >= DLG_ICON(0)) {
        if (d->spec->chosen && b - DLG_ICON(0) < d->spec->nicons) {
            *d->spec->chosen = (UBYTE)(b - DLG_ICON(0));
            dialog_render(d); /* over itself: the frame and the icons are opaque */
        }
        return;
    }
    d->pressed = b;
    draw_buttons(d);
}

void dialog_free(Dialog *d)
{
    FreeVec(d->cv.mem);
    d->cv.mem = NULL;
}
