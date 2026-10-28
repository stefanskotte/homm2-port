#include "ui.h"

#include <string.h>

#include "../common/layout.h"
#include "font.h"
#include "icn.h"
#include "io.h"

#define PANEL_X UI_PANEL_PLANE_X /* picture offset in the 704-pixel-wide planes */
#define PANEL_W (UI_PANEL_PLANE_BPR * 8)

typedef struct {
    int w, h;
    uint8_t *rgb;
} Img;

static Agg *const *g_aggs;
static int g_naggs;
static const Quant *g_q;
static int g_reserved; /* palette entries the panels must not use: base and shadow tops */

static Img img_new(int w, int h)
{
    Img i;
    i.w = w;
    i.h = h;
    i.rgb = xcalloc((size_t)w * h, 3);
    return i;
}

static uint8_t *px(const Img *i, int x, int y) { return i->rgb + ((size_t)y * i->w + x) * 3; }

static void put(Img *d, const char *icn, int idx, int x, int y)
{
    size_t len;
    uint8_t *data = agg_load_any(g_aggs, g_naggs, icn, &len);
    Sprite s;
    int u, v;
    if (!data || icn_decode(data, len, idx, &s) != 0)
        die("interface sprite %s:%d missing", icn, idx);
    for (v = 0; v < s.h; v++)
        for (u = 0; u < s.w; u++) {
            int dx = x + s.ox + u, dy = y + s.oy + v;
            uint8_t k = s.kind[v * s.w + u];
            if (dx < 0 || dy < 0 || dx >= d->w || dy >= d->h)
                continue;
            if (k == PX_OPAQUE)
                memcpy(px(d, dx, dy), g_q->rgb[g_q->map[s.pix[v * s.w + u]]], 3);
            else if (k == PX_SHADOW) {
                uint8_t *p = px(d, dx, dy);
                p[0] /= 2, p[1] /= 2, p[2] /= 2;
            }
        }
    sprite_free(&s);
    free(data);
}

/* An ICN sprite box-filtered down to dw x dh. */
static void put_scaled(Img *d, const char *icn, int idx, int x, int y, int dw, int dh)
{
    Img t = img_new(128, 128);
    int u, v, a, b, c, sw, shh;
    size_t len;
    uint8_t *data = agg_load_any(g_aggs, g_naggs, icn, &len);
    Sprite s;
    if (!data || icn_decode(data, len, idx, &s) != 0)
        die("interface sprite %s:%d missing", icn, idx);
    sw = s.w, shh = s.h;
    sprite_free(&s);
    free(data);
    put(&t, icn, idx, 0, 0);
    for (v = 0; v < dh; v++)
        for (u = 0; u < dw; u++) {
            int x0 = u * sw / dw, x1 = (u + 1) * sw / dw, y0 = v * shh / dh, y1 = (v + 1) * shh / dh;
            long sum[3] = { 0, 0, 0 }, n = 0;
            for (b = y0; b < y1; b++)
                for (a = x0; a < x1; a++, n++)
                    for (c = 0; c < 3; c++)
                        sum[c] += px(&t, a, b)[c];
            for (c = 0; c < 3; c++)
                px(d, x + u, y + v)[c] = (uint8_t)(sum[c] / (n ? n : 1));
        }
    free(t.rgb);
}

static void copy(Img *d, const Img *s, int sx, int sy, int w, int h, int dx, int dy)
{
    int v;
    for (v = 0; v < h; v++)
        memcpy(px(d, dx, dy + v), px(s, sx, sy + v), (size_t)w * 3);
}

static int text(Img *d, const char *t, int x, int y, int draw)
{
    size_t len;
    uint8_t *f = agg_load_any(g_aggs, g_naggs, "SMALFONT.ICN", &len);
    for (; *t; t++) {
        Sprite s;
        int u, v;
        if (*t == ' ' || icn_decode(f, len, *t - 0x20, &s) != 0) {
            x += 4;
            continue;
        }
        if (draw)
            for (v = 0; v < s.h; v++)
                for (u = 0; u < s.w; u++)
                    if (s.kind[v * s.w + u] == PX_OPAQUE)
                        memcpy(px(d, x + u, y + s.oy + v), g_q->rgb[g_q->map[s.pix[v * s.w + u]]], 3);
        x += s.w + 1;
        sprite_free(&s);
    }
    free(f);
    return x;
}

static void ctext(Img *d, const char *t, int cx, int y)
{
    int w = text(d, t, 0, 0, 0);
    text(d, t, cx - w / 2, y, 1);
}

