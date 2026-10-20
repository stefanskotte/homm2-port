#include "army.h"

#include <string.h>

#include "monster.h"
#include "rnd.h"

int troop_is_valid(const Troop *t)
{
    return monster_is_valid(t->monster) && t->count != 0;
}

void army_clear(Army *a)
{
    memset(a, 0, sizeof *a);
}

int army_is_empty(const Army *a)
{
    return army_troop_count(a) == 0;
}

unsigned army_troop_count(const Army *a)
{
    unsigned i, n = 0;

    for (i = 0; i < ARMY_SLOTS; i++)
        n += troop_is_valid(&a->t[i]);
    return n;
}

int army_slowest(const Army *a)
{
    int i, best = -1;

    /* Troops::getBestMatchToCondition: the first valid troop, replaced only by a strictly
     * slower one. */
    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&a->t[i])
            && (best < 0 || monster_info(a->t[i].monster)->speed < monster_info(a->t[best].monster)->speed))
            best = i;
    return best;
}

unsigned army_slowest_speed(const Army *a)
{
    int i = army_slowest(a);

    return i < 0 ? SPD_STANDING : monster_info(a->t[i].monster)->speed;
}

int army_add(Army *a, unsigned monster, unsigned count)
{
    int i, slot = -1;

    if (!monster_is_valid(monster) || count == 0)
        return 0;
    for (i = 0; i < ARMY_SLOTS && slot < 0; i++)
        if (troop_is_valid(&a->t[i]) && a->t[i].monster == monster)
            slot = i;
    for (i = 0; i < ARMY_SLOTS && slot < 0; i++)
        if (!troop_is_valid(&a->t[i]))
            slot = i;
    if (slot < 0)
        return 0;
    if (troop_is_valid(&a->t[slot])) {
        count += a->t[slot].count;
    } else {
        a->t[slot].monster = (uint8_t)monster;
    }
    a->t[slot].count = (uint16_t)(count > 0xFFFF ? 0xFFFF : count);
    return 1;
}

uint32_t army_strength_bonus(const Army *a, unsigned attack, unsigned defense)
{
    uint32_t sum = 0;
    int i;

    for (i = 0; i < ARMY_SLOTS; i++) {
        const Troop *t = &a->t[i];
        const MonsterInfo *m = monster_info(t->monster);
        uint32_t s100, s10;

        if (!troop_is_valid(t))
            continue;
        s100 = monster_strength100(t->monster, m->attack + attack, m->defense + defense);
        /* count * s100 / 10 without overflowing 32 bits for any count */
        s10 = s100 * (t->count / 10u) + s100 * (t->count % 10u) / 10u;
        sum = sum + s10 < sum ? UINT32_MAX : sum + s10;
    }
    return sum;
}

uint32_t army_strength(const Army *a)
{
    return army_strength_bonus(a, 0, 0);
}

void army_hero_default(Army *a, unsigned race, uint32_t *seed)
{
    unsigned m1 = monster_of_race(race, 1), m2 = monster_of_race(race, 2), lo, hi;

    army_clear(a);
    if (m1 == MON_UNKNOWN)
        return;
    /* getNumberOfMonstersInStartingArmy */
    switch (m1) {
    case MON_PEASANT: lo = 30; hi = 50; break;
    case MON_GOBLIN: lo = 15; hi = 25; break;
    case MON_SPRITE: lo = 10; hi = 20; break;
    default: lo = 6; hi = 10; break;
    }
    army_add(a, m1, rnd_range(seed, lo, hi));
    if (rnd_range(seed, 1, 10) == 1)
        return;
    if (m2 == MON_ARCHER || m2 == MON_ORC) {
        lo = 3;
        hi = 5;
    } else {
        lo = 2;
        hi = 4;
    }
    army_add(a, m2, rnd_range(seed, lo, hi));
}

void army_hero_minimal(Army *a, unsigned race)
{
    army_clear(a);
    army_add(a, monster_of_race(race, 1), 1);
}
