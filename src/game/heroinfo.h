/* What the hero screen, the heroes' meeting and the level-up dialog show and change, ported from
 * fheroes2 (GPL-2.0-or-later): heroes/heroes.cpp (getMoraleWithModifiers, getLuckWithModifiers,
 * Dismiss, IncreaseExperience's autoselect), heroes/heroes_base.cpp (GetMoraleModificator,
 * GetLuckModificator), heroes/skill.cpp (Skill::Primary / Secondary names and descriptions),
 * kingdom/morale.cpp and luck.cpp, army/army.cpp (GetMoraleModificator, MoveTroops, SwapTroops,
 * SplitTroopIntoFreeSlots, JoinAllTroopsOfType), army/army_bar.cpp (RedistributeArmy),
 * heroes/heroes_meeting.cpp (moveArtifacts), dialog/dialog_armyinfo.cpp and
 * monster/monster_info.cpp (the monster's stats and properties), castle/castle.cpp
 * (Castle::GetMoraleModificator / GetLuckModificator).
 *
 * Plain C on the World (world.h), so the rules stay on the host side; the Amiga screens
 * (src/amiga/heroscreen.c) only draw what these functions return. Texts are English, as
 * fheroes2's untranslated strings. */
#ifndef H2_HEROINFO_H
#define H2_HEROINFO_H

#include <stdint.h>

#include "world.h"

/* --- experience and level-ups --- */

/* The level-up choice of the human players' heroes (Dialog::LevelUpSelectSkill): called for
 * each level a hero of a human player (CONTROL_HUMAN, any of them in a hot seat game) gains,
 * after its primary skill went up, with the secondary skills offered (SK_*, SK_NONE where none; see herostats_add_experience_choose).
 * Returns the skill to learn. Without a hook (the host tools) every hero autoselects. */
typedef unsigned (*LevelUpFn)(void *user, const World *w, int hero, unsigned primary, unsigned sec1, unsigned sec2);
void world_set_level_up_hook(LevelUpFn fn, void *user);
/* Heroes::IncreaseExperience for hero i: autoselect for the computer players' heroes, the hook
 * for the human player's. The random numbers drawn do not depend on the choice. */
void world_hero_add_experience(World *w, int hero, uint32_t amount);

/* --- names and descriptions --- */

const char *race_string(unsigned race);         /* Race::String, "Neutral" for others */
const char *primary_string(unsigned ps);        /* Skill::Primary::String (PS_*) */
const char *skill_string(unsigned skill);       /* Skill::Secondary::String (SK_*) */
const char *skill_level_string(unsigned level); /* Skill::Level::String (SKL_*) */
/* Skill::Secondary::GetName: "Basic Pathfinding". */
void skill_full_string(unsigned skill, unsigned level, char *out, int n);
/* Skill::Secondary::GetDescription for skill at level (the values of that level). */
void skill_description(unsigned skill, unsigned level, char *out, int n);
/* Skill::Primary::StringDescription with the hero's current modifiers (artifacts). */
void primary_description(const HeroStats *s, unsigned ps, char *out, int n);
int primary_value(const HeroStats *s, unsigned ps); /* GetAttack etc. with the artifacts */

const char *morale_string(int morale); /* Morale::String: -3 Treason .. 3 Blood! */
const char *luck_string(int luck);     /* Luck::String: -3 Cursed .. 3 Irish */
void morale_description(int morale, char *out, int n); /* Morale::Description */
void luck_description(int luck, char *out, int n);     /* Luck::Description */
/* Heroes::getMoraleWithModifiers / getLuckWithModifiers of hero i (-3..3); mods (may be NULL)
 * gets the modifier lines of the indicator's dialog ("" when there are none). These are the
 * values a battle starts with (battle.c setup_force, fight.c's castle bonus). */
int hero_morale_mods(const World *w, int hero, char *mods, int n);
int hero_luck_mods(const World *w, int hero, char *mods, int n);
/* Army::AllTroopsAreUndead: morale does not apply. */
int army_undead_only(const Army *a);