/* The whole map averaged down into w x h. */
static void radar(Img *d, const uint8_t *fb, const uint8_t *sh, int fw, int fh, int x, int y, int w, int h)
{
    int u, v, a, b, c;
    if (!fb) /* no map: the engine draws the radar */
        return;
    for (v = 0; v < h; v++)
        for (u = 0; u < w; u++) {
            int x0 = u * fw / w, x1 = (u + 1) * fw / w, y0 = v * fh / h, y1 = (v + 1) * fh / h;
            long sum[3] = { 0, 0, 0 }, n = 0;
            for (b = y0; b < y1; b++)
                for (a = x0; a < x1; a++, n++) {
                    int k = fb[(size_t)b * fw + a] | (sh[(size_t)b * fw + a] ? Q_BASE : 0);
                    for (c = 0; c < 3; c++)
                        sum[c] += g_q->rgb[k][c];
                }
            for (c = 0; c < 3; c++)
                px(d, x + u, y + v)[c] = (uint8_t)(sum[c] / (n ? n : 1));
        }
}

/* Nearest palette entry, with a small cache: the interface uses few distinct colours. */
static int nearest(const uint8_t *rgb)
{
    static uint32_t key[4096];
    static uint8_t val[4096];
    static int init;
    uint32_t k = ((uint32_t)rgb[0] << 16) | ((uint32_t)rgb[1] << 8) | rgb[2], h = (k * 2654435761u) >> 20;
    int i, best = 0;
    long bd = 1L << 30;
    if (!init) {
        memset(key, 0xFF, sizeof key);
        init = 1;
    }
    if (key[h] == k)
        return val[h];
    for (i = 0; i < 256; i++) {
        long dr = rgb[0] - g_q->rgb[i][0], dg = rgb[1] - g_q->rgb[i][1], db = rgb[2] - g_q->rgb[i][2];
        long dd = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (conv_rtg ? quant_is_cycle(i) : (i & (Q_BASE - 1)) >= Q_BASE - g_reserved)
            continue;
        if (dd < bd)
            bd = dd, best = i;
    }
    key[h] = k;
    val[h] = (uint8_t)best;
    return best;
}

/* Sample texts for the previews, per field of layout.h (the engine draws the real ones). */
static const char *const panel_sample[UI_NUM_PANEL_FIELDS] = {
    "2", "1", "7500", "20", "5", "20", "5", "5", "5", "Month: 1 Week: 1", "Day: 1",
    "Lord Kilburn", "Knight, level 1", "Move 1500", "Mana 10/10", "Army: 5 units",
};
static const char *const mini_sample[UI_NUM_MINI_FIELDS] = {
    "Lord Kilburn", "Move 1500  Mana 10/10", "Gold 7500", "Wood 20  Ore 20", "Month 1, Week 1", "Day 1",
};
#define UI_FIELD_ROW(id, x, y, w, h, font, colour, align) { x, y, w, h, font, colour, align },
static const int panel_fields[][7] = { UI_PANEL_FIELDS(UI_FIELD_ROW) };
static const int mini_fields[][7] = { UI_MINI_FIELDS(UI_FIELD_ROW) };

/* name: the panel without its dynamic texts (8 planes, see ui.h); preview: a .ppm of it with
 * the sample texts drawn from the font bank, as the engine draws them. */
static void save_panel(const Img *im, const char *name, const char *preview, const uint8_t *font,
                       const int (*fields)[7], const char *const *sample, int nfields,
                       const char *(*outpath)(const char *))
{
    OutBuf o;
    int p, x, y, bpr = PANEL_W / 8;
    uint8_t *idx = xcalloc((size_t)PANEL_W * im->h, 1);
    FILE *f;
    for (y = 0; y < im->h; y++)
        for (x = 0; x < im->w; x++)
            idx[(size_t)y * PANEL_W + PANEL_X + x] = (uint8_t)nearest(px(im, x, y));
    ob_init(&o);
    ob_bytes(&o, "H2PN", 4);
    ob_be16(&o, PANEL_W);
    ob_be16(&o, (unsigned)im->h);
    if (conv_rtg) /* chunky: PANEL_W bytes per row */
        ob_bytes(&o, idx, (size_t)PANEL_W * im->h);
    for (p = 0; p < 8 && !conv_rtg; p++)
        for (y = 0; y < im->h; y++)
            for (x = 0; x < bpr; x++) {
                unsigned b = 0;
                int k;
                for (k = 0; k < 8; k++)
                    b = (b << 1) | ((idx[(size_t)y * PANEL_W + x * 8 + k] >> p) & 1);
                ob_u8(&o, b);
            }
    ob_save(&o, outpath(name));
    ob_free(&o);
    for (x = 0; x < nfields; x++) {
        const int *fl = fields[x];
        font_field(font, idx + PANEL_X, PANEL_W, fl[0], fl[1], fl[2], fl[3], sample[x], fl[4], fl[5], fl[6]);
    }
    f = fopen(outpath(preview), "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", im->w, im->h);
        for (y = 0; y < im->h; y++)
            for (x = 0; x < im->w; x++)
                fwrite(g_q->rgb[idx[(size_t)y * PANEL_W + PANEL_X + x]], 1, 3, f);
        fclose(f);
    }
    free(idx);
}

