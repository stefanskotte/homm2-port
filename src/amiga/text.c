#include "c2p.h"
#include "text.h"

#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "assets.h"

#define MAX_FONTS 2
#define MAX_GLYPHS 128 /* per drawn string */
#define MAX_ROW_PX 1024

typedef struct {
    UWORD first, count, height, line, space;
    const UBYTE *recs; /* count x 12 bytes: w, h, ox, oy, advance, 0, 0, 0, u32 pixels */
} Font;

static UBYTE *bank;
static ULONG bank_len;
static UWORD nfonts, ncolours, nshades;
static const UBYTE *shadow_tab, *colour_tab;
static Font fonts[MAX_FONTS];
#ifndef H2_RTG
static UBYTE row[MAX_ROW_PX] __attribute__((aligned(4))); /* longword access in p2c, c2p */
#endif

static UWORD be16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }
static ULONG be32(const UBYTE *p) { return ((ULONG)be16(p) << 16) | be16(p + 2); }

static BOOL fail(const char *why)
{
    Printf("font.bin: %s\n", (ULONG)why);
    text_free();
    return FALSE;
}

BOOL text_load(const char *dir)
{
    const UBYTE *h;
    int f;
    text_free();
    if (!(bank = load_data(dir, "font.bin", &bank_len, MEMF_ANY)))
        return FALSE;
    if (bank_len < 12 || memcmp(bank, "H2FN", 4) || be16(bank + 4) != 1)
        return fail("not a version 1 font bank");
    nfonts = be16(bank + 6);
    ncolours = be16(bank + 8);
    nshades = be16(bank + 10);
    if (nfonts > MAX_FONTS)
        nfonts = MAX_FONTS;
    shadow_tab = bank + 12;
    colour_tab = shadow_tab + 256;
    h = colour_tab + (ULONG)ncolours * nshades;
    if ((ULONG)(h + nfonts * 16 - bank) > bank_len)
        return fail("truncated");
    for (f = 0; f < nfonts; f++, h += 16) {
        Font *ft = &fonts[f];
        ULONG recs = be32(h + 12);
        ft->first = be16(h);
        ft->count = be16(h + 2);
        ft->height = be16(h + 4);
        ft->line = be16(h + 6);
        ft->space = be16(h + 8);
        if (recs + (ULONG)ft->count * 12 > bank_len || ft->count == 0)
            return fail("bad glyph table");
        ft->recs = bank + recs;
    }
    return TRUE;
}

void text_free(void)
{
    if (bank)
        FreeVec(bank);
    bank = NULL;
    nfonts = 0;
}

static const UBYTE *glyph(const Font *f, UBYTE ch)
{
    if (ch < f->first || ch >= f->first + f->count)
        ch = '?';
    return f->recs + (ULONG)(ch - f->first) * 12;
}

UWORD text_width(const char *s, int font)
{
    const Font *f;
    UWORD w = 0;
    if (font >= nfonts)
        return 0;
    f = &fonts[font];
    for (; *s; s++)
        w += glyph(f, (UBYTE)*s)[4];
    return w;
}

UWORD text_height(int font) { return font < nfonts ? fonts[font].height : 0; }

#ifndef H2_RTG
/* Plane bytes [off, off + nb) of one row as chunky pixels in row[], and back: per 8 pixels
 * one transpose, planes 7..0 as the rows. */
static void p2c(UBYTE *const plane[8], ULONG off, UWORD nb)
{
    ULONG *c = (ULONG *)row;
    UWORD b;
    for (b = 0; b < nb; b++, off++) {
        ULONG x = ((ULONG)plane[7][off] << 24) | ((ULONG)plane[6][off] << 16) | ((ULONG)plane[5][off] << 8) | plane[4][off];
        ULONG y = ((ULONG)plane[3][off] << 24) | ((ULONG)plane[2][off] << 16) | ((ULONG)plane[1][off] << 8) | plane[0][off];
        transpose8(&x, &y);
        *c++ = x; /* pixels 0..3: big-endian, pixel 0 first */
        *c++ = y;
    }
}

