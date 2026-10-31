/* pathtest: the human heroes' route search of path.c on original maps (host test tool).
 *
 *   pathtest [-s seed] [-r repeats] [-v] MAPFILE...
 *
 * For each map, each hero of a colour that plays is searched from with its full movement points
 * and with a third of them (the "last move" rule), and once more after a step (the search
 * begun again); then the first of them boards the map's first boat (a search over the sea, the
 * slowest on a 68030). Prints per map the tiles reached, a checksum of every tile's route (from, cost,
 * points left) and the time the searches took; the checksums do not depend on timing, so two
 * builds of path.c can be compared by their output with the times cut off (cut -d' ' -f1-4).
 * Also checks that path_update_step in small parts gives the same routes, and that
 * path_update_to gives each reached tile the same cost and a route of that cost (searching
 * again every few targets, so both today's search carried on and the whole one are checked).
 *
 * Build (from the project root):
 *   cc -std=c99 -Wall -Wextra -O2 -Isrc/game -o build/host/pathtest src/game/tools/pathtest.c \
 *      src/game/ *.c src/conv/mp2.c src/conv/io.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../../conv/io.h"
#include "advmap.h"
#include "objinfo.h"
#include "path.h"

static int fails;

static int dump; /* -d: every reached tile's cost (to compare two builds' costs) */

static uint32_t sum_nodes(const Pathfinder *pf, const World *w, unsigned *reached)
{
    uint32_t s = 2166136261u;
    int32_t i, n = w->map.w * w->map.h;
    *reached = 0;
    for (i = 0; i < n; i++) {
        const PathNode *p = &pf->nodes[i];
        if (p->from < 0)
            continue;
        ++*reached;
        if (dump)
            printf("    %ld %lu\n", (long)i, (unsigned long)p->cost);
        s = (s ^ (uint32_t)i) * 16777619u;
        s = (s ^ (uint32_t)p->from) * 16777619u;
        s = (s ^ p->cost) * 16777619u;
        s = (s ^ p->remaining) * 16777619u;
    }
    return s;
}

static unsigned targeted, today_only;

