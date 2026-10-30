/* A player's kingdom: resources, income and the calendar, ported from fheroes2
 * (GPL-2.0-or-later): Kingdom::_getKingdomStartingResources / GetIncome / ActionNewDay
 * (kingdom/kingdom.cpp), ProfitConditions::FromMine (kingdom/profit.cpp), the AI income bonuses
 * of Difficulty::getResourceIncomeBonusForAI / getGoldIncomeBonusForAI (game/difficulty.cpp)
 * and World::GetDay / GetWeek / GetMonth (world/world.h).
 *
 * Resource arrays everywhere are int32_t[7] in fheroes2's Resource bit order: wood, mercury,
 * ore, sulfur, crystal, gems, gold (Resource::WOOD = 0x01 ... GOLD = 0x40), RS_* below. */
#ifndef H2_KINGDOM_H
#define H2_KINGDOM_H

#include <stdint.h>

#include "castle.h"

enum { RS_WOOD, RS_MERCURY, RS_ORE, RS_SULFUR, RS_CRYSTAL, RS_GEMS, RS_GOLD, RS_COUNT };

/* Player control (fheroes2 CONTROL_* values). */
enum { CONTROL_NONE = 0, CONTROL_HUMAN = 1, CONTROL_AI = 4 };

#define KINGDOM_LOST_TOWN_DAYS 7 /* GameStatic::GetGameOverLostDays */

typedef struct {
    uint8_t color;      /* C_* */
    uint8_t race;       /* R_* */
    uint8_t control;    /* CONTROL_* */
    uint8_t difficulty; /* DIFF_*, as given to kingdom_start_resources */
    uint8_t playing;    /* Players::GetPlayerInGame */
    uint8_t lost_town_days; /* days left without a town before the kingdom is lost */
    uint16_t visited_tents; /* the Traveller's Tents visited: bit per barrier colour 1..8 (tilestate_barrier_color) */
    uint8_t recruit[2];     /* the heroes for hire (HERO_*, 0: to be chosen), townrules.h */
    int32_t res[RS_COUNT];  /* funds */
    int16_t focus;          /* fheroes2 Player::Focus, what the player had selected at the end of
                             * its turn: hero index + 1, -(castle index + 1), 0 none (the UI's) */
    uint8_t handicap;       /* Player::HandicapStatus (human players only): HANDICAP_* */
} Kingdom;

/* Player::HandicapStatus: the starting resources and the income are cut to 85% (mild) or 70%
 * (severe), each rounded up (getHandicapDependentIncome). */
enum { HANDICAP_NONE, HANDICAP_MILD, HANDICAP_SEVERE };
void kingdom_handicap(int handicap, int32_t res[RS_COUNT]);

/* Kingdom::clear + Init without the resources: playing, lost_town_days = 7 + 1. */
void kingdom_init(Kingdom *k, int color, int race, int control);

/* Kingdom::_getKingdomStartingResources, then k->handicap (set it before). Human: easy 10000 gold 30 wood/ore
 * 10 of the rest, normal 7500/20/5, hard 5000/10/2, expert 2500/5/0, impossible nothing.
 * AI: 7500/20/5 on easy and normal, 10000/30/10 above. Also records difficulty and control. */
void kingdom_start_resources(Kingdom *k, int difficulty, int is_ai);

/* ProfitConditions::FromMine: daily income of one mine of resource rs (RS_*): 2 wood or ore,
 * 1 of mercury/sulfur/crystal/gems, 1000 gold. */
int32_t mine_income(int rs);

/* Kingdom::GetIncome: mines (mines[rs] = mines of that resource this colour owns, gold mines
 * included), each castle (1000) or town (250) of this colour among castles[0..n), statues
 * (250), the warlock dungeon (500), extra_gold (artifacts and the estates skill, TODO: from
 * the heroes), then for AI kingdoms the difficulty bonuses: hard +500 gold, expert +1000 gold
 * plus half the castle bonus, impossible +1500 plus the castle bonus (per castle 1000 gold, and
 * for a castle with dwelling 6 and a well a rare resource the kingdom can get and extra gold
 * for warlock and wizard top units), easy -1/4 of the gold income (truncated towards zero as
 * fheroes2's double -> int32 cast), then k->handicap. No campaign awards (SIMPLIFIED: fheroes2
 * adds them before the handicap; a campaign has none). */
void kingdom_income(const Kingdom *k, const Castle *castles, int n, const uint8_t mines[RS_COUNT],
                    int32_t extra_gold, int32_t out[RS_COUNT]);

int kingdom_can_pay(const Kingdom *k, const int32_t cost[RS_COUNT]); /* Kingdom::AllowPayment */
void kingdom_pay(Kingdom *k, const int32_t cost[RS_COUNT]);          /* OddFundsResource */
void kingdom_add(Kingdom *k, const int32_t funds[RS_COUNT]);         /* AddFundsResource */
/* Funds::getLowestQuotient: how many times funds pay for cost (gold always counts). */
int32_t funds_quotient(const int32_t funds[RS_COUNT], const int32_t cost[RS_COUNT]);

/* The calendar. day is World::CountDay: 1 on the first day, +1 per turn. */
static inline unsigned date_week_count(unsigned day) { return day ? (day - 1) / 7 + 1 : 0; } /* CountWeek */
static inline unsigned date_month(unsigned day) { return day ? (day - 1) / 28 + 1 : 0; }      /* GetMonth */
static inline unsigned date_day_of_week(unsigned day) { return day % 7 ? day % 7 : 7; }       /* GetDay 1..7 */
static inline unsigned date_week_of_month(unsigned day)                                       /* GetWeek 1..4 */
{
    unsigned w = date_week_count(day);
    return w % 4 ? w % 4 : 4;
}
static inline int date_begin_week(unsigned day) { return day % 7 == 1; }                       /* BeginWeek */
static inline int date_begin_month(unsigned day) { return day % 7 == 1 && date_week_count(day) % 4 == 1; }

#endif