static void icons(Img *s, const Img *bord, int x, int y)
{
    int i;
    copy(s, bord, 480, 176, 144, 128, x, y); /* frames and scroll tracks */
    for (i = 0; i < 4; i++) {
        put(s, "LOCATORS.ICN", 1 + i, x, y + i * 32);
        put(s, "LOCATORS.ICN", 1 + (i + 4) % 8, x + 72, y + i * 32);
    }
    /* The heroes, castles and the selection frame are drawn by the engine (panellist.c). */
}

/* 15 colours for the pixels of im inside [x0, x0 + w) x [y0, y0 + h) (k-means, weighted by
 * use), and each pixel's colour number 1..15 written to out (stride ow). */
static void band15(const Img *im, int x0, int y0, int w, int h, uint8_t out_rgb[15][3], uint8_t *out, int ow)
{
    double c[15][3], sum[15][4];
    int it, k, x, y, i;
    for (k = 0; k < 15; k++) /* seed from a spread of pixels */
        for (i = 0; i < 3; i++)
            c[k][i] = px(im, x0 + (k * 37) % w, y0 + (k * 53) % h)[i];
    for (it = 0; it <= 30; it++) {
        memset(sum, 0, sizeof sum);
        for (y = y0; y < y0 + h; y++)
            for (x = x0; x < x0 + w; x++) {
                const uint8_t *p = px(im, x, y);
                int best = 0;
                double bd = 1e30;
                for (k = 0; k < 15; k++) {
                    double d = 0;
                    for (i = 0; i < 3; i++)
                        d += (p[i] - c[k][i]) * (p[i] - c[k][i]);
                    if (d < bd)
                        bd = d, best = k;
                }
                if (it == 30)
                    out[(y - y0) * ow + (x - x0)] = (uint8_t)(best + 1);
                for (i = 0; i < 3; i++)
                    sum[best][i] += p[i];
                sum[best][3]++;
            }
        for (k = 0; k < 15; k++)
            if (sum[k][3] > 0)
                for (i = 0; i < 3; i++)
                    c[k][i] = sum[k][i] / sum[k][3];
    }
    for (k = 0; k < 15; k++)
        for (i = 0; i < 3; i++)
            out_rgb[k][i] = (uint8_t)(c[k][i] + 0.5);
}

/* The original right-hand panel (x 464..640 of the adventure screen) as sprite pixels. */
static void sprite_panel_build(const Img *bord, const uint8_t *fb, const uint8_t *sh, int fw, int fh,
                               const char *(*outpath)(const char *))
{
    enum { SX = 448, SW = 192, SH = 480, PX0 = 464 }; /* three 64-pixel attached pairs */
    static const int band_y[] = { 0, 168, 320, 392, 480 };
    Img s = img_new(640, 480);
    uint8_t *pix = xcalloc((size_t)SW * SH, 1), rgb[4][15][3];
    OutBuf o;
    FILE *f;
    int b, x, y;

    copy(&s, bord, 0, 0, 640, 480, 0, 0);
    radar(&s, fb, sh, fw, fh, 480, 16, 144, 144);
    icons(&s, bord, 480, 176);
    for (b = 0; b < 8; b++)
        put(&s, "ADVBTNS.ICN", b * 2, 480 + (b % 4) * 36, 320 + (b / 4) * 36);
    put(&s, "STONBACK.ICN", 0, 480, 392);
    put(&s, "SUNMOON.ICN", 0, 480, 393);
    ctext(&s, "Month: 1 Week: 1", 552, 424);
    ctext(&s, "Day: 1", 552, 442);
    for (b = 0; b < 4; b++)
        band15(&s, PX0, band_y[b], 640 - PX0, band_y[b + 1] - band_y[b], rgb[b],
               pix + (size_t)band_y[b] * SW + (PX0 - SX), SW);

    ob_init(&o);
    ob_bytes(&o, "H2SR", 4);
    ob_be16(&o, SX);
    ob_be16(&o, SW);
    ob_be16(&o, SH);
    ob_be16(&o, 4);
    for (b = 0; b < 4; b++) {
        ob_be16(&o, (unsigned)band_y[b]);
        ob_bytes(&o, rgb[b], 45);
    }
    ob_bytes(&o, pix, (size_t)SW * SH);
    ob_save(&o, outpath("sprpanel.bin"));
    ob_free(&o);

    /* Preview: the panel over black, as the sprites will show it. */
    f = fopen(outpath("sprpanel.ppm"), "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", SW, SH);
        for (y = 0; y < SH; y++)
            for (x = 0; x < SW; x++) {
                static const uint8_t black[3] = { 0, 0, 0 };
                int c = pix[(size_t)y * SW + x];
                for (b = 0; b < 3 && band_y[b + 1] <= y; b++)
                    ;
                fwrite(c ? rgb[b][c - 1] : black, 1, 3, f);
            }
        fclose(f);
    }
    free(pix);
    free(s.rgb);
}

