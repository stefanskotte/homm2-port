/* randrender: h2conv with the map's random objects resolved first (host test tool), to look at
 * what randobj_resolve() makes of them in the reference render.
 *
 *   randrender [-seed N] <game dir> <out dir> <map file>
 *
 * Same output as "h2conv <game dir> <out dir> <map file>" (ref-orig.ppm etc.), but the map is
 * passed through randobj_resolve_ex() right after loading (kingdom races and PoL as randtest
 * chooses them). h2conv.c is compiled in unchanged: its mp2_load() call and main() are renamed
 * with macros.
 *
 * build: cc -std=c99 -O2 -Wall -Wextra -o build/host/randrender src/game/tools/randrender.c \
 *          <every src/conv .c file but h2conv.c> src/game/randobj.c src/game/randtab.c src/game/rnd.c \
 *          src/game/objinfo.c src/game/objtab.c -lm */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "../../conv/mp2.h"
#include "../randobj.h"
#include "../rnd.h"

static uint32_t rr_seed = 12345;
static const char *rr_map;
static int rr_load(const uint8_t *d, size_t len, Map *m);

#define mp2_load rr_load
#define main h2conv_main
#include "../../conv/h2conv.c"
#undef main
#undef mp2_load

static int rr_load(const uint8_t *d, size_t len, Map *m)
{
    uint8_t kr[6];
    size_t n = strlen(rr_map);
    int c, pol = n >= 4 && toupper((unsigned char)rr_map[n - 2]) == 'X' && (toupper((unsigned char)rr_map[n - 3]) == 'M' || toupper((unsigned char)rr_map[n - 3]) == 'H');
    if (mp2_load(d, len, m) != 0)
        return -1;
    for (c = 0; c < 6; c++)
        kr[c] = m->info[38 + c] < 6 ? m->info[38 + c] : (uint8_t)rnd_range(&rr_seed, 0, 5);
    randobj_resolve_ex(m, kr, pol, &rr_seed, NULL);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 2 && !strcmp(argv[1], "-seed")) {
        rr_seed = (uint32_t)strtoul(argv[2], NULL, 0);
        argv[2] = argv[0];
        argc -= 2;
        argv += 2;
    }
    if (argc != 4) {
        fprintf(stderr, "usage: randrender [-seed N] <game dir> <out dir> <map file>\n");
        return 10;
    }
    rr_map = argv[3];
    return h2conv_main(argc, argv);
}
