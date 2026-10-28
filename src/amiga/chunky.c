/* Chunky drawing for the RTG build (see chunky.h). */
#include "chunky.h"

#include <proto/exec.h>
#include <string.h>

#include "../common/xform.h"

static BOOL clip_rect(const Chunky *s, WORD *x, WORD *y, WORD *w, WORD *h)
{
    if (*x < 0)
        *w = (WORD)(*w + *x), *x = 0;
    if (*y < 0)
        *h = (WORD)(*h + *y), *y = 0;
    if (*x + *w > s->w)
        *w = (WORD)(s->w - *x);
    if (*y + *h > s->h)
        *h = (WORD)(s->h - *y);
    return *w > 0 && *h > 0;
}

/* The runs of one row: skip u8, n u8 (< 0x80: n pixels follow; >= 0x80: n - 0x80 pixels of
 * transform t, one byte t follows), up to a skip of 0xFF. */
static const UBYTE *skip_row(const UBYTE *p)
{
    for (;;) {
        UBYTE n;
        if (*p++ == 0xFF)
            return p;
        n = *p++;
        p += n < 0x80 ? n : 1;
    }
}

/* colour -1: the sprite's own pixels; >= 0: every opaque pixel that colour; <= -2: what is under
 * every opaque pixel through transform table -colour. what: CK_IMAGE and/or CK_XFORM, the runs
 * drawn. */
static void sprite(const Chunky *s, const CkClip *c, const SpriteRec *r, WORD x, WORD y, BOOL mirror, WORD colour,
                   UBYTE what)
{
    const UBYTE *p;
    WORD cx0 = 0, cy0 = 0, cx1 = s->w, cy1 = s->h, row, h;
    if (!r || r->img == NO_DATA || !r->w)
        return;
    if (c) {
        if (c->x0 > cx0) cx0 = c->x0;
        if (c->y0 > cy0) cy0 = c->y0;
        if (c->x1 < cx1) cx1 = c->x1;
        if (c->y1 < cy1) cy1 = c->y1;
    }
    h = (WORD)r->h;
    if (x >= cx1 || y >= cy1 || x + (WORD)r->w <= cx0 || y + h <= cy0 || cx0 >= cx1 || cy0 >= cy1)
        return;
    p = r->fast + r->img;
    for (row = 0; row < h; row++) {
        WORD dy = (WORD)(y + row), u = 0;
        UBYTE *d;
        if (dy < cy0) {
            p = skip_row(p);
            continue;
        }
        if (dy >= cy1)
            break;
        d = s->base + (LONG)dy * (LONG)s->pitch;
        for (;;) {
            UBYTE sk = *p++, n;
            WORD a, b, k;
            if (sk == 0xFF)
                break;
            u = (WORD)(u + sk);
            n = *p++;
            if (n < 0x80 && !(what & CK_IMAGE)) {
                p += n;
            } else if (n < 0x80) {
                /* pixels u .. u + n - 1 at x + u (mirrored: x + w - 1 - u, going left) */
                if (!mirror) {
                    a = (WORD)(x + u), b = (WORD)(a + n);
                    k = a < cx0 ? (WORD)(cx0 - a) : 0;
                    if (b > cx1)
                        b = cx1;
                    a = (WORD)(a + k);
                    if (a < b) {
                        if (colour == -1)
                            CopyMem((APTR)(p + k), d + a, (ULONG)(b - a));
                        else if (colour >= 0)
                            memset(d + a, colour, (ULONG)(b - a));
                        else {
                            const UBYTE *t = h2_xform[-colour - XFORM_FIRST];
                            for (; a < b; a++)
                                d[a] = t[d[a]];
                        }
                    }
                } else {
                    WORD xe = (WORD)(x + r->w - 1 - u); /* where pixel u goes */
                    for (k = 0; k < n; k++, xe--)
                        if (xe >= cx0 && xe < cx1)
                            d[xe] = colour == -1 ? p[k] : colour >= 0 ? (UBYTE)colour : h2_xform[-colour - XFORM_FIRST][d[xe]];
                }
                p += n;
            } else {
                const UBYTE *t;
                UBYTE ty = *p++;
                n = (UBYTE)(n - 0x80);
                if (ty >= XFORM_FIRST && ty < XFORM_FIRST + XFORM_TABLES && colour == -1 && (what & CK_XFORM)) {
                    t = h2_xform[ty - XFORM_FIRST];
                    if (!mirror) {
                        a = (WORD)(x + u), b = (WORD)(a + n);
                        if (a < cx0)
                            a = cx0;
                        if (b > cx1)
                            b = cx1;
                        for (; a < b; a++)
                            d[a] = t[d[a]];
                    } else {
                        b = (WORD)(x + r->w - u), a = (WORD)(b - n); /* [a, b) */
                        if (a < cx0)
                            a = cx0;
                        if (b > cx1)
                            b = cx1;
                        for (; a < b; a++)
                            d[a] = t[d[a]];
                    }
                }
            }
            u = (WORD)(u + n);
        }
    }
}