/* path_update_to for the tiles pf reached (every step-th), on pf3, against pf's costs. */
static void check_to(const char *name, int hi, int pass, const Pathfinder *pf, Pathfinder *pf3, World *w, Hero *h, int step)
{
    int32_t i, n = w->map.w * w->map.h;
    int k = 0;
    for (i = (hi + pass) % step; i < n; i += step) {
        static Path p;
        uint32_t sum = 0;
        int s, len;
        if (pf->nodes[i].from < 0)
            continue;
        if (k++ % 5 == 0)
            path_reset(pf3);
        path_update_to(pf3, w, h, i);
        targeted++;
        today_only += pf3->use_day;
        len = path_build(pf3, w, i, &p);
        for (s = 0; s < len; s++)
            sum += p.steps[s].penalty;
        if (len <= 0 && path_build(pf, w, i, &p) <= 0)
            continue; /* longer than a Path holds, either way */
        if (path_cost(pf3, i) != pf->nodes[i].cost || len <= 0 || sum != pf->nodes[i].cost) {
            printf("FAIL %s: hero %d pass %d: tile %ld cost %lu (route %d steps, %lu), the whole search %lu%s\n", name, hi, pass,
                   (long)i, (unsigned long)path_cost(pf3, i), len, (unsigned long)sum, (unsigned long)pf->nodes[i].cost,
                   pf3->use_day ? " (today's)" : "");
            if (++fails > 20)
                exit(1);
        }
    }
}

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static int run(const char *path, uint32_t seed, int repeats, int verbose)
{
    static World w;
    static Pathfinder pf, pf2, pf3;
    size_t len;
    uint8_t *d = load_file(path, &len);
    const char *name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    uint32_t total = 2166136261u;
    unsigned reached_all = 0, searches = 0;
    double ms = 0, sea_ms = 0, click_ms = 0;
    unsigned click_tiles = 0;
    unsigned sea = 0;
    int hi, r, pass, b;
    if (!d || world_load(&w, d, len, strstr(name, ".MX2") || strstr(name, ".mx2"), seed) != 0) {
        printf("%s: cannot load\n", name);
        free(d);
        return 1;
    }
    if (path_init(&pf, &w) || path_init(&pf2, &w) || path_init(&pf3, &w)) {
        printf("%s: out of memory\n", name);
        return 1;
    }
    for (hi = 0; hi < w.nheroes; hi++) {
        Hero *h = &w.heroes[hi];
        uint32_t full;
        if (h->gone || h->color >= 6 || !w.kingdoms[h->color].playing)
            continue;
        full = world_max_move_points(&w, h);
        for (pass = 0; pass < 2; pass++) {
            unsigned reached, r2;
            uint32_t s, s2;
            double t0;
            h->move_points = pass ? full / 3 : full;
            t0 = now_ms();
            for (r = 0; r < repeats; r++) {
                path_reset(&pf);
                path_update(&pf, &w, h);
            }
            ms += now_ms() - t0;
            searches += repeats;
            s = sum_nodes(&pf, &w, &reached);
            /* the same search in parts */
            path_reset(&pf2);
            while (path_update_step(&pf2, &w, h, 37))
                ;
            path_update(&pf2, &w, h);
            s2 = sum_nodes(&pf2, &w, &r2);
            if (s2 != s || r2 != reached) {
                printf("FAIL %s: hero %d pass %d: in parts %08lx (%u tiles), at once %08lx (%u tiles)\n", name, hi, pass,
                       (unsigned long)s2, r2, (unsigned long)s, reached);
                fails++;
            }
            check_to(name, hi, pass, &pf, &pf3, &w, h, 3);
            if (verbose)
                printf("  hero %d at (%d,%d) %lu points: %u tiles, %08lx\n", hi, h->x, h->y, (unsigned long)h->move_points,
                       reached, (unsigned long)s);
            total = (total ^ s) * 16777619u;
            reached_all += reached;
        }
        h->move_points = full;
    }
    /* at sea: the first hero of a playing colour on the first boat */
    for (hi = 0; hi < w.nheroes && (w.heroes[hi].gone || w.heroes[hi].color >= 6 || !w.kingdoms[w.heroes[hi].color].playing); hi++)
        ;
    for (b = 0; hi < w.nheroes && b < w.map.w * w.map.h && w.types[b] != OBJ_BOAT; b++)
        ;
    if (hi < w.nheroes && b < w.map.w * w.map.h) {
        static ActionResult ar;
        Hero *h = &w.heroes[hi];
        unsigned reached;
        uint32_t s;
        double t0;
        advmap_board(&w, hi, b, &ar);
        h->move_points = world_max_move_points(&w, h);
        t0 = now_ms();
        for (r = 0; r < repeats; r++) {
            path_reset(&pf);
            path_update(&pf, &w, h);
        }
        sea_ms = now_ms() - t0;
        searches += repeats;
        s = sum_nodes(&pf, &w, &reached);
        check_to(name, hi, 2, &pf, &pf3, &w, h, 1);
        {
            /* a click today from scratch, timed: the tile the route reaches with half the points */
            int32_t i, n = w.map.w * w.map.h, t = -1;
            for (i = 0; i < n; i++)
                if (pf.nodes[i].from >= 0 && pf.nodes[i].cost <= h->move_points / 2 && (t < 0 || pf.nodes[i].cost > pf.nodes[t].cost))
                    t = i;
            if (t >= 0) {
                t0 = now_ms();
                for (r = 0; r < repeats; r++) {
                    path_reset(&pf3);
                    path_update_to(&pf3, &w, h, t);
                }
                click_ms = (now_ms() - t0) / repeats;
                click_tiles = (unsigned)pf3.day_n;
            }
        }
        if (verbose)
            printf("  hero %d on the boat at (%d,%d) %lu points: %u tiles, %08lx\n", hi, h->x, h->y, (unsigned long)h->move_points,
                   reached, (unsigned long)s);
        total = (total ^ s) * 16777619u;
        reached_all += reached;
        sea = reached;
    }
    printf("%s %u %08lx %u %.1f ms, at sea %u tiles %.2f ms, a click half a day off %u tiles %.3f ms\n", name,
           searches / (repeats ? repeats : 1), (unsigned long)total, reached_all, ms / (repeats ? repeats : 1), sea,
           sea_ms / (repeats ? repeats : 1), click_tiles, click_ms);
    path_free(&pf);
    path_free(&pf2);
    path_free(&pf3);
    world_free(&w);
    free(d);
    return 0;
}

int main(int argc, char **argv)
{
    uint32_t seed = 1;
    int i, repeats = 1, verbose = 0;
    for (i = 1; i < argc && argv[i][0] == '-'; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc)
            seed = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-r") && i + 1 < argc)
            repeats = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-d"))
            dump = verbose = 1;
        else if (!strcmp(argv[i], "-v"))
            verbose = 1;
    }
    for (; i < argc; i++)
        run(argv[i], seed, repeats, verbose);
    printf("path_update_to: %u targets, %u by today's search\n", targeted, today_only);
    if (fails)
        printf("%d FAIL\n", fails);
    return fails != 0;
}
