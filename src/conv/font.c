#include "font.h"

#include <string.h>

#include "../common/layout.h"
#include "../common/xform.h"
#include "icn.h"
#include "io.h"

#define NFONTS 2
#define NCOLOURS 3
#define FIRST_SHADE 10 /* original palette: the font ramp 10 (brightest) .. 36 */
#define LAST_SHADE 36
#define HDR 12
#define FONT_HDR 16
#define GLYPH_REC 12

static const char *const font_icn[NFONTS] = { "SMALFONT.ICN", "FONT.ICN" };
static const int font_line[NFONTS] = { 11, 17 };  /* fheroes2 getFontHeight */
static const int font_space[NFONTS] = { 4, 6 };   /* fheroes2 _getSpaceCharWidth */

/* fheroes2 (engine/pal.cpp) yellowTextTable for the original indices 10..36. */
static const uint8_t yellow_ramp[LAST_SHADE - FIRST_SHADE + 1] = { 114, 115, 115, 116, 117, 117, 118, 119, 119,
                                                                    120, 121, 121, 122, 123, 123, 124, 125, 125,
                                                                    126, 127, 127, 128, 129, 129, 130, 130, 130 };

static int orig_for(int colour, int o)
{
    switch (colour) {
    case UI_TEXT_YELLOW:
        return yellow_ramp[o - FIRST_SHADE];
    case UI_TEXT_GREY: /* fheroes2 grayTextTable: five shades darker */
        return o + 5 > LAST_SHADE ? LAST_SHADE : o + 5;
    default:
        return o;
    }
}

static int nearest(const Quant *q, int reserved, int r, int g, int b)
{
    int i, best = 0;
    long bd = 1L << 30;
    for (i = 0; i < 256; i++) {
        long dr = r - q->rgb[i][0], dg = g - q->rgb[i][1], db = b - q->rgb[i][2];
        long dd = dr * dr * 3 + dg * dg * 4 + db * db * 2; /* as ui.c */
        if ((i & (Q_BASE - 1)) >= Q_BASE - reserved)
            continue;
        if (dd < bd)
            bd = dd, best = i;
    }
    return best;
}

uint8_t *font_build(Agg *const *aggs, int naggs, const Quant *q, int reserved, const char *(*outpath)(const char *name),
                    size_t *len)
{
    OutBuf o;
    size_t font_at[NFONTS], recs_at[NFONTS];
    int f, i, c;
    uint8_t *ret;

    ob_init(&o);
    ob_bytes(&o, "H2FN", 4);
    ob_be16(&o, 1);
    ob_be16(&o, NFONTS);
    ob_be16(&o, NCOLOURS);
    ob_be16(&o, FONT_SHADES);
    for (i = 0; i < 256; i++) /* RTG: the original's strong darkening */
        ob_u8(&o, conv_rtg ? h2_xform[0][i] : (unsigned)nearest(q, reserved, q->rgb[i][0] / 2, q->rgb[i][1] / 2, q->rgb[i][2] / 2));
    for (c = 0; c < NCOLOURS; c++)
        for (i = 0; i < FONT_SHADES; i++) {
            int k = i - 2;
            ob_u8(&o, k >= 0 && k <= LAST_SHADE - FIRST_SHADE ? q->map[orig_for(c, FIRST_SHADE + k)] : 0);
        }
    for (f = 0; f < NFONTS; f++) {
        font_at[f] = o.len;
        for (i = 0; i < FONT_HDR; i++)
            ob_u8(&o, 0);
    }
    for (f = 0; f < NFONTS; f++) {
        size_t dlen;
        uint8_t *data = agg_load_any(aggs, naggs, font_icn[f], &dlen);
        int n, height = 0, odd = 0;
        size_t pix_at;
        if (!data || (n = icn_count(data, dlen)) < 96)
            die("%s missing or too short", font_icn[f]);
        n = 96; /* 0x20..0x7F: the English set */
        recs_at[f] = o.len;
        for (i = 0; i < n * GLYPH_REC; i++)
            ob_u8(&o, 0);
        for (i = 0; i < n; i++) {
            Sprite s;
            int j, w, h;
            uint8_t *r;
            if (icn_decode(data, dlen, i, &s) != 0)
                die("%s: glyph %d", font_icn[f], i);
            w = i == 0 ? 0 : s.w; /* the space: no pixels */
            h = i == 0 ? 0 : s.h;
            pix_at = o.len;
            for (j = 0; j < w * h; j++) {
                unsigned v = 0, p = s.pix[j];
                if (s.kind[j] == PX_SHADOW || (s.kind[j] == PX_OPAQUE && p == 50)) /* 50: a stray shadow (fheroes2) */
                    v = 1;
                else if (s.kind[j] == PX_OPAQUE) {
                    if (p < FIRST_SHADE || p > LAST_SHADE)
                        p = FIRST_SHADE, odd++;
                    v = 2 + p - FIRST_SHADE;
                }
                ob_u8(&o, v);
            }
            r = o.buf + recs_at[f] + (size_t)i * GLYPH_REC;
            r[0] = (uint8_t)w;
            r[1] = (uint8_t)h;
            r[2] = (uint8_t)s.ox;
            r[3] = (uint8_t)s.oy;
            r[4] = (uint8_t)(i == 0 ? font_space[f] : s.ox + s.w);
            r[8] = (uint8_t)(pix_at >> 24), r[9] = (uint8_t)(pix_at >> 16), r[10] = (uint8_t)(pix_at >> 8),
            r[11] = (uint8_t)pix_at;
            if (i && s.oy + s.h > height)
                height = s.oy + s.h;
            sprite_free(&s);
        }
        if (odd)
            printf("  %s: %d pixels outside the font ramp\n", font_icn[f], odd);
        {
            uint8_t *h = o.buf + font_at[f];
            unsigned vals[5] = { 0x20, (unsigned)n, (unsigned)height, (unsigned)font_line[f], (unsigned)font_space[f] };
            for (i = 0; i < 5; i++)
                h[i * 2] = (uint8_t)(vals[i] >> 8), h[i * 2 + 1] = (uint8_t)vals[i];
            h[12] = (uint8_t)(recs_at[f] >> 24), h[13] = (uint8_t)(recs_at[f] >> 16), h[14] = (uint8_t)(recs_at[f] >> 8),
            h[15] = (uint8_t)recs_at[f];
        }
        free(data);
    }
    if (outpath)
        ob_save(&o, outpath("font.bin"));
    *len = o.len;
    ret = xmalloc(o.len);
    memcpy(ret, o.buf, o.len);
    ob_free(&o);
    return ret;
}