void ck_sprite(const Chunky *s, const CkClip *c, const SpriteRec *r, WORD x, WORD y, BOOL mirror)
{
    sprite(s, c, r, x, y, mirror, -1, CK_IMAGE | CK_XFORM);
}

void ck_sprite_part(const Chunky *s, const CkClip *c, const SpriteRec *r, WORD x, WORD y, BOOL mirror, UBYTE what)
{
    sprite(s, c, r, x, y, mirror, -1, what);
}

void ck_sprite_colour(const Chunky *s, const CkClip *c, const SpriteRec *r, WORD x, WORD y, BOOL mirror, UBYTE colour)
{
    sprite(s, c, r, x, y, mirror, colour, CK_IMAGE);
}

void ck_sprite_shade(const Chunky *s, const CkClip *c, const SpriteRec *r, WORD x, WORD y, BOOL mirror, UBYTE t)
{
    if (t >= XFORM_FIRST && t < XFORM_FIRST + XFORM_TABLES)
        sprite(s, c, r, x, y, mirror, (WORD)-t, CK_IMAGE);
}

BOOL ck_sprite_hit(const SpriteRec *r, WORD u, WORD v)
{
    const UBYTE *p;
    WORD row, x = 0;
    if (!r || r->img == NO_DATA || u < 0 || v < 0 || u >= (WORD)r->w || v >= (WORD)r->h)
        return FALSE;
    p = r->fast + r->img;
    for (row = 0; row < v; row++)
        p = skip_row(p);
    for (;;) {
        UBYTE n;
        if (*p == 0xFF)
            return FALSE;
        x = (WORD)(x + *p++);
        n = *p++;
        if (u < x)
            return FALSE;
        if (u < x + (n & 0x7F))
            return TRUE;
        x = (WORD)(x + (n & 0x7F));
        p += n < 0x80 ? n : 1;
    }
}

void ck_fill(const Chunky *s, WORD x, WORD y, WORD w, WORD h, UBYTE colour)
{
    UBYTE *d;
    if (!clip_rect(s, &x, &y, &w, &h))
        return;
    for (d = s->base + (LONG)y * (LONG)s->pitch + x; h > 0; h--, d += s->pitch)
        memset(d, colour, (ULONG)w);
}

void ck_copy(const Chunky *dst, WORD dx, WORD dy, const Chunky *src, WORD sx, WORD sy, WORD w, WORD h)
{
    const UBYTE *sp;
    UBYTE *dp;
    if (dx < 0) w = (WORD)(w + dx), sx = (WORD)(sx - dx), dx = 0;
    if (dy < 0) h = (WORD)(h + dy), sy = (WORD)(sy - dy), dy = 0;
    if (sx < 0) w = (WORD)(w + sx), dx = (WORD)(dx - sx), sx = 0;
    if (sy < 0) h = (WORD)(h + sy), dy = (WORD)(dy - sy), sy = 0;
    if (dx + w > dst->w) w = (WORD)(dst->w - dx);
    if (dy + h > dst->h) h = (WORD)(dst->h - dy);
    if (sx + w > src->w) w = (WORD)(src->w - sx);
    if (sy + h > src->h) h = (WORD)(src->h - sy);
    if (w <= 0 || h <= 0)
        return;
    sp = src->base + (LONG)sy * (LONG)src->pitch + sx;
    dp = dst->base + (LONG)dy * (LONG)dst->pitch + dx;
    for (; h > 0; h--, sp += src->pitch, dp += dst->pitch)
        CopyMem((APTR)sp, dp, (ULONG)w);
}

