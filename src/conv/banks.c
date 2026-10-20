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
        planar_put_image(&o, px, NULL, 32, 32);
    }
    for (i = 0; i < n; i++) {
        double s[3] = { 0, 0, 0 }, bd = 1e30;
        int k, c, best = 0;
        for (k = 0; k < 1024; k++)
            for (c = 0; c < 3; c++)
                s[c] += q->rgb[q->map[til[6 + i * 1024 + k]]][c];
        for (k = 0; k < Q_BASE - reserved; k++) {
            double d = 0;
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

void banks_write_objects(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name))
{
    unsigned t, files = 0;
    unsigned long total = 0;
    for (t = 0; t < BANK_COUNT; t++) {
        const char *base = bank_icn_name(t);
        char name[32];
        size_t len;
        uint8_t *d;
        int n, i;
        OutBuf hdr, blob;
        if (!base)
            continue;
        snprintf(name, sizeof name, "%s.ICN", base);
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
                    pix[k] = q->map[s.pix[k]];
                    keep[k] = s.kind[k] == PX_OPAQUE;
                }
                if (opaque) {
                    img = planar_put_image(&blob, pix, keep, s.w, s.h);
                    mask = planar_put_mask(&blob, s.kind, PX_OPAQUE, s.w, s.h, 0);
                }
                if (shade)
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