/* ---------------------------------------------------------------- host renderer */

static unsigned be16(const uint8_t *p) { return (unsigned)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)be16(p) << 16 | be16(p + 2); }

static const uint8_t *font_hdr(const uint8_t *bank, int font)
{
    unsigned nc = be16(bank + 8), ns = be16(bank + 10);
    return bank + HDR + 256 + nc * ns + (size_t)font * FONT_HDR;
}

static const uint8_t *glyph(const uint8_t *bank, const uint8_t *fh, unsigned char ch)
{
    unsigned first = be16(fh), n = be16(fh + 2);
    if (ch < first || ch >= first + n)
        ch = '?';
    return bank + be32(fh + 12) + (size_t)(ch - first) * GLYPH_REC;
}

int font_width(const uint8_t *bank, const char *s, int font)
{
    const uint8_t *fh = font_hdr(bank, font);
    int w = 0;
    for (; *s; s++)
        w += glyph(bank, fh, (unsigned char)*s)[4];
    return w;
}

void font_draw(const uint8_t *bank, uint8_t *idx, int stride, int cx0, int cy0, int cx1, int cy1, int x, int y,
               const char *s, int font, int colour)
{
    const uint8_t *fh = font_hdr(bank, font), *shadow = bank + HDR;
    const uint8_t *map = bank + HDR + 256 + (size_t)colour * be16(bank + 10);
    for (; *s; s++) {
        const uint8_t *g = glyph(bank, fh, (unsigned char)*s), *pix = bank + be32(g + 8);
        int w = g[0], h = g[1], gx = x + (int8_t)g[2], gy = y + (int8_t)g[3], u, v;
        for (v = 0; v < h; v++)
            for (u = 0; u < w; u++) {
                int px = gx + u, py = gy + v, k = pix[v * w + u];
                uint8_t *d;
                if (!k || px < cx0 || px >= cx1 || py < cy0 || py >= cy1)
                    continue;
                d = idx + (size_t)py * stride + px;
                *d = k == 1 ? shadow[*d] : map[k];
            }
        x += g[4];
    }
}

void font_field(const uint8_t *bank, uint8_t *idx, int stride, int x, int y, int w, int h, const char *s, int font,
                int colour, int align)
{
    int tx = align == UI_ALIGN_CENTRE ? x + w / 2 - font_width(bank, s, font) / 2 : x;
    font_draw(bank, idx, stride, x, y, x + w, y + h, tx, y, s, font, colour);
}
