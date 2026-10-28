#include "banks.h"

#include <string.h>

#include "icn.h"
#include "io.h"
#include "mp2.h"
#include "planar.h"

void banks_write_ground(const uint8_t *til, size_t len, const Quant *q, int reserved,
                        const char *(*outpath)(const char *name))
{
    unsigned n = rd_le16(til), i;
    OutBuf o;
    if (rd_le16(til + 2) != 32 || rd_le16(til + 4) != 32 || len < 6 + (size_t)n * 1024)
        die("GROUND32.TIL has an unexpected layout");
    ob_init(&o);
    ob_bytes(&o, "H2GR", 4);
    ob_be16(&o, n);
    ob_be16(&o, 32);
    for (i = 0; i < n; i++) {
        uint8_t px[1024];
        int k;
        for (k = 0; k < 1024; k++)
            px[k] = q->map[til[6 + i * 1024 + k]];
        if (conv_rtg) /* chunky, 32 rows of 32 bytes */
            ob_bytes(&o, px, 1024);
        else
            planar_put_image(&o, px, NULL, 32, 32);
    }
    for (i = 0; i < n; i++) {
        double s[3] = { 0, 0, 0 }, bd = 1e30;
        int k, c, best = 0;
        for (k = 0; k < 1024; k++)
            for (c = 0; c < 3; c++)
                s[c] += q->rgb[q->map[til[6 + i * 1024 + k]]][c];
        for (k = 0; k < (conv_rtg ? 256 : Q_BASE - reserved); k++) {
            double d = 0;
            if (conv_rtg && quant_is_cycle(k))
                continue;
            for (c = 0; c < 3; c++)
                d += (s[c] / 1024 - q->rgb[k][c]) * (s[c] / 1024 - q->rgb[k][c]);
            if (d < bd)
                bd = d, best = k;
        }
        ob_u8(&o, (unsigned)best);
    }
    ob_save(&o, outpath("ground.bin"));
    printf("  ground.bin: %u terrain tiles, %lu bytes\n", n, (unsigned long)o.len);
    ob_free(&o);
}

/* fheroes2 PAL::PaletteType::RED (src/engine/pal.cpp): the game's red recolouring, used
 * for the route marks a hero cannot reach this turn. */
static const uint8_t red_table[256] = {
    197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 180, 182, 184, 186, 208, 209,
    210, 210, 211, 211, 212, 213, 213, 196, 197, 197, 197, 197, 197, 197, 197, 197,
    197, 197, 197, 197, 197, 180, 180, 182, 182, 184, 186, 208, 209, 209, 210, 210,
    210, 211, 211, 193, 212, 212, 213, 213, 196, 197, 197, 197, 197, 197, 197, 208,
    209, 210, 211, 193, 212, 213, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197,
    197, 197, 197, 197, 197, 209, 210, 210, 211, 212, 212, 213, 196, 197, 197, 197,
    197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 180, 180, 180, 180,
    180, 182, 182, 183, 184, 185, 208, 188, 189, 190, 210, 191, 211, 193, 193, 194,
    195, 196, 197, 182, 184, 208, 209, 209, 210, 211, 211, 212, 213, 213, 196, 197,
    197, 197, 197, 197, 197, 197, 197, 197, 209, 209, 210, 210, 211, 211, 193, 212,
    213, 213, 213, 196, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 180,
    180, 180, 182, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191,
    192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207,
    208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 187, 211, 180, 180, 215, 191,
    192, 193, 194, 213, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197,
    211, 197, 211, 212, 196, 197, 197, 197, 197, 197, 250, 251, 252, 253, 197, 197,
};

void banks_write_objects(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name))
{
    banks_write_objects_part(aggs, naggs, q, outpath, 0, 1);
}

