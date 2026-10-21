/* ai_battle_engine (ai.h): an AiBattleFn on top of the battle engine (battle.h). The battle is
 * set up the way fight.c sets it up (fight_setup: fheroes2 Battle::Loader, with sieges and the
 * castle's captain), fought by the battle AI for both sides (battle_auto) and reported in an
 * AiBattleOutcome; the AI applies it. Kept apart from ai.c so that the adventure AI links
 * without the battle engine. */
#include "ai.h"

#include <string.h>

#include "battle.h"
#include "fight.h"

static Battle battle; /* not on the stack */
static BattleEvents events;
static BattleResult result;

void ai_battle_engine(World *w, int hero, const ActBattle *b, AiBattleOutcome *out, void *user)
{
    (void)user;
    ai_battle_fight(w, hero, b, out, NULL, NULL);
}

const BattleResult *ai_battle_fight(World *w, int hero, const ActBattle *b, AiBattleOutcome *out, FightFn fn, void *ctx)
{
    BattleSetup s;
    const BattleResult *r = &result;

    fight_setup(w, hero, b, &s); /* a guest hero takes the garrison in (Castle::ActionPreBattle) */
    s.side[0].human = 0; /* an AI hero */
    if (army_is_empty(&s.side[1].army) || battle_init(&battle, &s, &w->seed, &events) != BATTLE_OK) {
        ai_battle_standin(w, hero, b, out, NULL);
        return NULL;
    }
    memset(&result, 0, sizeof result);
    if (!fn || fn(&battle, &result, ctx) != 0)
        battle_auto(&battle, &result, NULL, NULL);

    memset(out, 0, sizeof *out);
    out->won = r->winner == 0;
    out->attacker = r->army[0];
    out->defender = r->army[1];
    out->attacker_exp = r->exp[0];
    out->defender_exp = r->exp[1];
    out->attacker_gone = r->hero_lost[0] || (r->res[0] & (BR_RETREAT | BR_SURRENDER)) != 0;
    out->defender_gone = b->enemy_hero >= 0 && (r->hero_lost[1] || (r->res[1] & (BR_RETREAT | BR_SURRENDER)) != 0);
    out->attacker_fled = (r->res[0] & (BR_RETREAT | BR_SURRENDER)) != 0;
    out->defender_fled = (r->res[1] & (BR_RETREAT | BR_SURRENDER)) != 0;
    out->sp_valid = 1;
    out->attacker_sp = r->spell_points[0];
    out->defender_sp = r->spell_points[1];
    if (r->surrender_gold)
        out->attacker_gold = (r->res[0] & BR_SURRENDER) ? -(int32_t)r->surrender_gold : (int32_t)r->surrender_gold;
    return r;
}
