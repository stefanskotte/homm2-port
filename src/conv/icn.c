#include "icn.h"

#include <stdlib.h>
#include <string.h>

#include "io.h"

#define ICN_HDR 13

int icn_count(const uint8_t *icn, size_t len)
{
    unsigned n;
    if (len < 6)
        return -1;
    n = rd_le16(icn);
    if (6 + (size_t)n * ICN_HDR > len)
        return -1;
    return (int)n;
}

void sprite_free(Sprite *s)
{
    free(s->pix);
    free(s->kind);
    s->pix = s->kind = NULL;
}

/* Colour RLE opcodes:
 *   00        end of row
 *   01..7F n  n literal pixels follow
 *   80        end of sprite
 *   81..BF    skip (n - 0x80) transparent pixels
 *   C0 t [c]  transform run: count = t & 3, or the next byte when that is 0. With t & 0x40
 *             the run applies a palette transform ((t & 0x3C) >> 2) + 2 to what is below:
 *             2..5 darken (strong..light), 6..15 lighten. Without 0x40 it is transparent.
 *   C1 n c    n pixels of colour c
 *   C2..FF c  (op - 0xC0) pixels of colour c
 * Monochrome sprites use 00 / 01..7F (black pixels) / 80 / 81..FF (skip). */
int icn_decode(const uint8_t *icn, size_t len, int i, Sprite *s)
{
    int n = icn_count(icn, len);
    const uint8_t *h, *p, *end;
    uint32_t off, next;
    unsigned x = 0, y = 0;

    memset(s, 0, sizeof(*s));
    if (n < 0 || i < 0 || i >= n)
        return -1;
    h = icn + 6 + i * ICN_HDR;
    s->ox = (int16_t)rd_le16(h);
    s->oy = (int16_t)rd_le16(h + 2);
    s->w = rd_le16(h + 4);
    s->h = rd_le16(h + 6);
    s->flags = h[8];
    off = rd_le32(h + 9);
    next = (i + 1 < n) ? rd_le32(h + ICN_HDR + 9) : rd_le32(icn + 2);
    if (6 + (size_t)next > len || next < off)
        next = (uint32_t)(len - 6);
    p = icn + 6 + off;
    end = icn + 6 + next;

    s->pix = xcalloc((size_t)s->w * s->h, 1);
    s->kind = xcalloc((size_t)s->w * s->h, 1);

#define PUT(k, c)                                                    \
    do {                                                             \
        if (x < s->w && y < s->h) {                                  \
            s->kind[y * s->w + x] = (k);                             \
            s->pix[y * s->w + x] = (c);                              \
        }                                                            \
        x++;                                                         \
    } while (0)

    if (s->flags & 0x20) {
        while (p < end) {
            unsigned c = *p++, k;
            if (c == 0) {
                x = 0;
                y++;
            } else if (c < 0x80) {
                for (k = 0; k < c; k++)
                    PUT(PX_OPAQUE, 0);
            } else if (c == 0x80) {
                break;
            } else {
                x += c - 0x80;
            }
        }
        return 0;
    }

    while (p < end) {
        unsigned c = *p++, k, cnt;
        if (c == 0) {
            x = 0;
            y++;
        } else if (c < 0x80) {
            if (p + c > end)
                break;
            for (k = 0; k < c; k++)
                PUT(PX_OPAQUE, p[k]);
            p += c;
        } else if (c == 0x80) {
            break;
        } else if (c < 0xC0) {
            x += c - 0x80;
        } else if (c == 0xC0) {
            unsigned t;
            if (p >= end)
                break;
            t = *p++;
            cnt = t & 3;
            if (!cnt) {
                if (p >= end)
                    break;
                cnt = *p++;
            }
            if (t & 0x40) {
                unsigned type = ((t & 0x3C) >> 2) + 2;
                /* Darkening becomes a shadow; lightening (combat/UI only) is dropped, but for the
                 * RTG target (6..9: its tables in xform.h). */
                for (k = 0; k < cnt; k++) {
                    if (type <= 5 || (conv_rtg && type <= 9))
                        PUT(PX_SHADOW, type); /* (pix: the transform, 2 strong .. 5 light darkening) */
                    else
                        x++;
                }
            } else {
                x += cnt;
            }
        } else {
            unsigned col;
            if (c == 0xC1) {
                if (p + 2 > end)
                    break;
                cnt = *p++;
            } else {
                if (p + 1 > end)
                    break;
                cnt = c - 0xC0;
            }
            col = *p++;
            for (k = 0; k < cnt; k++)
                PUT(PX_OPAQUE, col);
        }
    }
#undef PUT
    return 0;
}
