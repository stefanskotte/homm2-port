/* What the castle screen's buildings do for the kingdom, ported from fheroes2
 * (GPL-2.0-or-later): the heroes for hire (kingdom/kingdom.cpp Kingdom::GetRecruits,
 * AllowRecruitHero, Kingdoms::resetRecruits; world/world.cpp World::NewWeek's reset;
 * castle/castle.cpp Castle::AllowBuyHero, RecruitHero; heroes/heroes.cpp Heroes::Recruit),
 * the tavern's rumours (world/world.cpp World::getCurrentRumor, the MP2 rumour blocks of
 * world/world_loadmap.cpp), the marketplace's exchange rates (kingdom/resource_trading.cpp
 * getTradeCost, Kingdom::GetCountMarketplace), the shipyard's boat (castle/castle.cpp
 * Castle::AllowBuyBoat, BuyBoat; kingdom/payment.cpp BuyBoat) and the castle's map sprite
 * (maps/maps.cpp Maps::UpdateCastleSprite for a town that becomes a castle).
 *
 * Heroes for hire: Kingdom.recruit[2] holds the two offered heroes (HERO_*, 0 = to be chosen);
 * kingdom_recruits() chooses the missing ones (and replaces any that was hired meanwhile) as
 * GetRecruits does: the first is of the kingdom's race when both are new, the second of any
 * race, never the same; offered heroes are marked HP_RECRUIT in World.taken (other kingdoms
 * avoid them). world_new_day forgets the offers at the start of each week.
 * The draws use seeds derived from the world seed, the week and the kingdom (the game's own
 * random sequence is not touched); a hero's stats as offered and as hired are the same
 * (recruit_stats). fheroes2 keeps every hero's stats for the whole game; here a hero who left
 * the map comes back with the stats he had (his World.heroes entry), a new one is made by
 * herostats_new. Not ported: the campaign award heroes and fheroes2's extension that a hero who
 * retreated or surrendered on the last day of a week stays for hire. */
#ifndef H2_TOWNRULES_H
#define H2_TOWNRULES_H

#include <stdint.h>

#include "world.h"

#define KINGDOM_HEROES_MAX 8      /* GameStatic::GetKingdomMaxHeroes */
#define RECRUIT_HERO_COST 2500    /* PaymentConditions::RecruitHero */
#define BOAT_COST_GOLD 1000       /* PaymentConditions::BuyBoat */
#define BOAT_COST_WOOD 10

/* Kingdom::GetRecruits for colour (C_*): fills in what is missing. out (may be NULL) gets the
 * two hero ids, 0 where the pool has nobody left. */
void kingdom_recruits(World *w, uint8_t color, uint8_t out[2]);
/* Kingdoms::resetRecruits (the start of a week): no offers, nobody marked HP_RECRUIT. */
void world_reset_recruits(World *w);

/* The stats hero id would have if hired now (for the hire dialog). */
void recruit_stats(const World *w, unsigned id, HeroStats *out);

/* Castle::AllowBuyHero for castle (index): HIRE_OK, or why not. */
enum { HIRE_OK, HIRE_GUEST, HIRE_TOO_MANY, HIRE_NO_GOLD };
int castle_hire_status(const World *w, int castle);
/* Castle::RecruitHero: hire hero id (one of the kingdom's two offers) into the castle: pays
 * 2500 gold, the hero stands on the entrance facing right with full move points (an empty army
 * gets one level-1 creature), learns the guild's spells, and a new offer replaces him. Returns
 * the hero's index in w->heroes (a gone hero's entry is reused, his own first), -1 if not
 * possible. The caller reveals the fog around him (Heroes::Scout). */
int castle_hire_hero(World *w, int castle, unsigned id);
/* Heroes::Recruit( colour, tile ) without the payment: the hero with stats st (an empty army
 * already made minimal by the caller) stands on tile for the colour, facing right with full move
 * points, and leaves the pool; the kingdom's offers are filled in again. Returns his index in
 * w->heroes (a gone hero's entry is reused, his own first), -1 if there is no room. The caller
 * reveals the fog around him (Heroes::Scout). */
int world_place_hero(World *w, const HeroStats *st, uint8_t color, int tile);
/* The kingdom's heroes on the map. */
int kingdom_hero_count(const World *w, uint8_t color);

/* World::getCurrentRumor: the week's rumour (9 standard ones plus the map's own, chosen by the
 * week's seed). The ultimate artifact's rumours name it as randobj chose it; its region is
 * the predefined spot (a map without one has no position yet: that rumour then says "The truth
 * is out there."). */
void world_rumour(const World *w, char *out, int n);

/* Kingdom::GetCountMarketplace (castles of colour with a marketplace) and getTradeCost: how
 * many units of from (RS_*) buy one unit of to, or for gold how much gold one unit of from
 * brings; 0 for the same resource or no marketplace. */
unsigned kingdom_marketplaces(const World *w, uint8_t color);
uint32_t trade_cost(unsigned markets, int from, int to);

/* Castle::AllowBuyBoat (without the payment check) and BuyBoat: the shipyard stands and one of
 * the three water tiles two rows below the entrance is free (no boat, hero or object on it);
 * buying puts a boat there (the tile's object type becomes OBJ_BOAT). castle_boat_tile: the
 * tile a boat would go on, -1 if none; castle_has_boat: a boat is already there. The changed
 * tiles of castle_buy_boat (for the screen) go to changed[0..max); returns their number, 0 if
 * not possible (not paid either). */
int castle_boat_tile(const World *w, int castle);
int castle_has_boat(const World *w, int castle);
int castle_buy_boat(World *w, int castle, int32_t *changed, int max);

/* Castle::BuyBuilding's map part for BUILD_CASTLE: Maps::UpdateCastleSprite turns the town's
 * OBJNTOWN / OBJNTWSH parts into the castle's (image index - 16). The changed tiles go to
 * changed[0..max); returns their number. */
int castle_update_map_sprite(World *w, int castle, int32_t *changed, int max);

/* Castle::BuyBuilding with everything around it: castle_build, then the map sprite (castle),
 * the guest hero's training (mage guild levels, the wizard's library). changed: as above (may
 * be NULL). 1 if built. */
int world_castle_build(World *w, int castle, uint32_t building, int32_t *changed, int max, int *nchanged);

/* The visiting hero of a castle (on its entrance), -1 if none. */
int castle_guest_hero(const World *w, int castle);

#endif
