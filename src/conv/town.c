/* The castle screen's banks (see town.h). */
#include "town.h"

#include <stdio.h>
#include <string.h>

#include "battle.h"

static int has_prefix(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }

/* An ICN the castle screen draws, by name (without .ICN). */
static int wanted(const char *base)
{
    static const char *const fixed[] = { "STRIP", "CREST", "SMALLBAR", "TOWNNAME", "TREASURY", "CASLWIND", "CASLXTRA",
                                         "BLDGXTRA", "TOWNWIND", "STONEBAK", "RECRBKG", "RECRUIT",
                                         /* the mage guild, well, tavern, marketplace and shipyard dialogs */
                                         "WELLBKG", "WELLXTRA", "TAVWIN", "TRADPOST", "BOATWIND" };
    unsigned i;
    for (i = 0; i < sizeof fixed / sizeof *fixed; i++)
        if (!strcmp(base, fixed[i]))
            return 1;
    return has_prefix(base, "TOWNBKG") || has_prefix(base, "TWN") || has_prefix(base, "CSTL") ||
           has_prefix(base, "MONH") || has_prefix(base, "PORT0") ||
           has_prefix(base, "MAGEGLD");
}

void town_write(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name))
{
    unsigned long bytes = 0;
    unsigned n = 0, e;
    int a, b;
    for (a = 0; a < naggs; a++)
        for (e = 0; e < aggs[a]->count; e++) {
            char base[16];
            const char *name = aggs[a]->ent[e].name;
            size_t nl = strlen(name);
            int dup = 0;
            if (nl < 5 || nl - 4 >= sizeof base || strcmp(name + nl - 4, ".ICN"))
                continue;
            memcpy(base, name, nl - 4);
            base[nl - 4] = 0;
            if (!wanted(base))
                continue;
            /* The expansion's archive comes first and overrides: write each name once. */
            for (b = 0; b < a && !dup; b++)
                dup = agg_find(aggs[b], name) != NULL;
            if (dup)
                continue;
            bytes += icn_write_obj(aggs, naggs, q, base, outpath);
            n++;
        }
    printf("  town: %u banks, %lu KB\n", n, bytes / 1024);
}
