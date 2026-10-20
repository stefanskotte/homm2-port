/* castletest: load the castles of an original map and run the castle / kingdom turn rules on
 * them (host test tool).
 *
 *   castletest MAPFILE [difficulty 0..4] [seed]
 *
 * Lists every castle (position, owner, race, town/castle, name, buildings, dwellings with
 * their populations, garrison), then plays 14 days for the kingdom owning the first owned
 * castle: daily income and funds, weekly growth, one build attempt per day from a fixed wish
 * list and recruiting the affordable dwelling-1 monsters on days 8 and 14. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../conv/io.h"
#include "../../conv/mp2.h"
#include "../castle.h"
#include "../kingdom.h"
#include "../monster.h"
#include "../turn.h"

static const char *const race_names[] = { "Knight", "Barbarian", "Sorceress", "Warlock", "Wizard", "Necromancer", "Random" };
static const char *const color_names[] = { "blue", "green", "red", "yellow", "orange", "purple" };
static const char *const res_names[RS_COUNT] = { "wood", "merc", "ore", "sulf", "crys", "gems", "gold" };

static const char *race_name(unsigned r) { return r <= R_RANDOM ? race_names[r] : "none"; }
static const char *color_name(unsigned c) { return c < 6 ? color_names[c] : "neutral"; }

/* Short names of BUILD_* bits 0..19 and DWELLING_* bits 20..31. */
static const char *const bit_names[32] = {
    "thieves", "tavern", "shipyard", "well", "statue", "lturret", "rturret", "market", "wel2", "moat",
    "spec", "castle", "captain", "shrine", "mg1", "mg2", "mg3", "mg4", "mg5", "tent",
    "d1", "d2", "d3", "d4", "d5", "d6", "u2", "u3", "u4", "u5", "u6", "u7"
};

static const char *bit_name(uint32_t b)
{
    int i = 0;
    while (i < 31 && !(b & (1u << i)))
        i++;
    return bit_names[i];
}

static void print_bits(uint32_t b)
{
    int i;
    for (i = 0; i < 32; i++)
        if (b & (1u << i))
            printf(" %s", bit_names[i]);
}

static void print_res(const int32_t r[RS_COUNT])
{
    int i;
    for (i = 0; i < RS_COUNT; i++)
        printf(" %s %ld", res_names[i], (long)r[i]);
}

static const char *const status_names[] = { "unknown", "ALLOW", "not-today", "built", "need-castle", "disabled",
                                            "no-sea", "no-upgrade", "requires", "lack-res" };

static void print_castle(int i, const Castle *c)
{
    unsigned l, s;
    printf("#%-2d (%3d,%3d) %-7s %-11s %-6s %-13s mg%d%s%s%s\n     built:", i, c->x, c->y,
           color_name(c->color), race_name(c->race), castle_is_castle(c) ? "castle" : "town", c->name,
           castle_mage_guild_level(c), castle_has_captain(c) ? " captain" : "",
           castle_may_build_castle(c) ? "" : " no-castle-allowed", (c->flags & CF_SEA) ? " sea" : "");
    print_bits(c->buildings);
    printf("\n     dwellings:");
    for (l = 0; l < CASTLE_DWELLINGS; l++) {
        unsigned m = castle_level_monster(c, l);
        if (m)
            printf(" %s=%lu", monster_info(m)->plural, (unsigned long)c->dwelling[l]);
    }
    printf("\n     %s:", (c->flags & CF_CUSTOM_ARMY) ? "defenders" : "garrison");
    for (s = 0; s < ARMY_SLOTS; s++)
        if (troop_is_valid(&c->army.t[s]))
            printf(" %u %s", (unsigned)c->army.t[s].count, monster_info(c->army.t[s].monster)->plural);
    printf("\n");
}

