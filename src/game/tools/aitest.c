/* aitest: computer players on an original map (host test tool).
 *
 *   aitest [-d days] [-s seed] [-v] [-q] [-c days] [-b] [-H] [-L] MAPFILE...
 *
 * Loads the map (world_load), makes every kingdom on it a computer player, starts the fog as a
 * new game does (fog_game_start), then plays `days` days (default 28): each day every playing
 * kingdom takes its AI turn (ai_kingdom_turn), then world_new_day. Battles use the stand-in
 * (ai_battle_standin), with -b the battle engine (ai_battle_engine: battle_init + battle_auto).
 * -H prints a state hash per day and -L the AI log with day numbers (to compare two builds, e.g.
 * the host and the Amiga build under vamos).
 *
 * Per day and kingdom it prints the heroes (position, move points left, army strength, level),
 * the castles, the funds, and what the turn did (steps, visits, battles, buildings, troops
 * bought, heroes hired / lost) with the time the turn took. -v also prints the AI's own log
 * (targets, visits, battles, building); -q only prints the per-map summary. -c caps the
 * pathfinder search at that many days of movement (0 = AI default).
 *
 * Invariants checked after every turn (a failure is printed as "FAIL" and counted):
 *  - each hero that is not gone stands on a tile World.hero_at points back to, World.types holds OBJ_HERO
 *    there, the tile is passable (pass directions != 0) and not water (no boats for the AI);
 *  - no two heroes on one tile; hero_at has no stale entries;
 *  - move points are not "negative" (no unsigned wrap-around: at most the day's maximum +
 *    the bonuses of the day);
 *  - the funds are not negative; armies are not empty.
 *
 * Build (from the project root):
 *   cc -std=c99 -Wall -Wextra -O2 -o build/host/aitest src/game/tools/aitest.c \
 *      src/game/ *.c src/conv/mp2.c src/conv/io.c */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef NO_CLOCK /* vamos (host Amiga emulation): clock() ends the program with rc 252 */
#undef clock
#define clock() ((clock_t)0)
#endif

#include "../../conv/io.h"
#include "../ai.h"
#include "../army.h"
#include "../castle.h"
#include "../fog.h"
#include "../objinfo.h"
#include "../pass.h"
#include "../world.h"

static int verbose, quiet, hashes, engine;
static unsigned long fails;
/* sieges fought by the battle engine (-b): count, attacker wins, time */
static unsigned long sieges, siege_wins, siege_us, siege_worst_us, town_battles;

static void engine_hook(World *w, int hero, const ActBattle *b, AiBattleOutcome *out, void *user)
{
    int siege = b->castle >= 0 && castle_is_castle(&w->castles[b->castle]);
    clock_t t0 = clock();
    unsigned long us;
    ai_battle_engine(w, hero, b, out, user);
    us = (unsigned long)(clock() - t0) * (1000000ul / (unsigned long)CLOCKS_PER_SEC);
    if (siege) {
        sieges++;
        siege_wins += out->won;
        siege_us += us;
        if (us > siege_worst_us)
            siege_worst_us = us;
    } else if (b->castle >= 0) {
        town_battles++;
    }
}

/* The map file, read in small chunks (vamos' libnix stdio trips over one large fread). */
static uint8_t *read_map(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *d = NULL;
    size_t cap = 0, n = 0, got;
    if (!f)
        return NULL;
    do {
        if (n + 4096 > cap) {
            uint8_t *nd = realloc(d, cap = cap * 2 + 8192);
            if (!nd) {
                free(d);
                fclose(f);
                return NULL;
            }
            d = nd;
        }
        got = fread(d + n, 1, 4096, f);
        n += got;
    } while (got == 4096);
    fclose(f);
    *len = n;
    return d;
}

static int is_pol(const char *path)
{
    size_t n = strlen(path);
    return n > 4 && toupper((unsigned char)path[n - 2]) == 'X';
}

static unsigned log_day;
static void log_line(const char *text, void *user)
{
    (void)user;
    if (verbose == 2)
        printf("L %u %s\n", log_day, text);
    else if (verbose)
        printf("      | %s\n", text);
}

