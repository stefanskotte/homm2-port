/* The hero screens' banks (see hero.h). */
#include "hero.h"

#include <stdio.h>

#include "battle.h"

void hero_write(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name))
{
    static const char *const icns[] = { "HEROBKG", "HEROEXTG", "HSICONS", "HSBTNS", "SWAPWIN",
                                        "SWAPBTN", "MINISS",   "ARTFX",   "VIEWARMY" };
    unsigned long bytes = 0;
    unsigned i;
    for (i = 0; i < sizeof icns / sizeof *icns; i++)
        bytes += icn_write_obj(aggs, naggs, q, icns[i], outpath);
    printf("  hero: %u banks, %lu KB\n", (unsigned)(sizeof icns / sizeof *icns), bytes / 1024);
}
