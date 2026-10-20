#include "turn.h"

#include <string.h>

#include "monster.h"
#include "rnd.h"

/* Rand::combineSeedWithValueHash (boost::hash_combine; std::hash of an integer is the value). */
static uint32_t combine(uint32_t seed, uint32_t v)
{
    return seed ^ (v + 0x9e3779b9u + (seed << 6) + (seed >> 2));
}

/* Rand::GetWithSeed(from, to, seed). */
static unsigned with_seed(uint32_t seed, uint32_t salt, unsigned from, unsigned to)
{
    uint32_t s = combine(seed, salt);
    return rnd_range(&s, from, to);
}

void week_pick(WeekType *wt, uint32_t world_seed, unsigned week)
{
    static const uint8_t month_monsters[12] = {
        MON_PEASANT, MON_WOLF, MON_OGRE, MON_TROLL, MON_DWARF, MON_DRUID, MON_UNICORN, MON_CENTAUR,
        MON_GARGOYLE, MON_ROC, MON_VAMPIRE, MON_LICH
    };
    uint32_t seed = combine(world_seed, week); /* World::GetWeekSeed */

    wt->monster = MON_UNKNOWN;
    if (week % 4 == 1) { /* MonthRand */
        unsigned t = with_seed(seed, 9536582, 0, 9);
        if (t < 5)
            wt->name = (uint8_t)with_seed(seed, 5544783, WEEK_ANT, WEEK_BEETLE);
        else if (t < 9) {
            wt->name = WEEK_MONSTERS;
            wt->monster = month_monsters[with_seed(seed, 1130906, 1, 12) - 1];
        } else
            wt->name = WEEK_PLAGUE;
    } else { /* WeekRand */
        if (with_seed(seed, 367245, 0, 3) < 3)
            wt->name = (uint8_t)with_seed(seed, 1946256, WEEK_SQUIRREL, WEEK_CONDOR);
        else {
            wt->name = WEEK_MONSTERS;
            wt->monster = (uint8_t)with_seed(seed, 886473, MON_PEASANT, MON_BONE_DRAGON);
        }
    }
}

void castle_new_day(Castle *c) { c->flags |= CF_BUILD_TODAY; }

#define GROWN_WELL 2      /* GameStatic::GetCastleGrownWell */
#define GROWN_WEL2 8      /* GetCastleGrownWel2 */
#define GROWN_WEEK_OF 5   /* GetCastleGrownWeekOf */
#define GROWN_MONTH_OF 100 /* GetCastleGrownMonthOf, percent */

/* _isExactBuildingBuilt for a dwelling: built, and not upgraded beyond it. */
static int exact_dwelling(const Castle *c, uint32_t d)
{
    return (c->buildings & d) && castle_actual_dwelling(c, d) == d;
}

/* The dwelling level whose exact building produces monster m, -1 if none (allDwellings order:
 * MONSTER1..6, then UPGRADE2..7; the first match counts). */
static int week_monster_level(const Castle *c, unsigned m)
{
    static const uint32_t all[12] = {
        DWELLING_MONSTER1, DWELLING_MONSTER2, DWELLING_MONSTER3, DWELLING_MONSTER4, DWELLING_MONSTER5,
        DWELLING_MONSTER6, DWELLING_UPGRADE2, DWELLING_UPGRADE3, DWELLING_UPGRADE4, DWELLING_UPGRADE5,
        DWELLING_UPGRADE6, DWELLING_UPGRADE7
    };
    int i;
    for (i = 0; i < 12; i++) {
        unsigned dm;
        if (!exact_dwelling(c, all[i]))
            continue;
        dm = dwelling_monster(c->race, all[i]);
        if (monster_is_valid(dm) && dm == m)
            return castle_dwelling_level(all[i]);
    }
    return -1;
}

