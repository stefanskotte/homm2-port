#include "planar.h"

#include "icn.h"

uint32_t planar_put_image(OutBuf *o, const uint8_t *pix, const uint8_t *keep, unsigned w, unsigned h)
{
    unsigned ww = words_for(w), y, p, xw, b;
    uint32_t at = (uint32_t)o->len;
    for (y = 0; y < h; y++)
        for (p = 0; p < NPLANES; p++)
            for (xw = 0; xw < ww; xw++) {
                unsigned word = 0;
                for (b = 0; b < 16; b++) {
                    unsigned x = xw * 16 + b;
                    if (x < w && (!keep || keep[y * w + x]) && (pix[y * w + x] >> p) & 1)
                        word |= 0x8000u >> b;
                }
                ob_be16(o, word);
            }
    return at;
}

uint32_t planar_put_mask(OutBuf *o, const uint8_t *sel, uint8_t value, unsigned w, unsigned h, int interleaved)
{
    unsigned ww = words_for(w), y, p, xw, b, reps = interleaved ? NPLANES : 1;
    uint32_t at = (uint32_t)o->len;
    for (y = 0; y < h; y++)
        for (p = 0; p < reps; p++)
            for (xw = 0; xw < ww; xw++) {
                unsigned word = 0;
                for (b = 0; b < 16; b++) {
                    unsigned x = xw * 16 + b;
                    if (x < w && sel[y * w + x] == value)
                        word |= 0x8000u >> b;
                }
                ob_be16(o, word);
            }
    return at;
}

uint32_t chunky_put_sprite(OutBuf *o, const uint8_t *pix, const uint8_t *kind, unsigned w, unsigned h)
{
    uint32_t at = (uint32_t)o->len;
    unsigned y, x, skip, n, k;
    for (y = 0; y < h; y++) {
        const uint8_t *pr = pix + (size_t)y * w, *kr = kind + (size_t)y * w;
        x = 0;
        for (;;) {
            for (skip = 0; x < w && kr[x] == PX_CLEAR; x++)
                skip++;
            if (x == w)
                break;
            while (skip > 254) { /* a skip with no pixels */
                ob_u8(o, 254);
                ob_u8(o, 0);
                skip -= 254;
            }
            ob_u8(o, skip);
            if (kr[x] == PX_OPAQUE) {
                for (n = 0; x + n < w && n < 127 && kr[x + n] == PX_OPAQUE; n++)
                    ;
                ob_u8(o, n);
                for (k = 0; k < n; k++)
                    ob_u8(o, pr[x + k]);
            } else {
                for (n = 0; x + n < w && n < 127 && kr[x + n] == PX_SHADOW && pr[x + n] == pr[x]; n++)
                    ;
                ob_u8(o, 0x80 + n);
                ob_u8(o, pr[x]);
            }
            x += n;
        }
        ob_u8(o, 0xFF);
    }
    return at;
}