static void c2p(UBYTE *const plane[8], ULONG off, UWORD nb)
{
    const ULONG *c = (const ULONG *)row;
    UWORD b;
    for (b = 0; b < nb; b++, off++) {
        ULONG x = *c++, y = *c++;
        transpose8(&x, &y);
        plane[7][off] = (UBYTE)(x >> 24), plane[6][off] = (UBYTE)(x >> 16), plane[5][off] = (UBYTE)(x >> 8), plane[4][off] = (UBYTE)x;
        plane[3][off] = (UBYTE)(y >> 24), plane[2][off] = (UBYTE)(y >> 16), plane[1][off] = (UBYTE)(y >> 8), plane[0][off] = (UBYTE)y;
    }
}
#endif

#ifdef H2_RTG
/* RTG: plane[0] is a chunky surface, bpr its bytes (pixels) per row. */
void text_draw_clip(UBYTE *const plane[8], UWORD bpr, const TextClip *c, WORD x, WORD y, const char *s, int font,
                    int colour)
{
    const UBYTE *map;
    const Font *f;
    WORD x0, x1;
    if (font >= nfonts || colour >= ncolours)
        return;
    f = &fonts[font];
    map = colour_tab + (ULONG)colour * nshades;
    x0 = c->x0 > 0 ? c->x0 : 0;
    x1 = c->x1 < (WORD)bpr ? c->x1 : (WORD)bpr;
    for (; *s; s++) {
        const UBYTE *g = glyph(f, (UBYTE)*s), *pix;
        WORD gx = (WORD)(x + (BYTE)g[2]), gy = (WORD)(y + (BYTE)g[3]), w = g[0], h = g[1], u, v, u0, u1;
        x += g[4];
        if (!w || !h || gx >= x1 || gx + w <= x0)
            continue;
        u0 = x0 - gx > 0 ? (WORD)(x0 - gx) : 0;
        u1 = x1 - gx < w ? (WORD)(x1 - gx) : w;
        pix = bank + be32(g + 8);
        for (v = 0; v < h; v++) {
            WORD yy = (WORD)(gy + v);
            const UBYTE *sp = pix + (ULONG)v * w;
            UBYTE *d;
            if (yy < c->y0 || yy >= c->y1 || yy < 0)
                continue;
            d = plane[0] + (ULONG)yy * bpr + gx;
            for (u = u0; u < u1; u++) {
                UBYTE k = sp[u];
                if (k)
                    d[u] = k == 1 ? shadow_tab[d[u]] : map[k];
            }
        }
    }
}

void text_draw(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, const char *s, int font, int colour)
{
    TextClip c = { 0, 0, (WORD)bpr, 0x7FFF };
    text_draw_clip(plane, bpr, &c, x, y, s, font, colour);
}

void rect_fill(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, WORD w, WORD h, UBYTE colour)
{
    UBYTE *d;
    if (x < 0)
        w = (WORD)(w + x), x = 0;
    if (y < 0)
        h = (WORD)(h + y), y = 0;
    if (x + w > (WORD)bpr)
        w = (WORD)(bpr - x);
    if (w <= 0 || h <= 0)
        return;
    for (d = plane[0] + (ULONG)y * bpr + x; h > 0; h--, d += bpr)
        memset(d, colour, (ULONG)w);
}

