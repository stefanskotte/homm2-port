/* The adventure map's screens: see adventure.h. */
#include "adventure.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "battle.h"
#include "io.h"

/* fheroes2 PAL::GetPalette( PaletteType::TAN ) (engine/pal.cpp, GPL-2.0-or-later): original
 * palette index -> original palette index. */
static const uint8_t tan_table[256] = {
    213, 213, 213, 213, 213, 213, 213, 213, 213, 213, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 200, 201, 203, 204, 206, 207,
    208, 209, 210, 211, 213, 213, 213, 213, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 199, 200, 201, 203, 204, 205, 207,
    207, 209, 210, 211, 212, 198, 198, 198, 198, 198, 201, 203, 205, 207, 208, 210, 210, 211, 212, 212, 213, 213, 213, 213, 213, 213, 213, 198, 198,
    198, 199, 201, 203, 204, 206, 207, 208, 209, 210, 211, 212, 213, 213, 213, 213, 213, 213, 213, 213, 213, 198, 198, 198, 198, 198, 198, 198, 198,
    198, 198, 198, 198, 198, 198, 198, 198, 198, 200, 201, 203, 204, 206, 207, 198, 198, 198, 198, 198, 198, 198, 198, 198, 200, 201, 203, 204, 206,
    207, 208, 209, 210, 212, 213, 213, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 199, 201, 203, 204, 206, 207, 208, 209, 211, 212,
    213, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 199, 201, 202, 204, 206, 207, 198, 198, 198, 198, 198,
    198, 198, 198, 198, 198, 198, 198, 198, 199, 202, 205, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 200, 203, 204, 207, 208, 209, 201,
    203, 207, 209, 206, 209, 208, 198, 198, 207, 213, 198, 201, 206, 208, 201, 203, 207, 206, 198, 198, 198, 198, 213, 213
};

/* tan.bin: for each of our colours the one the TAN palette makes of it. An original colour that
 * became ours stands for it (the closest one when several did); our colours that no original
 * became (the panel's, shadows) go by brightness to the original colour nearest in brightness. */
static void write_tan(const uint8_t *pal6, const Quant *q, const char *(*outpath)(const char *name))
{
    uint8_t out[256];
    int c, o;
    for (c = 0; c < 256 && conv_rtg; c++) /* the original palette: the table as it is */
        out[c] = tan_table[c];
    for (c = 0; c < 256 && !conv_rtg; c++) {
        int best = -1;
        long bd = 0;
        for (o = 0; o < 256; o++) {
            long dr = (long)q->rgb[c][0] - pal6[o * 3] * 4, dg = (long)q->rgb[c][1] - pal6[o * 3 + 1] * 4, db = (long)q->rgb[c][2] - pal6[o * 3 + 2] * 4;
            long d = dr * dr + dg * dg + db * db;
            if (q->map[o] != c && c < Q_BASE)
                d += 1L << 30; /* prefer the originals that became this colour */
            if (best < 0 || d < bd)
                best = o, bd = d;
        }
        out[c] = q->map[tan_table[best]];
    }
    {
        OutBuf ob;
        ob_init(&ob);
        ob_bytes(&ob, out, 256);
        ob_save(&ob, outpath("tan.bin"));
        ob_free(&ob);
    }
}

void adventure_write(Agg *const *aggs, int naggs, const uint8_t *pal6, const Quant *q, const char *(*outpath)(const char *name))
{
    static const char *const icns[] = { "ADVBORD", "VIEWWRLD", "VIEW_ALL", "VIEWMINE", "VIEWRSRC", "VIEWRTFX", "VIEWTWNS",
                                        "VIEWHROS", "VIEWPUZL", "PUZZLE",   "MISC4",    "MISC6",
                                        "MISC12",   "LETTER4",  "LETTER6",  "LETTER12", "VWFLAG4",  "VWFLAG6",  "VWFLAG12",
                                        "APANBKG",  "APANEL" };
    unsigned long bytes = 0;
    if (conv_rtg) /* the mouse pointers: the RTG game draws them (the AGA one has pointer.bin) */
        bytes += icn_write_obj(aggs, naggs, q, "ADVMCO", outpath);
    unsigned i;
    for (i = 0; i < sizeof icns / sizeof *icns; i++)
        bytes += icn_write_obj(aggs, naggs, q, icns[i], outpath);
    write_tan(pal6, q, outpath);
    printf("  adventure: %u banks, %lu KB, tan.bin\n", (unsigned)(sizeof icns / sizeof *icns), bytes / 1024);
}
