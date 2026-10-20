/* herotest: print the monster table, the hero pool and heroes made by herodata.c (host test).
 *
 *   herotest              monster table, hero pool, a new hero of every race and the
 *                         campaign, max move points for armies of each speed and skill levels
 *   herotest MAP...       ... then every hero / jail info block of each map through
 *                         heropool_pick_mp2 + herostats_from_mp2
 *   herotest -m MAP...    only the map part
 *
 * Build (from the project root):
 *   cc -std=c99 -Wall -Wextra -Isrc/game -Isrc/conv -o build/host/herotest \
 *      src/game/tools/herotest.c src/game/monster.c src/game/army.c src/game/herodata.c \
 *      src/game/rnd.c src/conv/mp2.c src/conv/io.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "army.h"
#include "herodata.h"
#include "io.h"
#include "monster.h"
#include "mp2.h"
#include "objinfo.h"
#include "rnd.h"

static const char *const race_names[] = { "Knight", "Barbarian", "Sorceress", "Warlock", "Wizard",
                                          "Necromancer", "Random" };
static const char *const speed_names[] = { "standing", "crawling", "veryslow", "slow", "average",
                                           "fast", "veryfast", "ultrafast", "blazing", "instant" };
static const char *const skill_names[SK_COUNT] = { "-", "Pathfinding", "Archery", "Logistics", "Scouting",
                                                   "Diplomacy", "Navigation", "Leadership", "Wisdom",
                                                   "Mysticism", "Luck", "Ballistics", "Eagle Eye",
                                                   "Necromancy", "Estates" };
static const char *const res_names[] = { "", "wood", "mercury", "ore", "sulfur", "crystal", "gems" };

static const char *race_name(unsigned r)
{
    return r < 7 ? race_names[r] : "neutral";
}

static void print_monsters(void)
{
    unsigned id;

    printf("== monsters (%u) ==\n", monster_count());
    printf("id  name              race        lv rl att def dmg    hp spd        sh gr cost        upg str100 flags/weak\n");
    for (id = 0; id < monster_count(); id++) {
        const MonsterInfo *m = monster_info(id);
        char cost[32];
        snprintf(cost, sizeof cost, "%u%s%.0u%s%s", m->gold, m->res ? "+" : "", m->res_amount, m->res ? " " : "",
                 res_names[m->res]);
        printf("%2u  %-17s %-11s %u  %u  %2u  %2u  %2u-%-2u %3u %-10s %2u %2u %-11s %2u %6u %08lx/%02x",
               id, m->name, race_name(m->race), m->level, m->rnd_level, m->attack, m->defense, m->dmg_min,
               m->dmg_max, m->hp, speed_names[m->speed], m->shots, m->growth, cost, m->upgrade, m->strength100,
               (unsigned long)m->flags, m->weak);
        if (m->magic_resist)
            printf(" mr%u", m->magic_resist);
        if (m->spell_chance)
            printf(" cast %u%% spell %u", m->spell_chance, m->spell);
        printf("\n");
    }
    printf("mons32: index 0 -> %u, 33 -> %u (%s), 66 -> %u, 70 -> %u, 71 -> %u; id %u -> index %u\n\n",
           monster_from_mons32(0), monster_from_mons32(33), monster_info(monster_from_mons32(33))->name,
           monster_from_mons32(66), monster_from_mons32(70), monster_from_mons32(71), MON_BLACK_DRAGON,
           monster_mons32_index(MON_BLACK_DRAGON));
}

static void print_army(const Army *a)
{
    int i;

    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&a->t[i]))
            printf(" %u %s;", a->t[i].count, monster_info(a->t[i].monster)->plural);
    printf(" (strength x10 %lu)", (unsigned long)army_strength(a));
}

static void print_hero(const HeroStats *s)
{
    int i;

    printf("%2u %-13s %-11s portrait %2u modes %x lvl %2u exp %6lu  A%u D%u P%u K%u (eff %d/%d/%d/%d) sp %u\n",
           s->id, s->name, race_name(s->race), s->portrait, s->modes, s->level, (unsigned long)s->experience,
           s->attack, s->defense, s->power, s->knowledge, herostats_attack(s), herostats_defense(s),
           herostats_power(s), herostats_knowledge(s), s->spell_points);
    printf("   skills:");
    for (i = 0; i < HERO_SEC_SKILLS; i++)
        if (s->sec_skill[i] && s->sec_level[i])
            printf(" %s %u;", skill_names[s->sec_skill[i]], s->sec_level[i]);
    printf("\n   artifacts:");
    for (i = 0; i < HERO_ARTIFACTS; i++)
        if (s->artifacts[i])
            printf(" %u", s->artifacts[i]);
    printf("  spells:");
    for (i = 0; i < 32 * HERO_SPELL_WORDS; i++)
        if (s->spells[i / 32] >> (i % 32) & 1)
            printf(" %d", i);
    if (s->modes & HM_PATROL)
        printf("  patrol %u", s->patrol_radius);
    printf("\n   army:");
    print_army(&s->army);
    printf("\n   move points land %u water %u\n", herostats_max_move_points(s, 0), herostats_max_move_points(s, 1));
}

static void print_pool(void)
{
    unsigned id;

    printf("== hero pool (%u) ==\n", hero_count());
    for (id = 0; id < hero_count(); id++)
        printf("%2u %-14s %-11s%s", id, hero_name(id), race_name(hero_race(id)), id % 4 == 3 ? "\n" : " | ");
    printf("\n\n");
}

static void print_new_heroes(void)
{
    static const unsigned ids[] = { HERO_LORDKILBURN, HERO_THUNDAX, HERO_ASTRA, HERO_ARIE, HERO_MYRA, HERO_ZOM,
                                    HERO_SANDRO, HERO_ROLAND, HERO_SOLMYR, HERO_JARKONAS };
    uint32_t seed = 12345;
    HeroStats s;
    unsigned i;

    printf("== herostats_new ==\n");
    for (i = 0; i < sizeof ids / sizeof ids[0]; i++) {
        herostats_new(&s, ids[i], &seed);
        print_hero(&s);
    }
    printf("\n");
}

static void print_move_points(void)
{
    static const unsigned mons[] = { MON_PEASANT, MON_ORC_CHIEF, MON_GOBLIN, MON_VETERAN_PIKEMAN, MON_WOLF,
                                     MON_CHAMPION };
    uint32_t seed = 1;
    HeroStats s;
    unsigned i, l;

    printf("== max move points (land: slowest troop x Logistics none/basic/advanced/expert) ==\n");
    herostats_new(&s, HERO_LORDKILBURN, &seed);
    memset(s.artifacts, 0, sizeof s.artifacts);
    for (i = 0; i < sizeof mons / sizeof mons[0]; i++) {
        army_clear(&s.army);
        army_add(&s.army, mons[i], 10);
        army_add(&s.army, MON_CHAMPION, 1);
        printf("%-10s", speed_names[army_slowest_speed(&s.army)]);
        for (l = SKL_NONE; l <= SKL_EXPERT; l++) {
            memset(s.sec_level, 0, sizeof s.sec_level);
            if (l)
                herostats_add_skill(&s, SK_LOGISTICS, l);
            printf(" %5u", herostats_max_move_points(&s, 0));
        }
        printf("\n");
    }
    printf("water, Navigation none/basic/advanced/expert:");
    for (l = SKL_NONE; l <= SKL_EXPERT; l++) {
        memset(s.sec_level, 0, sizeof s.sec_level);
        if (l)
            herostats_add_skill(&s, SK_NAVIGATION, l);
        printf(" %5u", herostats_max_move_points(&s, 1));
    }
    memset(s.sec_level, 0, sizeof s.sec_level);
    army_clear(&s.army);
    army_add(&s.army, MON_CHAMPION, 1);
    herostats_add_artifact(&s, ART_NOMAD_BOOTS_MOBILITY);
    herostats_add_artifact(&s, ART_NOMAD_BOOTS_MOBILITY);
    herostats_add_artifact(&s, ART_TRUE_COMPASS_MOBILITY);
    herostats_add_artifact(&s, ART_SAILORS_ASTROLABE_MOBILITY);
    s.visited_stables = 1;
    printf("\nultrafast + 2x Nomad Boots + True Compass + Astrolabe + Stables: land %u, water %u, water + 2 lighthouses %u\n",
           herostats_max_move_points(&s, 0), herostats_max_move_points(&s, 1), herostats_max_move_points_ex(&s, 1, 2));
    army_clear(&s.army);
    printf("empty army: land %u\n", herostats_max_move_points(&s, 0));
    printf("level for exp 0 %u, 999 %u, 1000 %u, 2990599 %u, 2990600 %u; exp for level 40 %lu, 41 %lu\n\n",
           hero_level_for_exp(0), hero_level_for_exp(999), hero_level_for_exp(1000), hero_level_for_exp(2990599),
           hero_level_for_exp(2990600), (unsigned long)hero_exp_for_level(40), (unsigned long)hero_exp_for_level(41));
}

static void print_map(const char *path)
{
    size_t len;
    uint8_t *data = load_file(path, &len);
    uint8_t taken[HERO_COUNT];
    uint32_t seed = 777;
    Map m;
    int i, n;

    if (mp2_load(data, len, &m) != 0) {
        fprintf(stderr, "%s: not a valid map\n", path);
        free(data);
        return;
    }
    free(data);
    memset(taken, 0, sizeof taken);
    /* AllHeroes::Init has no Price of Loyalty heroes for Succession Wars maps */
    if (strlen(path) > 3 && (path[strlen(path) - 2] == 'P' || path[strlen(path) - 2] == 'p'))
        memset(taken + HERO_SOLMYR, HP_TAKEN, HERO_JARKONAS - HERO_SOLMYR + 1);
    printf("== %s ==\n", path);
    n = m.w * m.h;
    for (i = 0; i < n; i++) {
        const MapTile *t = &m.tiles[i];
        const MapPart *p = mp2_main_part(&m, t);
        unsigned q = t->quantity, race, color = 0xFF;
        int jail = t->object_type == OBJ_JAIL, id;
        const uint8_t *b;
        HeroStats s;

        if (t->object_type != OBJ_HERO && !jail)
            continue;
        if (q < 1 || (int)q > m.num_blocks || m.blocks[q - 1].size != HERO_MP2_BLOCK) {
            printf("(%d,%d): no 76-byte info block (quantity %u)\n", i % m.w, i / m.w, q);
            continue;
        }
        b = m.blob + m.blocks[q - 1].offset;
        if (jail) {
            race = hero_mp2_jail_race(b);
        } else {
            if (!p || p->icn_type != ICN_MINIHERO)
                continue;
            color = p->index / 7;
            race = p->index % 7; /* R_RANDOM: the kingdom's race, not known here: knight */
            if (race > R_NECROMANCER)
                race = R_KNIGHT;
        }
        id = heropool_pick_mp2(taken, b, race, &seed);
        if (id < 0) {
            printf("(%d,%d): no free hero\n", i % m.w, i / m.w);
            continue;
        }
        taken[id] |= HP_TAKEN;
        herostats_new(&s, (unsigned)id, &seed);
        herostats_from_mp2(&s, b, race, jail, &seed);
        if (s.modes & HM_CUSTOM)
            taken[s.portrait] |= HP_PORTRAIT_SHOWN;
        printf("(%d,%d) %s colour %u: ", i % m.w, i / m.w, jail ? "jail" : "hero", color);
        print_hero(&s);
    }
    printf("\n");
    mp2_free(&m);
}

int main(int argc, char **argv)
{
    int i = 1;

    if (argc > 1 && strcmp(argv[1], "-m") == 0) {
        i = 2;
    } else {
        print_monsters();
        print_pool();
        print_new_heroes();
        print_move_points();
    }
    for (; i < argc; i++)
        print_map(argv[i]);
    return 0;
}