void rect_copy(UBYTE *const dst[8], UWORD dbpr, WORD dx, WORD dy, UBYTE *const src[8], UWORD sbpr, WORD sx, WORD sy,
               WORD w, WORD h)
{
    const UBYTE *s;
    UBYTE *d;
    if (dx < 0) w += dx, sx -= dx, dx = 0;
    if (sx < 0) w += sx, dx -= sx, sx = 0;
    if (dy < 0) h += dy, sy -= dy, dy = 0;
    if (sy < 0) h += sy, dy -= sy, sy = 0;
    if (dx + w > (WORD)dbpr) w = (WORD)(dbpr - dx);
    if (sx + w > (WORD)sbpr) w = (WORD)(sbpr - sx);
    if (w <= 0 || h <= 0)
        return;
    s = src[0] + (ULONG)sy * sbpr + sx;
    d = dst[0] + (ULONG)dy * dbpr + dx;
    for (; h > 0; h--, s += sbpr, d += dbpr)
        memmove(d, s, (ULONG)w);
}
#else
void text_draw_clip(UBYTE *const plane[8], UWORD bpr, const TextClip *c, WORD x, WORD y, const char *s, int font,
                    int colour)
{
    const UBYTE *gl[MAX_GLYPHS], *map;
    WORD gx[MAX_GLYPHS], x0, x1, y0, y1, yy, top = 0x7FFF, bottom = -0x7FFF, left = 0x7FFF, right = -0x7FFF;
    const Font *f;
    int n = 0, i;
    UWORD b0, nb;

    if (font >= nfonts || colour >= ncolours)
        return;
    f = &fonts[font];
    map = colour_tab + (ULONG)colour * nshades;
    x0 = c->x0 > 0 ? c->x0 : 0;
    x1 = c->x1 < (WORD)(bpr * 8) ? c->x1 : (WORD)(bpr * 8);
    for (; *s && n < MAX_GLYPHS; s++) {
        const UBYTE *g = glyph(f, (UBYTE)*s);
        WORD gx0 = (WORD)(x + (BYTE)g[2]);
        if (g[0] && g[1] && gx0 < x1 && gx0 + g[0] > x0) {
            WORD t = (WORD)(y + (BYTE)g[3]);
            gl[n] = g;
            gx[n++] = gx0;
            if (t < top)
                top = t;
            if (t + g[1] > bottom)
                bottom = (WORD)(t + g[1]);
            if (gx0 < left)
                left = gx0;
            if (gx0 + g[0] > right)
                right = (WORD)(gx0 + g[0]);
        }
        x += g[4];
    }
    if (!n)
        return;
    /* Only the bytes the glyphs cover are converted: in interleaved planes the bytes past a
     * plane row belong to the next plane. */
    if (left > x0)
        x0 = left;
    if (right < x1)
        x1 = right;
    y0 = c->y0 > top ? c->y0 : top;
    y1 = c->y1 < bottom ? c->y1 : bottom;
    if (y0 < 0)
        y0 = 0;
    if (x0 >= x1 || y0 >= y1)
        return;
    b0 = (UWORD)(x0 >> 3);
    if (x1 > (WORD)(b0 * 8 + MAX_ROW_PX))
        x1 = (WORD)(b0 * 8 + MAX_ROW_PX);
    nb = (UWORD)(((x1 + 7) >> 3) - b0);
    for (yy = y0; yy < y1; yy++) {
        ULONG off = (ULONG)yy * bpr + b0;
        p2c(plane, off, nb);
        for (i = 0; i < n; i++) {
            const UBYTE *g = gl[i], *pix;
            WORD v = (WORD)(yy - y - (BYTE)g[3]), u, w = g[0], u0, u1;
            if (v < 0 || v >= g[1])
                continue;
            pix = bank + be32(g + 8) + (ULONG)v * w;
            u0 = x0 - gx[i] > 0 ? x0 - gx[i] : 0;
            u1 = x1 - gx[i] < w ? x1 - gx[i] : w;
            for (u = u0; u < u1; u++) {
                UBYTE k = pix[u];
                if (k) {
                    UBYTE *d = row + (gx[i] + u - (b0 << 3));
                    *d = k == 1 ? shadow_tab[*d] : map[k];
                }
            }
        }
        c2p(plane, off, nb);
    }
}

void text_draw(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, const char *s, int font, int colour)
{
    TextClip c = { 0, 0, (WORD)(bpr * 8), 0x7FFF };
    text_draw_clip(plane, bpr, &c, x, y, s, font, colour);
}
#endif

void text_draw_box(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, WORD w, WORD h, const char *s, int font,
                   int colour, int align)
{
    TextClip c = { x, y, (WORD)(x + w), (WORD)(y + h) };
    WORD tx = align == UI_ALIGN_CENTRE ? (WORD)(x + w / 2 - (WORD)text_width(s, font) / 2) : x;
    text_draw_clip(plane, bpr, &c, tx, y, s, font, colour);
}

/* ---------------------------------------------------------------- rectangles */
#ifndef H2_RTG

/* Clip a span to [0, limit): FALSE if nothing is left. */
static BOOL clip_span(WORD *a, WORD *len, WORD limit)
{
    if (*a < 0) {
        *len += *a;
        *a = 0;
    }
    if (*a + *len > limit)
        *len = (WORD)(limit - *a);
    return *len > 0;
}

