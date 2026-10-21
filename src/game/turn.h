/* Turn rules for castles and kingdoms: new day / new week, recruiting and building. Pure
 * functions over the caller's arrays, so World can call them for each castle and kingdom.
 * Ported from fheroes2 (GPL-2.0-or-later): Castle::ActionNewDay / ActionNewWeek /
 * RecruitMonster / getRecruitLimit / BuyBuilding (castle/castle.cpp),
 * Kingdom::ActionNewDay / ActionNewDayResourceUpdate (kingdom/kingdom.cpp) and the week types
 * of Week::RandomWeek (kingdom/week.cpp).
 *
 * The order fheroes2 World::NewDay uses: ++day; on a new week first the week's routines
 * (kingdoms, then castle_new_week for every castle), then the day's (kingdom day, castle_new_day,
 * then each kingdom's kingdom_new_day income when its turn starts). */
#ifndef H2_TURN_H
#define H2_TURN_H

#include <stdint.h>

#include "castle.h"
#include "kingdom.h"

/* fheroes2 WeekName: 1..15 "Week of ..." names, 16..25 "Month of ..." names. */
enum { WEEK_UNNAMED = 0, WEEK_SQUIRREL = 1, WEEK_CONDOR = 15, WEEK_ANT = 16, WEEK_BEETLE = 25,
       WEEK_MONSTERS = 26, WEEK_PLAGUE = 27 };

typedef struct {
    uint8_t name;    /* WEEK_* */
    uint8_t monster; /* MON_* for WEEK_MONSTERS, else MON_UNKNOWN */
} WeekType;

/* Week::RandomWeek for week number `week` (CountWeek) of a game with seed world_seed. The first
 * week of a month (week % 4 == 1) is a month: 50 % a named month, 40 % month of a monster
 * (one of 12 monsters), 10 % plague. Other weeks: 75 % named, 25 % week of a monster (any
 * PEASANT..BONE_DRAGON). fheroes2 derives each draw from hash(seed, week) with fixed salts and
 * PCG32; we combine the same way (boost hash_combine, identity hash) but draw with rnd.h, so
 * the probabilities match and the result is fixed per (seed, week), the actual weeks differ. */
void week_pick(WeekType *wt, uint32_t world_seed, unsigned week);

/* Castle::ActionNewDay: building is allowed again. */
void castle_new_day(Castle *c);

/* Castle::ActionNewWeek, called on the first day of a week (day = CountDay after the
 * increment, so day % 7 == 1), wt = that week's type. Nothing in week 1. Unless plague: every
 * built dwelling grows by its (upgraded) monster's growth, +2 with a well, +8 for dwelling 1
 * with the WEL2 building, halved (integer) for neutral castles; a week of a monster adds 5 to
 * the dwelling of exactly that monster (not on the first week of a month); neutral castles get
 * one reinforcement, a second always for castles and 40 % for towns. On the first week of a
 * month: plague halves all populations; month of a monster doubles that monster's dwelling
 * (+100 %, after the weekly growth). */
void castle_new_week(Castle *c, unsigned day, const WeekType *wt, uint32_t *seed);

/* ActionNewDayResourceUpdate's income: added from day 2 on. TODO: map events' resources. */
void kingdom_new_day(Kingdom *k, const int32_t income[RS_COUNT], unsigned day);

/* Kingdom::ActionNewDay's loss countdown: from day 2, a playing kingdom without towns loses a
 * day; owning a town resets it (Kingdom::AddCastle). Returns 1 when the kingdom is lost now
 * (lost_town_days reached 0), the caller then does LossPostActions. TODO: isLoss (no heroes
 * and no castles) is the caller's too. */
int kingdom_lost_town_tick(Kingdom *k, unsigned day, int ncastles_owned);

/* The monster of dwelling level 0..5 as built now and the price of count of them (RS_* order).
 * Returns the monster id, MON_UNKNOWN (cost zero) if that dwelling is not built. */
unsigned castle_recruit_cost(const Castle *c, unsigned level, uint32_t count, int32_t out[RS_COUNT]);

/* Castle::getRecruitLimit: how many of dwelling level's monster the kingdom can afford, at most
 * the dwelling's population. */
uint32_t castle_recruit_limit(const Castle *c, const Kingdom *k, unsigned level);

/* Castle::RecruitMonster: buy count (clamped to the population) monsters of dwelling level and
 * join them to army (NULL = the castle's garrison). fheroes2 falls back to the guest
 * hero's army when the garrison is full: the caller passes that army instead. Pays for the
 * clamped count. Returns the number recruited, 0 if not affordable, no room, or none there. */
uint32_t castle_recruit(Castle *c, Kingdom *k, unsigned level, uint32_t count, Army *army);

/* Castle::CheckBuyBuilding with the kingdom's funds: BS_*. */
int castle_can_build(const Castle *c, const Kingdom *k, uint32_t building);

/* Castle::BuyBuilding: pays, builds (a castle replaces the tent; a new dwelling 1..6 gets one
 * week's growth at once), and no more building today. 1 on success. The map sprite of a new
 * castle and the guest hero's training are townrules.h world_castle_build's (the captain is
 * made for each battle). TODO: the fog around a new castle (the same radius as the town's). */
int castle_build(Castle *c, Kingdom *k, uint32_t building);

#endif
