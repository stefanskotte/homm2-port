/* heroinfotest: the hero screen's rules (src/game/heroinfo.c) on original maps (host test tool).
 *
 *   heroinfotest [-s seed] [-v] MAPFILE...
 *
 * For each map, for every hero on it:
 *  - level-ups, 30 levels one at a time: from the same stats and seed, autoselect and
 *    world_hero_add_experience with a level-up hook taking the first offer, the second, or the
 *    coin toss's pick must draw the same random numbers (the seed after the level is the
 *    same), give the same level and primary skills, and the toss's pick exactly autoselect's
 *    stats. The offers must be distinct, valid and learnable.
 *  - morale and luck: hero_morale_mods / hero_luck_mods equal the battle's (battle_init of a
 *    fight against one peasant, for heroes outside castles), and the modifier text is there
 *    when the value is not 0.
 *  - troops: army_redistribute_simple / army_split_limits / army_redistribute and
 *    army_move_troops keep the total of each monster, never leave a hero's army empty and never
 *    make a slot of count 0 that still names a monster.
 *  - texts: every secondary skill at every level, every primary skill and artifact give a
 *    non-empty description without "%{".
 * Prints a line per map and "FAIL ..." for each failed check; exit status 1 if any failed.
 *
 * Build (from the project root):
 *   cc -std=c99 -Wall -Wextra -O2 -Isrc/game -o build/host/heroinfotest src/game/tools/heroinfotest.c \
 *      src/game/ *.c src/conv/mp2.c src/conv/io.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fight.h"
#include "heroinfo.h"
#include "../../conv/io.h"
#include "kingdom.h"
#include "monster.h"
#include "rnd.h"
#include "world.h"

static World world;
static int fails, verbose;

#define CHECK(c, ...)                                                                                                            \
    do {                                                                                                                         \
        if (!(c)) {                                                                                                              \
            fails++;                                                                                                             \
            printf("FAIL ");                                                                                                     \
            printf(__VA_ARGS__);                                                                                                 \
            printf("\n");                                                                                                        \
        }                                                                                                                        \
    } while (0)

static int is_pol(const char *path)
{
    size_t n = strlen(path);
    return n > 3 && (path[n - 2] == 'x' || path[n - 2] == 'X');
}

/* --- level-ups --- */

static int pick;          /* 0 first offer, 1 second, 2 the coin toss (whatever autoselect took) */
static unsigned offers, calls, toss_pick;
static HeroStats before_choice; /* the stats as the hook saw them */

static unsigned hook(void *user, const World *w, int hero, unsigned primary, unsigned sec1, unsigned sec2)
{
    (void)user;
    calls++;
    before_choice = w->heroes[hero].st;
    CHECK(primary >= PS_ATTACK && primary <= PS_KNOWLEDGE, "level-up primary %u", primary);
    CHECK(sec1 == SK_NONE || (sec1 < SK_COUNT && herostats_skill_level(&w->heroes[hero].st, sec1) < SKL_EXPERT),
          "offer 1 %u not learnable", sec1);
    CHECK(sec2 == SK_NONE || (sec2 < SK_COUNT && sec2 != sec1 && herostats_skill_level(&w->heroes[hero].st, sec2) < SKL_EXPERT),
          "offer 2 %u not learnable / same as %u", sec2, sec1);
    CHECK(!(sec1 == SK_NONE && sec2 != SK_NONE), "second offer without a first");
    if (sec1 != SK_NONE)
        offers++;
    if (pick == 2)
        return toss_pick;
    return pick == 1 && sec2 != SK_NONE ? sec2 : sec1;
}