/* The adventure map arrow (ADVMCO.ICN 0) as a 3-colour hardware sprite: "H2PT", u16 w, u16 h,
 * 3 x RGB8 for colours 1..3, then w x h bytes of colour numbers 0..3 (0 transparent); then the
 * wait cursor (ADVMCO.ICN 1, the hourglass) in the same colours: "H2WT", u16 w, u16 h, w x h
 * bytes. */
static void pointer_build(const char *(*outpath)(const char *))
{
    size_t len, n;
    uint8_t *data = agg_load_any(g_aggs, g_naggs, "ADVMCO.ICN", &len), *pix, rgb[3][3];
    double c[3][3], sum[3][4];
    Sprite s;
    OutBuf o;
    int it, k, i;
    if (!data || icn_decode(data, len, 0, &s) != 0)
        die("ADVMCO.ICN missing");
    n = (size_t)s.w * s.h;
    pix = xcalloc(n, 1);
    /* Seed with dark, mid and light: outline, blade, highlight. */
    for (k = 0; k < 3; k++)
        for (i = 0; i < 3; i++)
            c[k][i] = 40 + k * 100;
    for (it = 0; it <= 20; it++) {
        size_t j;
        memset(sum, 0, sizeof sum);
        for (j = 0; j < n; j++) {
            const uint8_t *p;
            int best = 0;
            double bd = 1e30;
            if (s.kind[j] != PX_OPAQUE)
                continue;
            p = g_q->rgb[g_q->map[s.pix[j]]];
            for (k = 0; k < 3; k++) {
                double d = 0;
                for (i = 0; i < 3; i++)
                    d += (p[i] - c[k][i]) * (p[i] - c[k][i]);
                if (d < bd)
                    bd = d, best = k;
            }
            pix[j] = (uint8_t)(best + 1);
            for (i = 0; i < 3; i++)
                sum[best][i] += p[i];
            sum[best][3]++;
        }
        for (k = 0; k < 3; k++)
            if (sum[k][3] > 0)
                for (i = 0; i < 3; i++)
                    c[k][i] = sum[k][i] / sum[k][3];
    }
    for (k = 0; k < 3; k++)
        for (i = 0; i < 3; i++)
            rgb[k][i] = (uint8_t)(c[k][i] + 0.5);
    ob_init(&o);
    ob_bytes(&o, "H2PT", 4);
    ob_be16(&o, s.w);
    ob_be16(&o, s.h);
    ob_bytes(&o, rgb, 9);
    ob_bytes(&o, pix, n);
    {
        Sprite w;
        if (icn_decode(data, len, 1, &w) == 0) {
            size_t j, wn = (size_t)w.w * w.h;
            uint8_t *wp = xcalloc(wn, 1);
            for (j = 0; j < wn; j++) {
                const uint8_t *p;
                int best = 0;
                long bd = 1L << 30;
                if (w.kind[j] != PX_OPAQUE)
                    continue;
                p = g_q->rgb[g_q->map[w.pix[j]]];
                for (k = 0; k < 3; k++) {
                    long d = 0;
                    for (i = 0; i < 3; i++)
                        d += (long)(p[i] - rgb[k][i]) * (p[i] - rgb[k][i]);
                    if (d < bd)
                        bd = d, best = k;
                }
                wp[j] = (uint8_t)(best + 1);
            }
            ob_bytes(&o, "H2WT", 4);
            ob_be16(&o, w.w);
            ob_be16(&o, w.h);
            ob_bytes(&o, wp, wn);
            free(wp);
            sprite_free(&w);
        }
    }
    ob_save(&o, outpath("pointer.bin"));
    ob_free(&o);
    free(pix);
    sprite_free(&s);
    free(data);
}