static const char *const colour_names[6] = { "blue", "green", "red", "yellow", "orange", "purple" };

static void fail(const char *what, int a, int b)
{
    fails++;
    printf("FAIL: %s (%d, %d)\n", what, a, b);
}

static void check(const World *w)
{
    int i, j;
    int32_t n = w->map.w * w->map.h, t;
    for (i = 0; i < w->nheroes; i++) {
        const Hero *h = &w->heroes[i];
        uint32_t max;
        if (h->gone) {
            if (h->color != C_NONE)
                fail("a gone hero still has a colour", i, h->color);
            continue;
        }
        t = world_index(w, h->x, h->y);
        if (h->x < 0 || h->y < 0 || h->x >= w->map.w || h->y >= w->map.h) {
            fail("hero off the map", i, t);
            continue;
        }
        if (w->hero_at[t] != i + 1)
            fail("hero_at does not point to the hero", i, t);
        if (w->types[t] != OBJ_HERO)
            fail("types[] is not OBJ_HERO under a hero", i, t);
        if (!PASS_DIRS(w->pass[t]))
            fail("hero on an impassable tile", i, t);
        if (w->pass[t] & PF_WATER)
            fail("hero on water", i, t);
        max = world_max_move_points(w, h);
        if (h->move_points > max + 2000)
            fail("move points wrapped (negative)", i, (int)h->move_points);
        if (army_is_empty(&h->st.army))
            fail("hero without an army", i, t);
        for (j = i + 1; j < w->nheroes; j++)
            if (!w->heroes[j].gone && w->heroes[j].x == h->x && w->heroes[j].y == h->y)
                fail("two heroes on one tile", i, j);
    }
    for (t = 0; t < n; t++)
        if (w->hero_at[t] && (w->hero_at[t] > w->nheroes || w->heroes[w->hero_at[t] - 1].gone ||
                              world_index(w, w->heroes[w->hero_at[t] - 1].x, w->heroes[w->hero_at[t] - 1].y) != t))
            fail("stale hero_at entry", t, w->hero_at[t]);
    for (i = 0; i < 6; i++) {
        int r;
        if (!w->kingdoms[i].playing)
            continue;
        for (r = 0; r < RS_COUNT; r++)
            if (w->kingdoms[i].res[r] < 0)
                fail("negative funds", i, r);
    }
}

static void print_kingdom(const World *w, int c, const AiTurnStats *s, unsigned long us)
{
    const Kingdom *k = &w->kingdoms[c];
    int i, nh = 0, ncs = 0;
    for (i = 0; i < w->nheroes; i++)
        nh += w->heroes[i].color == c;
    for (i = 0; i < w->ncastles; i++)
        ncs += w->castles[i].color == c;
    printf("  %-6s %2d heroes %2d castles  gold %6ld wood %3ld ore %3ld merc %2ld sulf %2ld crys %2ld gems %2ld | %3u steps %2u visits %2u/%u battles "
           "%u built %4u bought %u hired %u lost | %4lu.%02lu ms (%u searches, %lu tiles)\n",
           colour_names[c], nh, ncs, (long)k->res[RS_GOLD], (long)k->res[RS_WOOD], (long)k->res[RS_ORE], (long)k->res[RS_MERCURY],
           (long)k->res[RS_SULFUR], (long)k->res[RS_CRYSTAL], (long)k->res[RS_GEMS], s->steps, s->visits, s->battles_won, s->battles, s->built,
           s->recruited, s->hired, s->lost, us / 1000, us % 1000 / 10, s->searches, s->expanded);
    if (quiet)
        return;
    for (i = 0; i < w->nheroes; i++) {
        const Hero *h = &w->heroes[i];
        if (h->color != c)
            continue;
        printf("    %-12s (%2d,%2d) mp %4lu/%4lu lvl %2u str %7lu  army", h->name, h->x, h->y, (unsigned long)h->move_points,
               (unsigned long)world_max_move_points(w, h), h->st.level, (unsigned long)army_strength(&h->st.army));
        {
            int s2;
            for (s2 = 0; s2 < ARMY_SLOTS; s2++)
                if (troop_is_valid(&h->st.army.t[s2]))
                    printf(" %u:%u", h->st.army.t[s2].monster, h->st.army.t[s2].count);
        }
        printf("\n");
    }
    for (i = 0; i < w->ncastles; i++) {
        const Castle *cs = &w->castles[i];
        if (cs->color != c)
            continue;
        printf("    castle %-12s (%2d,%2d) %s buildings %08lx garrison %lu\n", cs->name, cs->x, cs->y, castle_is_castle(cs) ? "castle" : "town  ",
               (unsigned long)cs->buildings, (unsigned long)army_strength(&cs->army));
    }
}

