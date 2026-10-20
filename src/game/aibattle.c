/* ai_battle_engine (ai.h): an AiBattleFn on top of the battle engine (battle.h). The battle is
 * set up the way fight.c sets it up (fheroes2 Battle::Loader), fought by the battle AI for both
 * sides (battle_auto) and reported in an AiBattleOutcome; the AI applies it. Kept apart from
 * ai.c so that the adventure AI links without the battle engine. */
#include "ai.h"

#include <string.h>

#include "battle.h"
#include "ground.h"

static Battle battle; /* not on the stack */
static BattleEvents events;
static BattleResult result;

static void side_from_hero(const World *w, int i, BattleSide *s)
{
    const Hero *h = &w->heroes[i];
    s->hero = &h->st;
    s->army = h->st.army;
    s->color = h->color;
    s->human = h->color == w->human && w->kingdoms[h->color < 6 ? h->color : 0].control == CONTROL_HUMAN;
    s->spread = 1;
    s->morale_bonus = (int8_t)action_morale_bonus(w, i);
    s->luck_bonus = (int8_t)action_luck_bonus(w, i);
    s->gold = h->color < 6 ? (uint32_t)w->kingdoms[h->color].res[RS_GOLD] : 0;
    s->can_rehire = 1; /* TODO: AI::BattlePlanner's last-hero rule */
}

void ai_battle_engine(World *w, int hero, const ActBattle *b, AiBattleOutcome *out, void *user)
{
    BattleSetup s;
    int tile = b->tile >= 0 ? b->tile : world_index(w, w->heroes[hero].x, w->heroes[hero].y);
    const BattleResult *r = &result;

    memset(&s, 0, sizeof s);
    side_from_hero(w, hero, &s.side[0]);
    s.side[0].human = 0; /* an AI hero */
    if (b->enemy_hero >= 0) {
        side_from_hero(w, b->enemy_hero, &s.side[1]);
        s.side[1].army = b->army;
        s.side[1].in_castle = b->castle >= 0;
    } else {
        s.side[1].army = b->army;
        s.side[1].color = b->castle >= 0 ? w->castles[b->castle].color : C_NONE;
        s.side[1].spread = 1;
        s.side[1].in_castle = b->castle >= 0;
    }
    s.ground = (uint16_t)ground_of_terrain(w->map.tiles[tile].terrain);
    s.town = b->castle >= 0;
    s.difficulty = w->difficulty;
    s.obstacle_seed = w->world_seed + (uint32_t)tile;
    /* TODO: sieges (castles with walls) - battle_init refuses them for now. */
    if (army_is_empty(&s.side[1].army) || battle_init(&battle, &s, &w->seed, &events) != BATTLE_OK) {
        ai_battle_standin(w, hero, b, out, user);
        return;
    }
    memset(&result, 0, sizeof result);
    battle_auto(&battle, &result, NULL, NULL);

    memset(out, 0, sizeof *out);
    out->won = r->winner == 0;
    out->attacker = r->army[0];
    out->defender = r->army[1];
    out->attacker_exp = r->exp[0];
    out->defender_exp = r->exp[1];
    out->attacker_gone = r->hero_lost[0] || (r->res[0] & (BR_RETREAT | BR_SURRENDER)) != 0;
    out->defender_gone = b->enemy_hero >= 0 && (r->hero_lost[1] || (r->res[1] & (BR_RETREAT | BR_SURRENDER)) != 0);
    out->sp_valid = 1;
    out->attacker_sp = r->spell_points[0];
    out->defender_sp = r->spell_points[1];
    if (r->surrender_gold)
        out->attacker_gold = (r->res[0] & BR_SURRENDER) ? -(int32_t)r->surrender_gold : (int32_t)r->surrender_gold;
}
