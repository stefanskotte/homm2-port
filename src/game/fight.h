/* A battle the adventure map asked for (ActionResult.battle): set up from the world, fought,
 * and its outcome applied to the heroes and kingdoms (fheroes2 Heroes::Action's battle paths:
 * experience, survivors, spell points, a lost hero gone from the map, surrender gold).
 *
 * The fight itself runs through a callback so the engine can show the battle screen; without
 * one both sides are played by the battle AI (quick combat). */
#ifndef H2_FIGHT_H
#define H2_FIGHT_H

#include "action.h"
#include "battle.h"
#include "world.h"

/* Fight b to the end and fill r; return 0 on success. NULL: battle_auto. */
typedef int (*FightFn)(Battle *b, BattleResult *r, void *ctx);

/* The battle for hero `hero` in r->battle. Applies the outcome to the world and fills out.
 * Returns 1 if the attacking hero won, 0 if it lost (or fled), -1 if the battle could not be
 * set up (a siege: not supported yet). Then call action_battle_done(w, r, won, &out->army[1]). */
int fight(World *w, int hero, const ActionResult *r, BattleResult *out, FightFn fn, void *ctx);

#endif