void castle_new_week(Castle *c, unsigned day, const WeekType *wt, uint32_t *seed)
{
    int neutral = c->color == C_NONE, begin_month = date_begin_month(day);
    int plague = wt && wt->name == WEEK_PLAGUE, monsters = wt && wt->name == WEEK_MONSTERS;
    unsigned i;

    if (date_week_count(day) < 2)
        return;
    if (!plague) {
        for (i = 0; i < CASTLE_DWELLINGS; i++) {
            uint32_t growth;
            unsigned m = castle_level_monster(c, i);
            if (!m)
                continue; /* not built */
            growth = monster_info(m)->growth;
            if (c->buildings & BUILD_WELL)
                growth += GROWN_WELL;
            if (i == 0 && (c->buildings & BUILD_WEL2))
                growth += GROWN_WEL2;
            if (neutral)
                growth /= 2;
            c->dwelling[i] += growth;
        }
        if (monsters && !begin_month) {
            int lvl = week_monster_level(c, wt->monster);
            if (lvl >= 0)
                c->dwelling[lvl] += GROWN_WEEK_OF;
        }
        if (neutral) {
            castle_join_rnd_army(c, day, seed);
            if (castle_is_castle(c) || rnd_range(seed, 1, 100) <= 40)
                castle_join_rnd_army(c, day, seed);
        }
    }
    if (begin_month) {
        if (plague) {
            for (i = 0; i < CASTLE_DWELLINGS; i++)
                c->dwelling[i] /= 2;
        } else if (monsters) {
            int lvl = week_monster_level(c, wt->monster);
            if (lvl >= 0)
                c->dwelling[lvl] += c->dwelling[lvl] * GROWN_MONTH_OF / 100;
        }
    }
}

void kingdom_new_day(Kingdom *k, const int32_t income[RS_COUNT], unsigned day)
{
    if (day > 1)
        kingdom_add(k, income);
}

int kingdom_lost_town_tick(Kingdom *k, unsigned day, int ncastles_owned)
{
    if (!k->playing)
        return 0;
    if (ncastles_owned > 0)
        k->lost_town_days = KINGDOM_LOST_TOWN_DAYS + 1;
    else if (day > 1 && k->lost_town_days > 0)
        k->lost_town_days--;
    return k->lost_town_days == 0;
}

unsigned castle_recruit_cost(const Castle *c, unsigned level, uint32_t count, int32_t out[RS_COUNT])
{
    unsigned m = castle_level_monster(c, level);
    const MonsterInfo *mi = monster_info(m);

    memset(out, 0, RS_COUNT * sizeof out[0]);
    if (!m)
        return MON_UNKNOWN;
    out[RS_GOLD] = (int32_t)(mi->gold * count);
    if (mi->res != RES_NONE)
        out[mi->res - 1] = (int32_t)(mi->res_amount * count); /* RES_WOOD.. = RS_WOOD + 1.. */
    return m;
}

uint32_t castle_recruit_limit(const Castle *c, const Kingdom *k, unsigned level)
{
    int32_t cost[RS_COUNT], n;
    if (!castle_recruit_cost(c, level, 1, cost))
        return 0;
    n = funds_quotient(k->res, cost);
    if (n < 0)
        n = 0;
    return (uint32_t)n < c->dwelling[level] ? (uint32_t)n : c->dwelling[level];
}

uint32_t castle_recruit(Castle *c, Kingdom *k, unsigned level, uint32_t count, Army *army)
{
    int32_t cost[RS_COUNT];
    unsigned m;

    if (level >= CASTLE_DWELLINGS)
        return 0;
    if (count > c->dwelling[level])
        count = c->dwelling[level];
    if (!count)
        return 0;
    m = castle_recruit_cost(c, level, count, cost);
    if (!m || !kingdom_can_pay(k, cost))
        return 0;
    if (!army_add(army ? army : &c->army, m, count))
        return 0;
    kingdom_pay(k, cost);
    c->dwelling[level] -= count;
    return count;
}

int castle_can_build(const Castle *c, const Kingdom *k, uint32_t building)
{
    return castle_check_build(c, k->res, building);
}

int castle_build(Castle *c, Kingdom *k, uint32_t b)
{
    int32_t cost[RS_COUNT];
    int lvl;

    if (castle_can_build(c, k, b) != BS_ALLOW_BUILD)
        return 0;
    building_cost(b, c->race, cost);
    kingdom_pay(k, cost);
    c->buildings |= b;
    if (b == BUILD_CASTLE)
        c->buildings &= ~BUILD_TENT;
    lvl = castle_dwelling_level(b);
    if (lvl >= 0 && (b & DWELLING_MONSTERS))
        c->dwelling[lvl] = monster_info(dwelling_monster(c->race, b))->growth;
    c->flags &= ~CF_BUILD_TODAY;
    return 1;
}
