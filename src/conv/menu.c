/* The front end's banks (see menu.h). */
#include "menu.h"

#include <stdio.h>

#include "battle.h"
#include "io.h"
#include "smk.h"

#include <string.h>

static const char *game_dir;

void menu_set_game_dir(const char *dir)
{
    game_dir = dir;
}

/* X_IVY is drawn in the palette of the expansion's campaign videos (fheroes2
 * NewPriceOfLoyaltyCampaign sets IVYPOL.SMK's): its indices are mapped through that palette to
 * the nearest colours of the game's (1 if the video is not there: the game's palette then). */
static int ivy_quant(const Quant *q, Quant *out)
{
    static const char *const where[] = { "DATA/IVYPOL.SMK", "ANIM/IVYPOL.SMK", "data/ivypol.smk", "anim/ivypol.smk" };
    char path[600];
    Smk s;
    int i, j, k;
    if (!game_dir)
        return 1;
    for (k = 0; k < 4; k++) {
        size_t n = strlen(game_dir);
        snprintf(path, sizeof path, "%s%s%s", game_dir, n && game_dir[n - 1] != '/' && game_dir[n - 1] != ':' ? "/" : "", where[k]);
        if (smk_open(&s, path) == 0)
            break;
    }
    if (k == 4)
        return 1;
    if (smk_next(&s)) {
        smk_close(&s);
        return 1;
    }
    *out = *q;
    for (i = 0; i < 256; i++) {
        int best = Q_FIRST_FREE, bd = 1 << 30;
        for (j = conv_rtg ? 0 : Q_FIRST_FREE; j < (conv_rtg ? 256 : Q_BASE); j++) {
            int dr = q->rgb[j][0] - s.pal[i * 3], dg = q->rgb[j][1] - s.pal[i * 3 + 1], db = q->rgb[j][2] - s.pal[i * 3 + 2];
            int d = 3 * dr * dr + 4 * dg * dg + 2 * db * db;
            if (conv_rtg && quant_is_cycle(j))
                continue;
            if (d < bd)
                bd = d, best = j;
        }
        out->map[i] = (uint8_t)best;
    }
    smk_close(&s);
    return 0;
}

void menu_write(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name))
{
    static const char *const icns[] = { "HEROES", "BTNSHNGL", "SHNGANIM", "REDBACK", "BTNNEWGM", "BTNMP", "BTNHOTST", "NGHSBKG", "NGEXTRA",
                                        "REQSBKG", "REQUESTS", "REQBKG", "REQUEST", "ESCROLL", "CPANBKG", "CPANEL",
                                        /* the kingdom overview (with the small artifacts and skills of its hero rows) */
                                        "OVERBACK", "OVERVIEW", "SCROLL", "ARTFX", "MINISS",
                                        /* System Options and the battle options */
                                        "SPANBKG", "SPANEL", "SPANBTN", "CSPANBKG", "CSPANEL", "CSPANBTN",
                                        /* the high scores */
                                        "HSBKG", "HISCORE",
                                        /* the campaigns' scenario screens (game_campaign.cpp) */
                                        "CAMPBKGG", "CAMPBKGE", "CAMPXTRG", "CAMPXTRE", "CTRACK00", "CTRACK01", "CTRACK02",
                                        "CTRACK03", "CTRACK04", "CTRACK05", "CTRACK06" };
    /* the expansion's campaigns (HEROES2X.AGG): their screens, the campaign choice */
    static const char *const pol_icns[] = { "X_CMPBKG", "X_CMPEXT", "X_CMPBTN", "X_TRACK1", "X_TRACK2", "X_TRACK3", "X_TRACK4",
                                            "X_IVY", "X_LOADCM",
                                            /* the credits' Price of Loyalty pages */
                                            "CBKGGRAV" };
    unsigned long bytes = 0;
    unsigned i;
    OutBuf o;
    for (i = 0; i < sizeof icns / sizeof *icns; i++)
        bytes += icn_write_obj(aggs, naggs, q, icns[i], outpath);
    for (i = 0; naggs > 1 && i < sizeof pol_icns / sizeof *pol_icns; i++) {
        static Quant ivy;
        int own = !strcmp(pol_icns[i], "X_IVY") && ivy_quant(q, &ivy) == 0;
        bytes += icn_write_obj(aggs, naggs, own ? &ivy : q, pol_icns[i], outpath);
    }
    ob_init(&o);
    ob_bytes(&o, "H2MN", 4);
    ob_be16(&o, 1);
    ob_u8(&o, naggs > 1 ? 1 : 0); /* HEROES2X.AGG is opened first when it is there */
    ob_save(&o, outpath("menu.bin"));
    ob_free(&o);
    printf("  menu: %u banks, %lu KB%s\n", (unsigned)(sizeof icns / sizeof *icns), bytes / 1024,
           naggs > 1 ? ", with the Price of Loyalty" : "");
}
