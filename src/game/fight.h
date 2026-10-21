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

/* The battle for hero `hero` in r->battle. Applies the outcome to the world and fills out:
 * the heroes' armies, experience and spell points, a lost hero leaves the map, surrender gold,
 * and for a castle (Castle::ActionAfterBattle) the garrison: emptied when the attacker wins,
 * else (no guest hero) the surviving defenders. Returns 1 if the attacking hero won, 0 if it
 * lost (or fled), -1 if the battle could not be set up (an empty army) or fn failed. Then call
 * action_battle_done(w, r, won, &out->army[1]) (a won siege captures the castle there). */
int fight(World *w, int hero, const ActionResult *r, BattleResult *out, FightFn fn, void *ctx);

/* Battle::Loader's setup of the battle in ab (fheroes2 Heroes::Action -> Battle::Loader):
 * the attacking hero, the defending hero / monsters / garrison, and for a castle or town the
 * castle's morale, luck and spell power bonuses for its defenders; a castle with BUILD_CASTLE
 * is a siege (walls, towers, moat, catapult), its captain (BUILD_CAPTAIN) commands a garrison
 * without a guest hero. A guest hero first takes the garrison into its army
 * (Castle::ActionPreBattle): this changes the world (the hero's army and the garrison). The
 * captain's HeroStats are static: s is valid until the next fight_setup. */
void fight_setup(World *w, int hero, const ActBattle *ab, BattleSetup *s);
/* Army::ArrangeForCastleDefense: a guest hero's army takes the garrison's troops; an AI hero
 * squeezes in as many as it can (strongest first, merging its own stacks) and then reorders
 * its army (AI::OptimizeTroopsOrder), a human's only fill its empty slots with the troops of
 * the same slots. Returns 1 if anything moved. */
int fight_arrange_castle_defense(Army *army, Army *garrison, int ai);
/* After a battle between two heroes that the loser did not leave by retreat or surrender
 * (fheroes2 Battle::Loader's transferArtifacts): the winner takes the loser's artifacts (not
 * the Magic Book) as far as its bag has room, in bag order; ultimate artifacts are not taken
 * but lost. Assembles the Battle Garb if it can. */
void fight_transfer_artifacts(HeroStats *winner, HeroStats *loser);
/* Castle::GetHero: the hero standing in castle `castle` (index), -1. */
int fight_castle_guest(const World *w, int castle);

#endif
