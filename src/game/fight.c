#include "fight.h"

#include <string.h>

#include "ground.h"

static Battle battle;      /* 3.5 KB: not on the stack */
static BattleEvents events;

static void side_from_hero(World *w, int i, BattleSide *s)
{
    const Hero *h = &w->heroes[i];
    s->hero = &h->st;
    s->army = h->st.army;
    s->color = h->color;
    s->human = h->color == w->human;
    s->spread = 1;
    s->morale_bonus = (int8_t)action_morale_bonus(w, i);
    s->luck_bonus = (int8_t)action_luck_bonus(w, i);
    s->gold = h->color < 6 ? (uint32_t)w->kingdoms[h->color].res[RS_GOLD] : 0;
    s->can_rehire = 1; /* TODO: AI::BattlePlanner's last-hero rule */
}

/* What a battle did to hero i, on side `side` of r. */
static void apply_to_hero(World *w, int i, const BattleResult *r, int side)
{
    Hero *h = &w->heroes[i];
    h->st.army = r->army[side];
    h->st.spell_points = r->spell_points[side];
    if (r->hero_lost[side]) {
        world_remove_hero(w, i);
        return;
    }
    if (r->exp[side])
        herostats_add_experience(&h->st, r->exp[side], &w->seed);
}

int fight(World *w, int hero, const ActionResult *r, BattleResult *out, FightFn fn, void *ctx)
{
    BattleSetup s;
    const ActBattle *ab = &r->battle;
    int tile = ab->tile >= 0 ? ab->tile : world_index(w, w->heroes[hero].x, w->heroes[hero].y);

    memset(&s, 0, sizeof s);
    memset(out, 0, sizeof *out);
    side_from_hero(w, hero, &s.side[0]);
    if (ab->enemy_hero >= 0) {
        side_from_hero(w, ab->enemy_hero, &s.side[1]);
        s.side[1].army = ab->army;
    } else {
        s.side[1].army = ab->army;
        s.side[1].color = ab->castle >= 0 ? w->castles[ab->castle].color : C_NONE;
        s.side[1].spread = 1;
        s.side[1].in_castle = ab->castle >= 0;
    }
    s.ground = (uint16_t)ground_of_terrain(w->map.tiles[tile].terrain);
    s.town = ab->castle >= 0;
    s.difficulty = w->difficulty;
    s.obstacle_seed = w->world_seed + (uint32_t)tile;
    /* TODO: sieges (castles with walls) and the graveyard obstacle set. */

    if (battle_init(&battle, &s, &w->seed, &events) != BATTLE_OK)
        return -1;
    if (fn) {
        if (fn(&battle, out, ctx) != 0)
            return -1;
    } else
        battle_auto(&battle, out, NULL, NULL);

    apply_to_hero(w, hero, out, 0);
    if (ab->enemy_hero >= 0)
        apply_to_hero(w, ab->enemy_hero, out, 1);
    /* Surrender: the gold goes to the other side. */
    if (out->surrender_gold) {
        int payer = (out->res[0] & BR_SURRENDER) ? 0 : 1;
        uint8_t from = s.side[payer].color, to = s.side[1 - payer].color;
        if (from < 6)
            w->kingdoms[from].res[RS_GOLD] -= (int32_t)out->surrender_gold;
        if (to < 6)
            w->kingdoms[to].res[RS_GOLD] += (int32_t)out->surrender_gold;
    }
    return out->winner == 0;
}