void ui_build(Agg *const *aggs, int naggs, const Quant *q, const uint8_t *fb, const uint8_t *sh, int fw, int fh,
              int sprite_panel, const char *(*outpath)(const char *name))
{
    static const int mini_buttons[] = { 0, 2, 4, 6, 8, 14 }; /* next hero, move, kingdom, spell, end turn, system */
    Img bord, ston, panel, mini;
    int i, x;
    uint8_t *font;
    size_t font_len;

    g_aggs = aggs;
    g_naggs = naggs;
    g_q = q;
    g_reserved = sprite_panel ? UI_SPRITE_COLOURS : UI_RESERVED_COLOURS;
    font = font_build(aggs, naggs, q, g_reserved, outpath, &font_len);
    bord = img_new(640, 480);
    put(&bord, "ADVBORD.ICN", 0, 0, 0);
    ston = img_new(144, 72);
    put(&ston, "STONBACK.ICN", 0, 0, 0);

    /* Full panel: radar | heroes + castles | buttons + date | resources + hero. */
    panel = img_new(640, 160);
    copy(&panel, &bord, 0, 0, 640, 16, 0, 0);    /* the ornate bar from the top border */
    copy(&panel, &bord, 0, 16, 16, 144, 0, 16);  /* left edge */
    radar(&panel, fb, sh, fw, fh, 16, 16, 144, 144);
    copy(&panel, &bord, 464, 16, 16, 144, 160, 16);
    copy(&panel, &bord, 480, 160, 144, 16, 176, 16);
    icons(&panel, &bord, 176, 32);
    copy(&panel, &bord, 464, 16, 16, 144, 320, 16);
    for (i = 0; i < 8; i++)
        put(&panel, "ADVBTNS.ICN", i * 2, 336 + (i % 4) * 36, 16 + (i / 4) * 36);
    put(&panel, "STONBACK.ICN", 0, 336, 88);
    put(&panel, "SUNMOON.ICN", 0, 336, 89);
    copy(&panel, &bord, 464, 16, 16, 144, 480, 16);
    put(&panel, "STONBACK.ICN", 0, 496, 16);
    put(&panel, "RESSMALL.ICN", 0, 497, 16);
    put(&panel, "STONBACK.ICN", 0, 496, 88);
    /* The dynamic texts (layout.h UI_PANEL_FIELDS) are left to the engine. */
    put(&panel, "SCROLL.ICN", 2, UI_TOGGLE_X, UI_TOGGLE_PANEL_Y); /* down: to the mini strip */
    save_panel(&panel, "panel.bin", "panel.ppm", font, panel_fields, panel_sample, UI_NUM_PANEL_FIELDS, outpath);

    /* Mini panel: the six most used buttons, the selected hero, gold and the date. */
    mini = img_new(640, 28);
    for (x = 0; x < 640; x += 144)
        copy(&mini, &ston, 0, 20, x + 144 > 640 ? 640 - x : 144, 28, x, 0);
    copy(&mini, &bord, 0, 13, 640, 3, 0, 0);
    for (i = 0; i < 6; i++)
        put_scaled(&mini, "ADVBTNS.ICN", mini_buttons[i], UI_TOGGLE_X - 4 - 6 * 26 + i * 26, 3, 25, 25);
    put(&mini, "SCROLL.ICN", 0, UI_TOGGLE_X, UI_TOGGLE_MINI_Y); /* up: back to the full panel */
    /* Texts: UI_MINI_FIELDS, drawn by the engine. */
    save_panel(&mini, "mini.bin", "mini.ppm", font, mini_fields, mini_sample, UI_NUM_MINI_FIELDS, outpath);
    if (!conv_rtg) /* (RTG: the game draws ADVMCO.ICN's pointers itself) */
        pointer_build(outpath);
    printf("  panel.bin, mini.bin, pointer.bin, font.bin: interface panels, the mouse pointer, the fonts\n");
    if (sprite_panel) {
        sprite_panel_build(&bord, fb, sh, fw, fh, outpath);
        printf("  sprpanel.bin: the right-hand panel as sprites\n");
    }

    free(bord.rgb);
    free(ston.rgb);
    free(panel.rgb);
    free(mini.rgb);
    free(font);
}