const char *artifact_string(unsigned art);
/* Artifact::GetDescription. */
void artifact_description(unsigned art, char *out, int n);

/* Monster::GetCost: one unit's price (RS_* order). */
void monster_unit_cost(unsigned monster, int32_t cost[7]);
/* Speed::String with the value: "Very Fast (6)". */
void speed_text(unsigned speed, char *out, int n);
/* fheroes2::getMonsterPropertiesDescription: the monster's abilities and weaknesses, the basic
 * ones left out, each ending with a full stop and separated by spaces. */
void monster_properties(unsigned monster, char *out, int n);

/* --- the hero --- */

/* The castle hero i stands in (Heroes::inCastle), -1 if none. */
int hero_in_castle(const World *w, int hero);
/* Can hero i be dismissed (the hero dialog's dismiss button): not in a castle. */
int hero_can_dismiss(const World *w, int hero);
/* Heroes::Dismiss(0): the army back to the race's default, off the map, free for hire again. */
void world_dismiss_hero(World *w, int hero);
/* The heroes of colour on the map in kingdom order (the hero dialog's prev / next); returns
 * how many (at most max). */
int kingdom_heroes(const World *w, uint8_t color, int *out, int max);

/* --- troops --- */

/* Army::SaveLastTroop for a hero's army: the last troop cannot leave it. */
int army_last_troop(const Army *a);
/* RedistributeArmy (army_bar.cpp) of the troop in slot fs of army `from` (from_hero: a hero's,
 * which keeps its last unit) to slot ts of army `to` (to may be from; the slot is empty or holds
 * the same monster), in two parts. army_redistribute_simple does the cases without the split
 * dialog and returns 1 (done, or refused for the last troop), else 0: then the dialog
 * (Dialog::ArmySplitTroop) asks within army_split_limits and army_redistribute applies its
 * answer: `count` moved, or with fast set, the troops spread evenly over `slots` stacks (the
 * source, the target and slots - 2 of to's free slots). */
int army_redistribute_simple(Army *from, int fs, Army *to, int ts, int from_hero);
typedef struct {
    int free_slots;    /* the most stacks the troops may be split into (>= 2: the icons) */
    unsigned min, max; /* the count to move */
    unsigned count;    /* the dialog's starting count */
    int fast;          /* the first "split into" icon is selected at the start */
} SplitLimits;
void army_split_limits(const Army *from, int fs, const Army *to, int ts, int from_hero, SplitLimits *l);
void army_redistribute(Army *from, int fs, Army *to, int ts, unsigned count, int slots, int fast);
/* Army::MoveTroops(from, keep): everything from `from` into `to` that fits, the monsters to
 * keep (MON_UNKNOWN: none) last; a hero's army (from_hero) keeps one unit of its last troop. */
void army_move_troops(Army *to, Army *from, unsigned keep, int from_hero);
/* Troops::JoinAllTroopsOfType into slot s. */
void army_join_type(Army *a, int s);
/* Troop::isAllowUpgrade in the castle hero i stands in (ArmyBar's UPGRADE: the castle's race,
 * the upgraded monster's dwelling built): 1 with cost (RS_* order) the total for the troop in
 * slot s (Troop::GetTotalUpgradeCost), 0 if there is no upgrade there. */
int hero_upgrade_cost(const World *w, int hero, int s, int32_t cost[7]);

/* --- artifacts --- */

/* moveArtifacts (heroes_meeting.cpp): every artifact but the Magic Book from `from` into the
 * free slots of `to`, then the Battle Garb assembled (BagArtifacts::assembleArtifactSetIfPossible).
 * Returns 1 if a Garb was assembled. */
int bag_move_all(HeroStats *from, HeroStats *to);
/* assembleArtifactSetIfPossible after a swap: 1 if the Battle Garb of Anduran was made. */
int bag_assemble(HeroStats *s);

#endif