int main(int argc, char **argv)
{
    static Castle cs[72];
    static const uint32_t wishes[] = {
        BUILD_CASTLE, BUILD_WELL, DWELLING_MONSTER2, BUILD_TAVERN, BUILD_STATUE, DWELLING_MONSTER3,
        BUILD_MAGEGUILD1, BUILD_THIEVESGUILD, DWELLING_MONSTER4, BUILD_MARKETPLACE, DWELLING_UPGRADE2,
        BUILD_WEL2, DWELLING_MONSTER5, BUILD_SPEC, DWELLING_MONSTER6, BUILD_MAGEGUILD2
    };
    Map m;
    size_t len;
    uint8_t *data;
    int n, i, home = -1, difficulty = argc > 2 ? atoi(argv[2]) : DIFF_NORMAL;
    uint32_t seed = argc > 3 ? (uint32_t)strtoul(argv[3], NULL, 0) : 12345u, world_seed = seed;
    unsigned day;
    Kingdom k;
    uint8_t mines[RS_COUNT] = { 0 };
    WeekType wt = { 0, 0 };
    const char *ext;

    if (argc < 2) {
        fprintf(stderr, "usage: castletest MAPFILE [difficulty 0..4] [seed]\n");
        return 1;
    }
    data = load_file(argv[1], &len);
    if (mp2_load(data, len, &m) != 0) {
        fprintf(stderr, "%s: not an MP2 map\n", argv[1]);
        return 1;
    }
    ext = strrchr(argv[1], '.');
    n = castles_load(&m, cs, 72, difficulty, ext && (ext[2] == 'x' || ext[2] == 'X'), &seed);
    /* Random factions: the owner's kingdom race (map info byte 38 + colour) or random. */
    for (i = 0; i < n; i++)
        if (cs[i].flags & CF_PENDING) {
            int kr = cs[i].color < 6 ? m.info[38 + cs[i].color] : R_NONE;
            castle_set_race(&cs[i], castle_random_race(&cs[i], kr, &seed), &seed);
        }
    printf("%s: %d castles, %d info blocks\n", argv[1], n, m.num_blocks);
    for (i = 0; i < n; i++) {
        print_castle(i, &cs[i]);
        if (home < 0 && cs[i].color != C_NONE)
            home = i;
        if (castle_find(cs, n, cs[i].x, cs[i].y) != i)
            printf("     !! footprint lookup of the centre finds castle %d\n", castle_find(cs, n, cs[i].x, cs[i].y));
    }
    if (home < 0) {
        printf("no owned castle\n");
        return 0;
    }

    kingdom_init(&k, cs[home].color, cs[home].race, CONTROL_HUMAN);
    kingdom_start_resources(&k, difficulty, 0);
    printf("\nkingdom %s (%s), difficulty %d, start:", color_name(k.color), race_name(k.race), difficulty);
    print_res(k.res);
    printf("\n");
    {
        int32_t inc[RS_COUNT];
        uint8_t one[RS_COUNT] = { 1, 1, 1, 1, 1, 1, 1 };
        Kingdom ai = k;
        kingdom_income(&k, cs, n, one, 0, inc);
        printf("income with one mine of each kind:");
        print_res(inc);
        for (i = DIFF_EASY; i <= DIFF_IMPOSSIBLE; i++) {
            kingdom_start_resources(&ai, i, 1);
            kingdom_income(&ai, cs, n, one, 0, inc);
            printf("\n  as AI difficulty %d:", i);
            print_res(inc);
        }
        printf("\n");
    }

    for (day = 1; day <= 14; day++) {
        int32_t inc[RS_COUNT], cost[RS_COUNT];
        unsigned w;
        Castle *c = &cs[home];

        if (date_begin_week(day)) {
            week_pick(&wt, world_seed, date_week_count(day));
            printf("-- week %u (month %u, week %u of month): type %u monster %s\n", date_week_count(day),
                   date_month(day), date_week_of_month(day), wt.name, wt.monster ? monster_info(wt.monster)->name : "-");
            for (i = 0; i < n; i++)
                castle_new_week(&cs[i], day, &wt, &seed);
        }
        for (i = 0; i < n; i++)
            castle_new_day(&cs[i]);
        kingdom_income(&k, cs, n, mines, 0, inc);
        kingdom_new_day(&k, inc, day);
        printf("day %2u (dow %u): income %ld gold, funds:", day, date_day_of_week(day), (long)inc[RS_GOLD]);
        print_res(k.res);
        printf("\n");
        for (w = 0; w < sizeof wishes / sizeof wishes[0]; w++) {
            int st = castle_can_build(c, &k, wishes[w]);
            if (st == BS_ALREADY_BUILT)
                continue;
            building_cost(wishes[w], c->race, cost);
            printf("   build %-8s:", bit_name(wishes[w]));
            print_res(cost);
            printf(" -> %s", status_names[st]);
            if (st == BS_ALLOW_BUILD) {
                castle_build(c, &k, wishes[w]);
                printf(", built\n");
                break;
            }
            printf("\n");
            if (st == BS_LACK_RESOURCES)
                break;
        }
        if (day == 8 || day == 14) {
            uint32_t lim = castle_recruit_limit(c, &k, 0), got;
            unsigned mon = castle_recruit_cost(c, 0, lim, cost);
            got = castle_recruit(c, &k, 0, lim, NULL);
            printf("   recruit %lu %s for", (unsigned long)got, mon ? monster_info(mon)->plural : "-");
            print_res(cost);
            printf("\n");
        }
    }
    printf("\nafter 14 days:\n");
    print_castle(home, &cs[home]);
    mp2_free(&m);
    free(data);
    return 0;
}