static void test_levels(int i)
{
    Hero *h = &world.heroes[i];
    HeroStats st0 = h->st, t;
    uint32_t seed0 = world.seed, seed;
    uint8_t color = h->color, human = world.human, control = h->color < 6 ? world.kingdoms[h->color].control : 0;
    int k;
    if (h->color >= 6)
        h->color = 0;
    world.human = h->color;
    world.kingdoms[h->color].control = CONTROL_HUMAN;
    world_set_level_up_hook(hook, NULL);
    /* level by level: autoselect, then the hook's three ways from the same stats and seed */
    t = st0, seed = seed0;
    for (k = 0; k < 30; k++) {
        HeroStats u = t;
        uint32_t s_auto = seed, need = hero_exp_for_level(hero_level_for_exp(t.experience)) - t.experience;
        unsigned j;
        herostats_add_experience(&u, need, &s_auto);
        toss_pick = SK_NONE;
        for (j = 0; j < HERO_SEC_SKILLS; j++)
            if (u.sec_skill[j] != SK_NONE && herostats_skill_level(&u, u.sec_skill[j]) != herostats_skill_level(&t, u.sec_skill[j]))
                toss_pick = u.sec_skill[j];
        for (pick = 0; pick < 3; pick++) {
            h->st = t, world.seed = seed, calls = 0;
            world_hero_add_experience(&world, i, need);
            CHECK(world.seed == s_auto, "hero %s level %u pick %d: the seed differs from autoselect", h->name, (unsigned)u.level, pick);
            CHECK(calls == 1, "hero %s: %u hook calls for a level", h->name, calls);
            CHECK(h->st.level == u.level && h->st.attack + h->st.defense + h->st.power + h->st.knowledge ==
                  u.attack + u.defense + u.power + u.knowledge, "hero %s pick %d: level or primary skills differ", h->name, pick);
            if (pick == 2)
                CHECK(!memcmp(&h->st, &u, sizeof u), "hero %s level %u: the toss's pick through the hook differs from autoselect",
                      h->name, (unsigned)u.level);
        }
        t = u, seed = s_auto;
    }
    world_set_level_up_hook(NULL, NULL);
    h->st = st0, world.seed = seed0, h->color = color, world.human = human;
    if (color < 6)
        world.kingdoms[color].control = control;
    (void)before_choice;
}

/* --- morale and luck against the battle's --- */

static void test_morale(int i)
{
    static BattleSetup s;
    static Battle b;
    static BattleEvents ev;
    static char mods[600];
    ActBattle ab;
    uint32_t seed = world.seed;
    int m, l;
    if (hero_in_castle(&world, i) >= 0 || army_is_empty(&world.heroes[i].st.army))
        return;
    memset(&ab, 0, sizeof ab);
    army_clear(&ab.army);
    army_add(&ab.army, MON_PEASANT, 1);
    ab.tile = world_index(&world, world.heroes[i].x, world.heroes[i].y);
    ab.castle = -1;
    ab.enemy_hero = -1;
    fight_setup(&world, i, &ab, &s);
    if (battle_init(&b, &s, &seed, &ev) != BATTLE_OK)
        return;
    m = hero_morale_mods(&world, i, mods, sizeof mods);
    CHECK(m == b.f[0].morale, "hero %s: morale %d, the battle's %d (%s)", world.heroes[i].name, m, b.f[0].morale, mods);
    CHECK(strlen(mods) > 0 || m == 0, "hero %s: morale %d without modifiers", world.heroes[i].name, m);
    l = hero_luck_mods(&world, i, mods, sizeof mods);
    CHECK(l == b.f[0].luck, "hero %s: luck %d, the battle's %d (%s)", world.heroes[i].name, l, b.f[0].luck, mods);
    CHECK(strlen(mods) > 0 || l == 0, "hero %s: luck %d without modifiers", world.heroes[i].name, l);
    if (verbose)
        printf("  %-12s morale %d luck %d\n", world.heroes[i].name, m, l);
}

/* --- troops --- */

static void totals(const Army *a, const Army *b, unsigned long *t)
{
    int k;
    memset(t, 0, MON_COUNT * sizeof *t);
    for (k = 0; k < ARMY_SLOTS; k++) {
        if (troop_is_valid(&a->t[k]))
            t[a->t[k].monster] += a->t[k].count;
        if (b && troop_is_valid(&b->t[k]))
            t[b->t[k].monster] += b->t[k].count;
    }
}

static int sane(const Army *a)
{
    int k;
    for (k = 0; k < ARMY_SLOTS; k++)
        if ((a->t[k].count == 0) != (a->t[k].monster == MON_UNKNOWN) && monster_is_valid(a->t[k].monster))
            return 0;
    return 1;
}