void banks_write_objects_part(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name),
                              unsigned part, unsigned parts)
{
    unsigned t, files = 0;
    unsigned long total = 0;
    for (t = BANK_COUNT * part / parts; t < BANK_COUNT * (part + 1) / parts; t++) {
        const char *base = bank_icn_name(t);
        char name[32];
        size_t len;
        uint8_t *d;
        int n, i;
        OutBuf hdr, blob;
        if (!base)
            continue;
        /* ROUTERED is not in the AGG: it is ROUTE recoloured. */
        snprintf(name, sizeof name, "%s.ICN", t == BANK_ROUTERED ? "ROUTE" : base);
        if (!(d = agg_load_any(aggs, naggs, name, &len)))
            continue;
        n = icn_count(d, len);
        ob_init(&hdr);
        ob_init(&blob);
        ob_bytes(&hdr, "H2OB", 4);
        ob_be16(&hdr, (unsigned)(n > 0 ? n : 0));
        ob_be16(&hdr, 0);
        for (i = 0; i < n; i++) {
            Sprite s;
            uint32_t img = 0xFFFFFFFFu, mask = 0xFFFFFFFFu, shadow = 0xFFFFFFFFu;
            int frames = d[6 + i * 13 + 8] & 0x1F;
            if (icn_decode(d, len, i, &s) == 0) {
                size_t k, np = (size_t)s.w * s.h;
                int opaque = 0, shade = 0;
                uint8_t *pix = xmalloc(np ? np : 1), *keep = xmalloc(np ? np : 1);
                for (k = 0; k < np; k++) {
                    opaque += s.kind[k] == PX_OPAQUE;
                    shade += s.kind[k] == PX_SHADOW;
                    pix[k] = s.kind[k] != PX_OPAQUE ? s.pix[k] : q->map[t == BANK_ROUTERED ? red_table[s.pix[k]] : s.pix[k]];
                    keep[k] = s.kind[k] == PX_OPAQUE;
                }
                if (conv_rtg) {
                    if (opaque || shade) { /* no separate shadow: all in the runs; mask: their length */
                        img = chunky_put_sprite(&blob, pix, s.kind, s.w, s.h);
                        mask = (uint32_t)blob.len - img;
                    }
                } else if (opaque) {
                    img = planar_put_image(&blob, pix, keep, s.w, s.h);
                    mask = planar_put_mask(&blob, s.kind, PX_OPAQUE, s.w, s.h, 0);
                }
                if (shade && !conv_rtg)
                    shadow = planar_put_mask(&blob, s.kind, PX_SHADOW, s.w, s.h, 0);
                ob_be16(&hdr, (unsigned)(uint16_t)s.ox);
                ob_be16(&hdr, (unsigned)(uint16_t)s.oy);
                ob_be16(&hdr, s.w);
                ob_be16(&hdr, s.h);
                free(pix);
                free(keep);
                sprite_free(&s);
            } else {
                ob_be16(&hdr, 0);
                ob_be16(&hdr, 0);
                ob_be16(&hdr, 0);
                ob_be16(&hdr, 0);
            }
            ob_u8(&hdr, (unsigned)frames);
            ob_u8(&hdr, 0);
            ob_be16(&hdr, 0);
            ob_be32(&hdr, img);
            ob_be32(&hdr, mask);
            ob_be32(&hdr, shadow);
        }
        ob_be32(&blob, 0); /* the blitter may read one word past a sprite */
        ob_be32(&hdr, (uint32_t)blob.len);
        ob_bytes(&hdr, blob.buf, blob.len);
        snprintf(name, sizeof name, "%s.obj", base);
        ob_save(&hdr, outpath(name));
        total += (unsigned long)hdr.len;
        files++;
        ob_free(&hdr);
        ob_free(&blob);
        free(d);
    }
    printf("  objects: %u ICN banks (*.obj), %lu KB\n", files, total / 1024);
}

/* ---- fog.bin: TIL::CLOF32 and ICN::CLOP32 as 32x32 cells (fheroes2 drawFog) ---- */

static void put_fog_cell(OutBuf *o, const uint8_t *pix, const uint8_t *kind)
{
    int y, x, p;
    if (conv_rtg) { /* chunky: 1024 palette indices (a shadow's: its transform), then 1024 PX_* */
        for (x = 0; x < 1024; x++)
            ob_u8(o, kind[x] != PX_CLEAR ? pix[x] : 0);
        ob_bytes(o, kind, 1024);
        return;
    }
    for (y = 0; y < 32; y++)
        for (p = 0; p < 8; p++) {
            uint32_t v = 0;
            for (x = 0; x < 32; x++)
                if (kind[y * 32 + x] == PX_OPAQUE && (pix[y * 32 + x] >> p) & 1)
                    v |= 0x80000000u >> x;
            ob_be32(o, v);
        }
    for (p = PX_OPAQUE; p <= PX_SHADOW; p++)
        for (y = 0; y < 32; y++) {
            uint32_t v = 0;
            for (x = 0; x < 32; x++)
                if (kind[y * 32 + x] == p)
                    v |= 0x80000000u >> x;
            ob_be32(o, v);
        }
}

void banks_write_fog(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name))
{
    size_t tlen, ilen;
    uint8_t *til = agg_load_any(aggs, naggs, "CLOF32.TIL", &tlen);
    uint8_t *icn = agg_load_any(aggs, naggs, "CLOP32.ICN", &ilen);
    uint8_t pix[1024], kind[1024];
    OutBuf o;
    int i, k;
    if (!til || !icn)
        die("CLOF32.TIL or CLOP32.ICN missing");
    if (rd_le16(til) < 4 || rd_le16(til + 2) != 32 || rd_le16(til + 4) != 32 || tlen < 6 + 4 * 1024)
        die("CLOF32.TIL has an unexpected layout");
    if (icn_count(icn, ilen) < 34)
        die("CLOP32.ICN has fewer than 34 sprites");
    ob_init(&o);
    ob_bytes(&o, "H2FG", 4);
    ob_be16(&o, 4 + 34);
    ob_be16(&o, 32);
    for (i = 0; i < 4; i++) {
        for (k = 0; k < 1024; k++) {
            pix[k] = q->map[til[6 + i * 1024 + k]];
            kind[k] = PX_OPAQUE;
        }
        put_fog_cell(&o, pix, kind);
    }
    for (i = 0; i < 34; i++) {
        Sprite s;
        int x, y;
        memset(pix, 0, sizeof pix);
        memset(kind, PX_CLEAR, sizeof kind);
        if (icn_decode(icn, ilen, i, &s) != 0)
            die("CLOP32.ICN sprite %d is malformed", i);
        for (y = 0; y < s.h; y++)
            for (x = 0; x < s.w; x++) {
                int cx = s.ox + x, cy = s.oy + y;
                if (cx < 0 || cy < 0 || cx >= 32 || cy >= 32)
                    continue;
                kind[cy * 32 + cx] = s.kind[y * s.w + x];
                pix[cy * 32 + cx] = q->map[s.pix[y * s.w + x]];
            }
        sprite_free(&s);
        put_fog_cell(&o, pix, kind);
    }
    ob_save(&o, outpath("fog.bin"));
    printf("  fog.bin: 4 + 34 fog cells, %lu bytes\n", (unsigned long)o.len);
    ob_free(&o);
    free(til);
    free(icn);
}