void rect_fill(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, WORD w, WORD h, UBYTE colour)
{
    UWORD b0, b1, b;
    UBYTE lm, rm;
    int p;
    WORD yy;
    if (!clip_span(&x, &w, (WORD)(bpr * 8)) || !clip_span(&y, &h, 0x7FFF))
        return;
    b0 = (UWORD)(x >> 3);
    b1 = (UWORD)((x + w - 1) >> 3);
    lm = (UBYTE)(0xFF >> (x & 7));
    rm = (UBYTE)(0xFF << (7 - ((x + w - 1) & 7)));
    if (b0 == b1)
        lm &= rm;
    for (p = 0; p < 8; p++) {
        UBYTE on = (colour >> p) & 1 ? 0xFF : 0x00;
        for (yy = y; yy < y + h; yy++) {
            UBYTE *d = plane[p] + (ULONG)yy * bpr;
            d[b0] = (UBYTE)((d[b0] & ~lm) | (on & lm));
            if (b1 > b0) {
                for (b = b0 + 1; b < b1; b++)
                    d[b] = on;
                d[b1] = (UBYTE)((d[b1] & ~rm) | (on & rm));
            }
        }
    }
}

void rect_copy(UBYTE *const dst[8], UWORD dbpr, WORD dx, WORD dy, UBYTE *const src[8], UWORD sbpr, WORD sx, WORD sy,
               WORD w, WORD h)
{
    int p;
    WORD yy, u;
    /* Clip against the destination's left/top/width and the source's left/top. */
    if (dx < 0) w += dx, sx -= dx, dx = 0;
    if (sx < 0) w += sx, dx -= sx, sx = 0;
    if (dy < 0) h += dy, sy -= dy, dy = 0;
    if (sy < 0) h += sy, dy -= sy, sy = 0;
    if (dx + w > (WORD)(dbpr * 8)) w = (WORD)(dbpr * 8 - dx);
    if (sx + w > (WORD)(sbpr * 8)) w = (WORD)(sbpr * 8 - sx);
    if (w <= 0 || h <= 0)
        return;
    if (((dx ^ sx) & 7) == 0) {
        UWORD db0 = (UWORD)(dx >> 3), db1 = (UWORD)((dx + w - 1) >> 3), sb0 = (UWORD)(sx >> 3), b;
        UBYTE lm = (UBYTE)(0xFF >> (dx & 7)), rm = (UBYTE)(0xFF << (7 - ((dx + w - 1) & 7)));
        if (db0 == db1)
            lm &= rm;
        for (p = 0; p < 8; p++)
            for (yy = 0; yy < h; yy++) {
                UBYTE *d = dst[p] + (ULONG)(dy + yy) * dbpr + db0;
                const UBYTE *s = src[p] + (ULONG)(sy + yy) * sbpr + sb0;
                UWORD nb = (UWORD)(db1 - db0);
                d[0] = lm == 0xFF ? s[0] : (UBYTE)((d[0] & ~lm) | (s[0] & lm)); /* (whole: no read of chip RAM) */
                if (nb) {
                    /* the middle bytes as words and longwords where it can (the destination is
                     * often chip RAM: a quarter of the accesses) */
                    b = 1;
                    if (((ULONG)(d + b) & 1) && b < nb)
                        d[b] = s[b], b++;
                    if (((ULONG)(d + b) & 2) && b + 2 <= nb)
                        *(UWORD *)(d + b) = *(const UWORD *)(s + b), b += 2;
                    for (; b + 4 <= nb; b += 4)
                        *(ULONG *)(d + b) = *(const ULONG *)(s + b);
                    if (b + 2 <= nb)
                        *(UWORD *)(d + b) = *(const UWORD *)(s + b), b += 2;
                    if (b < nb)
                        d[b] = s[b];
                    d[nb] = rm == 0xFF ? s[nb] : (UBYTE)((d[nb] & ~rm) | (s[nb] & rm));
                }
            }
        return;
    }
    for (p = 0; p < 8; p++) /* misaligned: bit by bit */
        for (yy = 0; yy < h; yy++) {
            UBYTE *d = dst[p] + (ULONG)(dy + yy) * dbpr;
            const UBYTE *s = src[p] + (ULONG)(sy + yy) * sbpr;
            for (u = 0; u < w; u++) {
                WORD a = (WORD)(sx + u), z = (WORD)(dx + u);
                UBYTE bit = (UBYTE)(0x80 >> (z & 7));
                if (s[a >> 3] & (0x80 >> (a & 7)))
                    d[z >> 3] |= bit;
                else
                    d[z >> 3] &= (UBYTE)~bit;
            }
        }
}
#endif
