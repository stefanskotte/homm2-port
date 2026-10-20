/* Armies: five troop slots of (monster, count), ported from fheroes2 (GPL-2.0-or-later)
 * army/army.cpp Troops / Army and army/army_troop.cpp Troop.
 *
 * A slot is in use when it holds a real monster (monster_is_valid) and a non-zero count
 * (Troop::isValid); anything else counts as empty. */
#ifndef H2_ARMY_H
#define H2_ARMY_H

#include <stdint.h>

#define ARMY_SLOTS 5

typedef struct {
    uint8_t monster; /* MON_* */
    uint16_t count;
} Troop;

typedef struct {
    Troop t[ARMY_SLOTS];
} Army;

int troop_is_valid(const Troop *t);

void army_clear(Army *a);                /* Troops::Clean */
int army_is_empty(const Army *a);        /* !Troops::isValid */
unsigned army_troop_count(const Army *a); /* Troops::GetOccupiedSlotCount */

/* Troops::GetSlowestTroop: the slot of the first slowest troop, -1 if the army is empty. */
int army_slowest(const Army *a);
/* Its speed (SPD_*), SPD_STANDING for an empty army. */
unsigned army_slowest_speed(const Army *a);

/* Troops::JoinTroop(monster, count, false): add to the slot of the same monster, else to the
 * first empty slot. 0 if the monster is not real, count is 0 or there is no room. Counts
 * saturate at 65535. */
int army_add(Army *a, unsigned monster, unsigned count);

/* Troops::GetStrength (army without commander) times 10, truncated: the sum over troops of
 * count * Monster::GetMonsterStrength(). Saturates at UINT32_MAX. */
uint32_t army_strength(const Army *a);
/* The same with a hero's attack and defense added to every troop's own (Troop::
 * GetStrengthWithBonus), the first part of Army::GetStrength. Morale, luck, archery and the
 * hero's spell value that Army::GetStrength also applies are not included (TODO). */
uint32_t army_strength_bonus(const Army *a, unsigned attack, unsigned defense);

/* Army::Reset(true) for a hero of a race (R_KNIGHT..R_NECROMANCER): a stack of the race's
 * level 1 monster and, with 90% probability, one of its level 2 monster, counts drawn from
 * getNumberOfMonstersInStartingArmy (army.cpp). Other races leave the army empty. */
void army_hero_default(Army *a, unsigned race, uint32_t *seed);
/* Army::Reset(false): a single level 1 monster of the race. */
void army_hero_minimal(Army *a, unsigned race);

#endif
