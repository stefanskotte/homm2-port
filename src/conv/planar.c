#include "planar.h"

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
