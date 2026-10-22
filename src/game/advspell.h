/* The adventure map spells, ported from fheroes2 (GPL-2.0-or-later): Heroes::ActionSpellCast and
 * its ActionSpell... functions (heroes/heroes_spell.cpp), HeroBase::CanCastSpell / SpellCasted /
 * haveMovePoints (heroes/heroes_base.cpp), the spells' movement points (spell/spell.cpp), the
 * helpers of spell/spell_info.cpp (getGuardianMonsterCount, getNearestCastleTownGate,
 * getPossibleBoatPosition, getSummonableBoat, isHeroNearWater), Maps::isValidForDimensionDoor
 * and getVisibleMonstersAroundHero (maps/maps.cpp), Kingdom::opponentsHaveHeroes /
 * opponentsCanRecruitMoreHeroes and Kingdom::ActionNewDay's reset of Identify Hero.
 *
 * The rules decide and apply; the screens (the view world, the town list, the tile chosen for
 * Dimension Door, the Visions dialogs) are the caller's. Spell ids are battle.h's SPELL_*.
 *
 * Not ported: the Visions spell's list of monsters under vision and Identify Hero's effect are
 * for the right-click information of the map (Dialog::QuickInfo), which the Amiga map does not
 * have yet: the kingdom's mode is kept, the list is not. The AI does not cast adventure spells
 * (ai.c). */
#ifndef H2_ADVSPELL_H
#define H2_ADVSPELL_H

#include <stdint.h>

#include "action.h"
#include "fog.h"
#include "world.h"

/* fheroes2 ViewWorldMode */
enum { VW_ONLY_VISIBLE, VW_ARTIFACTS, VW_MINES, VW_RESOURCES, VW_HEROES, VW_TOWNS, VW_ALL };

#define DD_DISTANCE 14     /* Spell::CalculateDimensionDoorDistance: the area is 15 x 15 tiles */
#define VISIONS_DISTANCE 8 /* Heroes::GetVisionsDistance */

/* Spell::movePoints / minMovePoints (Dimension Door, Town Gate, Town Portal: 225 / 69). */
unsigned advspell_move_cost(unsigned spell);
unsigned advspell_min_move(unsigned spell);

/* An adventure spell (fheroes2 Spell::isAdventure: valid, not a combat spell). */
int advspell_is_adventure(unsigned spell);

/* HeroBase::CanCastSpell(spell, &res) for an adventure spell of hero i: 1 if it may be cast,
 * else 0 with the reason (fheroes2's text) in why[0..n). fog: for Visions (the monsters the hero
 * sees), may be NULL. */
int advspell_can_cast(const World *w, const Fog *fog, int hero, unsigned spell, char *why, int n);

/* Heroes::ActionSpellCast for a spell advspell_can_cast allows. target: the Dimension Door tile
 * (advspell_dd_ok), the Town Portal castle (advspell_portal_ok); ignored otherwise. Spends the
 * spell points and movement points (SpellCasted) when the spell takes effect. r is filled:
 *  - View Mines .. View All: event AE_VIEW_WORLD, event_arg VW_* (the caller shows it);
 *  - Identify Hero: its message;
 *  - Summon Boat: the boat moved (changed: both tiles);
 *  - Dimension Door, Town Gate, Town Portal: event AE_HERO_MOVED (event_arg: the tile left), the
 *    hero's route reset; the town spells train the hero in the town's mage guild;
 *  - Visions: nothing (the caller shows advspell_visions' monsters, advspell_vision_message);
 *  - Haunt, the guardians: the mine's guards (changed: the mine; Haunt by a human player also
 *    makes the mine neutral).
 * Returns 1 if the spell was cast, 0 if not (an invalid target). */
int advspell_cast(World *w, int hero, unsigned spell, int32_t target, ActionResult *r);

/* Dimension Door: Maps::isValidForDimensionDoor and within DD_DISTANCE / 2 of the hero. */
int advspell_dd_ok(const World *w, int hero, int tile);
/* Town Portal: a castle of the hero's colour without a hero in it. */
int advspell_portal_ok(const World *w, int hero, int castle);
/* getNearestCastleTownGate: the hero's kingdom's nearest castle or town, -1 if none. */
int advspell_town_gate(const World *w, int hero);
/* getSummonableBoat / getPossibleBoatPosition: tiles, -1 if none. */
int advspell_summonable_boat(const World *w, int hero);
int advspell_boat_position(const World *w, int hero);
/* Maps::getVisibleMonstersAroundHero (fog: the hero's colour in fog, may be NULL), nearest
 * first; returns how many (at most max). */
int advspell_visions(const World *w, const Fog *fog, int hero, int32_t *out, int max);
/* ActionSpellVisions' dialog for the monsters on tile: title "%{count} %{monster}", the join
 * text, the monster's icon (AR_MONSTER). */
void advspell_vision_message(const World *w, int hero, int tile, ActMessage *m);
/* getGuardianMonsterCount: extra value x spell power. */
unsigned advspell_guardians(const World *w, int hero, unsigned spell);

/* The day's spell rules (world_new_day): Kingdom::ActionNewDay ends Identify Hero, and
 * Heroes::ActionNewDay replenishes the spell points (_replenishSpellPoints: all of them in a
 * town with a mage guild, else 1 + 2 for the Power Ring + Mysticism a day, up to the maximum). */
void advspell_new_day(World *w);

#endif