static void test_troops(uint32_t *seed)
{
    static unsigned long t0[MON_COUNT], t1[MON_COUNT];
    int n;
    for (n = 0; n < 3000; n++) {
        Army a, b;
        int k, fs, ts, same_army = (int)rnd_range(seed, 0, 1), hero = (int)rnd_range(seed, 0, 1);
        Army *to;
        army_clear(&a);
        army_clear(&b);
        for (k = 0; k < ARMY_SLOTS; k++) {
            if (rnd_range(seed, 0, 2))
                a.t[k].monster = (uint8_t)rnd_range(seed, 1, 3), a.t[k].count = (uint16_t)rnd_range(seed, 1, 12);
            if (rnd_range(seed, 0, 2))
                b.t[k].monster = (uint8_t)rnd_range(seed, 1, 3), b.t[k].count = (uint16_t)rnd_range(seed, 1, 12);
        }
        if (army_is_empty(&a))
            a.t[0].monster = 1, a.t[0].count = 5;
        to = same_army ? &a : &b;
        totals(&a, &b, t0);
        fs = (int)rnd_range(seed, 0, 4);
        ts = (int)rnd_range(seed, 0, 4);
        if (!troop_is_valid(&a.t[fs]) || (to == &a && ts == fs) || (troop_is_valid(&to->t[ts]) && to->t[ts].monster != a.t[fs].monster))
            continue;
        if (!army_redistribute_simple(&a, fs, to, ts, hero)) {
            SplitLimits l;
            army_split_limits(&a, fs, to, ts, hero, &l);
            CHECK(l.min <= l.count && l.count <= l.max && l.free_slots >= 1, "split limits %u..%u (%u), %d slots", l.min, l.max, l.count,
                  l.free_slots);
            if (rnd_range(seed, 0, 1) && l.free_slots >= 2)
                army_redistribute(&a, fs, to, ts, 0, (int)rnd_range(seed, 2, (uint32_t)(l.free_slots < 6 ? l.free_slots : 6)), 1);
            else
                army_redistribute(&a, fs, to, ts, (unsigned)rnd_range(seed, l.min, l.max), 2, 0);
        }
        totals(&a, &b, t1);
        CHECK(!memcmp(t0, t1, sizeof t0), "redistribute changed the totals");
        CHECK(sane(&a) && sane(&b), "redistribute left a monster with count 0");
        CHECK(!hero || same_army || !army_is_empty(&a), "redistribute emptied a hero's army");
        /* move everything over */
        totals(&a, &b, t0);
        army_move_troops(&b, &a, rnd_range(seed, 0, 1) ? 0 : (unsigned)rnd_range(seed, 1, 3), hero);
        totals(&a, &b, t1);
        CHECK(!memcmp(t0, t1, sizeof t0), "move_troops changed the totals");
        CHECK(sane(&a) && sane(&b), "move_troops left a monster with count 0");
        CHECK(!hero || !army_is_empty(&a), "move_troops emptied a hero's army");
    }
}

/* --- texts --- */

static void test_texts(void)
{
    static char t[1000];
    unsigned s, l;
    for (s = SK_PATHFINDING; s < SK_COUNT; s++)
        for (l = SKL_BASIC; l <= SKL_EXPERT; l++) {
            skill_description(s, l, t, sizeof t);
            CHECK(t[0] && !strstr(t, "%{") && strcmp(t, "unknown"), "skill %u level %u: '%s'", s, l, t);
        }
    for (s = PS_ATTACK; s <= PS_KNOWLEDGE; s++) {
        primary_description(&world.heroes[0].st, s, t, sizeof t);
        CHECK(t[0] && !strstr(t, "%{"), "primary %u: '%s'", s, t);
    }
    for (s = 1; s < ART_COUNT; s++)
        if (artifact_is_valid(s)) {
            artifact_description(s, t, sizeof t);
            CHECK(t[0] && !strstr(t, "%{"), "artifact %u: '%s'", s, t);
        }
    for (s = 1; s < MON_RANDOM_MONSTER; s++)
        monster_properties(s, t, sizeof t);
}

int main(int argc, char **argv)
{
    uint32_t seed = 12345;
    int a = 1;
    while (a < argc && argv[a][0] == '-') {
        if (!strcmp(argv[a], "-s") && a + 1 < argc)
            seed = (uint32_t)strtoul(argv[++a], NULL, 10);
        else if (!strcmp(argv[a], "-v"))
            verbose = 1;
        a++;
    }
    for (; a < argc; a++) {
        size_t len;
        uint8_t *d = load_file(argv[a], &len);
        int i, f0 = fails;
        uint32_t ts = seed;
        if (!d || world_load(&world, d, len, is_pol(argv[a]), seed) != 0) {
            printf("%s: cannot load\n", argv[a]);
            free(d);
            fails++;
            continue;
        }
        free(d);
        offers = 0;
        for (i = 0; i < world.nheroes; i++) {
            test_levels(i);
            test_morale(i);
        }
        test_troops(&ts);
        test_texts();
        printf("%s: %d heroes, %u level-up offers, %d failures\n", argv[a], world.nheroes, offers, fails - f0);
        world_free(&world);
    }
    return fails ? 1 : 0;
}