void ck_remap(const Chunky *s, WORD x, WORD y, WORD w, WORD h, const UBYTE *map)
{
    UBYTE *d;
    WORD k;
    if (!clip_rect(s, &x, &y, &w, &h))
        return;
    for (d = s->base + (LONG)y * (LONG)s->pitch + x; h > 0; h--, d += s->pitch)
        for (k = 0; k < w; k++)
            d[k] = map[d[k]];
}

void ck_transform(const Chunky *s, WORD x, WORD y, WORD w, WORD h, UBYTE t)
{
    if (t >= XFORM_FIRST && t < XFORM_FIRST + XFORM_TABLES)
        ck_remap(s, x, y, w, h, h2_xform[t - XFORM_FIRST]);
}

void ck_sprite_fx(const Chunky *s, const CkClip *c, const SpriteRec *r, WORD x, WORD y, BOOL mirror, const UBYTE *map,
                  UBYTE level, BOOL xforms)
{
    static const UBYTE bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    const UBYTE *p;
    WORD cx0 = 0, cy0 = 0, cx1 = s->w, cy1 = s->h, row;
    if (!r || r->img == NO_DATA || !r->w || !level)
        return;
    if (c) {
        if (c->x0 > cx0) cx0 = c->x0;
        if (c->y0 > cy0) cy0 = c->y0;
        if (c->x1 < cx1) cx1 = c->x1;
        if (c->y1 < cy1) cy1 = c->y1;
    }
    p = r->fast + r->img;
    for (row = 0; row < (WORD)r->h; row++) {
        WORD dy = (WORD)(y + row), u = 0;
        UBYTE *d;
        const UBYTE *bay = bayer[row & 3];
        if (dy < cy0) {
            p = skip_row(p);
            continue;
        }
        if (dy >= cy1)
            break;
        d = s->base + (LONG)dy * (LONG)s->pitch;
        for (;;) {
            UBYTE sk = *p++, n, k;
            if (sk == 0xFF)
                break;
            u = (WORD)(u + sk);
            n = *p++;
            if (n < 0x80) {
                for (k = 0; k < n; k++) {
                    WORD su = (WORD)(mirror ? r->w - 1 - (u + k) : u + k), dx = (WORD)(x + su);
                    if (dx < cx0 || dx >= cx1 || (level < 16 && bay[su & 3] >= level))
                        continue;
                    d[dx] = map ? map[p[k]] : p[k];
                }
                p += n;
            } else {
                UBYTE ty = *p++;
                n = (UBYTE)(n - 0x80);
                if (xforms && ty >= XFORM_FIRST && ty < XFORM_FIRST + XFORM_TABLES)
                    for (k = 0; k < n; k++) {
                        WORD su = (WORD)(mirror ? r->w - 1 - (u + k) : u + k), dx = (WORD)(x + su);
                        if (dx >= cx0 && dx < cx1)
                            d[dx] = h2_xform[ty - XFORM_FIRST][d[dx]];
                    }
            }
            u = (WORD)(u + n);
        }
    }
}

ULONG ck_encode(const UBYTE *pix, const UBYTE *kind, UWORD w, UWORD h, UBYTE *out)
{
    ULONG n = 0;
    UWORD y, x, skip, k, run;
#define PUT(v) (out ? (out[n++] = (UBYTE)(v)) : (n++, 0))
    for (y = 0; y < h; y++) {
        const UBYTE *pr = pix + (ULONG)y * w, *kr = kind + (ULONG)y * w;
        x = 0;
        for (;;) {
            for (skip = 0; x < w && !kr[x]; x++)
                skip++;
            if (x == w)
                break;
            while (skip > 254) {
                PUT(254);
                PUT(0);
                skip -= 254;
            }
            PUT(skip);
            if (kr[x] == 1) {
                for (run = 0; x + run < w && run < 127 && kr[x + run] == 1; run++)
                    ;
                PUT(run);
                for (k = 0; k < run; k++)
                    PUT(pr[x + k]);
            } else {
                for (run = 0; x + run < w && run < 127 && kr[x + run] == kr[x]; run++)
                    ;
                PUT(0x80 + run);
                PUT(kr[x]);
            }
            x = (UWORD)(x + run);
        }
        PUT(0xFF);
    }
#undef PUT
    return n;
}
