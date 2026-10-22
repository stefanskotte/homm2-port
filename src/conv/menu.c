/* The front end's banks (see menu.h). */
#include "menu.h"

#include <stdio.h>

#include "battle.h"
#include "io.h"

void menu_write(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name))
{
    static const char *const icns[] = { "HEROES", "BTNSHNGL", "SHNGANIM", "REDBACK", "BTNNEWGM", "BTNMP", "BTNHOTST", "NGHSBKG", "NGEXTRA",
                                        "REQSBKG", "REQUESTS", "REQBKG", "REQUEST", "ESCROLL", "CPANBKG", "CPANEL",
                                        /* the kingdom overview (with the small artifacts and skills of its hero rows) */
                                        "OVERBACK", "OVERVIEW", "SCROLL", "ARTFX", "MINISS",
                                        /* System Options and the battle options */
                                        "SPANBKG", "SPANEL", "SPANBTN", "CSPANBKG", "CSPANEL", "CSPANBTN",
                                        /* the high scores */
                                        "HSBKG", "HISCORE" };
    unsigned long bytes = 0;
    unsigned i;
    OutBuf o;
    for (i = 0; i < sizeof icns / sizeof *icns; i++)
        bytes += icn_write_obj(aggs, naggs, q, icns[i], outpath);
    ob_init(&o);
    ob_bytes(&o, "H2MN", 4);
    ob_be16(&o, 1);
    ob_u8(&o, naggs > 1 ? 1 : 0); /* HEROES2X.AGG is opened first when it is there */
    ob_save(&o, outpath("menu.bin"));
    ob_free(&o);
    printf("  menu: %u banks, %lu KB%s\n", (unsigned)(sizeof icns / sizeof *icns), bytes / 1024,
           naggs > 1 ? ", with the Price of Loyalty" : "");
}