static int run(const char *path, uint32_t seed, unsigned days, unsigned cap_days)
{
    size_t len;
    uint8_t *d = read_map(path, &len);
    World *w = malloc(sizeof *w);
    Fog fog;
    AiHooks hk;
    unsigned day;
    int c;
    unsigned long total_us = 0, worst_us = 0;
    unsigned long turns = 0, total_searches = 0, total_tiles = 0, total_reached = 0;
    AiTurnStats sum;
    clock_t t0;

    if (!d || !w || world_load(w, d, len, is_pol(path), seed) != 0) {
        fprintf(stderr, "%s: cannot load\n", path);
        free(d);
        free(w);
        return 1;
    }
    for (c = 0; c < 6; c++)
        if (w->kingdoms[c].playing)
            w->kingdoms[c].control = CONTROL_AI;
    if (fog_init(&fog, w->map.w, w->map.h, w->human) != 0) {
        fprintf(stderr, "out of memory\n");
        return 1;
    }
    fog_game_start(&fog, w);
    memset(&hk, 0, sizeof hk);
    memset(&sum, 0, sizeof sum);
    hk.fog = &fog;
    hk.log = log_line;
    hk.search_days = (uint8_t)cap_days;
    if (engine)
        hk.battle = engine_hook;
    printf("== %s: %dx%d, %d heroes, %d castles, seed %lu\n", path, w->map.w, w->map.h, w->nheroes, w->ncastles, (unsigned long)seed);
    for (day = 1; day <= days; day++) {
        log_day = day;
        if (!quiet)
            printf(" day %u (week %u)\n", w->day, date_week_count(w->day));
        for (c = 0; c < 6; c++) {
            AiTurnStats st;
            unsigned long us;
            if (!w->kingdoms[c].playing)
                continue;
            memset(&st, 0, sizeof st);
            hk.stats = &st;
            t0 = clock();
            ai_kingdom_turn(w, (uint8_t)c, &hk);
            us = (unsigned long)(clock() - t0) * (1000000ul / (unsigned long)CLOCKS_PER_SEC);
            total_us += us;
            if (us > worst_us)
                worst_us = us;
            turns++;
            total_searches += st.searches;
            total_tiles += st.expanded;
            total_reached += st.reached;
            sum.danger_searches += st.danger_searches, sum.move_searches += st.move_searches, sum.uncapped_searches += st.uncapped_searches;
            sum.uncapped_tiles += st.uncapped_tiles;
            sum.danger_tiles += st.danger_tiles;
            sum.evaluations += st.evaluations;
            sum.steps += st.steps, sum.visits += st.visits, sum.battles += st.battles, sum.battles_won += st.battles_won;
            sum.built += st.built, sum.recruited += st.recruited, sum.hired += st.hired, sum.lost += st.lost;
            if (!quiet)
                print_kingdom(w, c, &st, us);
            check(w);
        }
        world_new_day(w);
        check(w);
        if (hashes) {
            unsigned long hsh = 0;
            int i;
            for (i = 0; i < w->nheroes; i++)
                if (!w->heroes[i].gone)
                    hsh = (hsh * 31 + (unsigned long)(w->heroes[i].x * 73 + w->heroes[i].y) + w->heroes[i].move_points) & 0xFFFFFFFFul;
            for (c = 0; c < 6; c++)
                hsh = (hsh * 7 + (unsigned long)w->kingdoms[c].res[6]) & 0xFFFFFFFFul;
            printf("H %u %d %lu\n", day, w->nheroes, hsh);
            {
                unsigned long ha = 0, hc = 0;
                int s2;
                for (i = 0; i < w->nheroes; i++)
                    for (s2 = 0; s2 < 5; s2++)
                        ha = (ha * 13 + w->heroes[i].st.army.t[s2].monster * 7 + w->heroes[i].st.army.t[s2].count) & 0xFFFFFFFFul;
                for (i = 0; i < w->ncastles; i++) {
                    for (s2 = 0; s2 < 5; s2++)
                        hc = (hc * 13 + w->castles[i].army.t[s2].monster * 7 + w->castles[i].army.t[s2].count) & 0xFFFFFFFFul;
                    for (s2 = 0; s2 < 6; s2++)
                        hc = (hc * 3 + w->castles[i].dwelling[s2]) & 0xFFFFFFFFul;
                    hc = (hc * 5 + w->castles[i].buildings) & 0xFFFFFFFFul;
                }
                printf("A %u %lu %lu\n", day, ha, hc);
            }
        }
    }
    printf("-- %s: %u days, %lu turns: %u steps, %u visits, %u battles (%u won), %u buildings, %u creatures bought, %u heroes hired, %u lost\n", path,
           days, turns, sum.steps, sum.visits, sum.battles, sum.battles_won, sum.built, sum.recruited, sum.hired, sum.lost);
    printf("   time: %lu ms total, %lu us per turn, worst %lu us; %lu searches (%lu per turn), %lu tiles expanded (%lu per search), %lu reached\n",
           total_us / 1000, turns ? total_us / turns : 0, worst_us, total_searches, turns ? total_searches / turns : 0, total_tiles,
           total_searches ? total_tiles / total_searches : 0, total_reached);
    printf("   searches: %u evaluations, %u enemy reach (%lu tiles), %u before moves, %u uncapped retries (%lu tiles)\n", sum.evaluations, sum.danger_searches,
           sum.danger_tiles, sum.move_searches, sum.uncapped_searches, sum.uncapped_tiles);
    for (c = 0; c < 6; c++)
        if (w->kingdoms[c].playing) {
            int i, nh = 0, ncs = 0;
            for (i = 0; i < w->nheroes; i++)
                nh += w->heroes[i].color == c;
            for (i = 0; i < w->ncastles; i++)
                ncs += w->castles[i].color == c;
            printf("   %-6s %d heroes, %d castles, gold %ld\n", colour_names[c], nh, ncs, (long)w->kingdoms[c].res[RS_GOLD]);
        }
    ai_release();
    fog_free(&fog);
    world_free(w);
    free(w);
    free(d);
    return 0;
}

int main(int argc, char **argv)
{
    uint32_t seed = 12345;
    unsigned days = 28, cap = 0;
    int i, rc = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc)
            seed = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-d") && i + 1 < argc)
            days = (unsigned)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-c") && i + 1 < argc)
            cap = (unsigned)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-v"))
            verbose = 1;
        else if (!strcmp(argv[i], "-L"))
            verbose = 2; /* log lines prefixed "L day" (to compare builds) */
        else if (!strcmp(argv[i], "-q"))
            quiet = 1;
        else if (!strcmp(argv[i], "-b"))
            engine = 1; /* battles by the battle engine (aibattle.c) instead of the stand-in */
        else if (!strcmp(argv[i], "-H"))
            hashes = 1; /* a state hash per day (to compare builds) */
        else
            rc |= run(argv[i], seed, days, cap);
    }
    if (engine)
        printf("sieges: %lu (%lu won by the attacker), %lu other town battles; siege time %lu us average, %lu us worst\n", sieges,
               siege_wins, town_battles, sieges ? siege_us / sieges : 0, siege_worst_us);
    if (fails)
        printf("%lu invariant failures\n", fails);
    return rc || fails ? 1 : 0;
}
