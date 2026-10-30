#include "fight.h"

#include "campaign.h"

#include <string.h>

#include "advmap.h"
#include "castle.h"
#include "ground.h"
#include "heroinfo.h"
#include "mageguild.h"
#include "monster.h"
#include "objinfo.h"

static Battle battle;      /* 4.6 KB: not on the stack */
static BattleEvents events;
static HeroStats captain;  /* the defending castle's captain (BattleSide.hero points here) */

/* Kingdom::isControlHuman: in a hot seat game the defending human commands its side too. */
static int is_human(const World *w, uint8_t color)
{
    return color < 6 && w->kingdoms[color].control == CONTROL_HUMAN;
}

static void side_from_hero(const World *w, int i, BattleSide *s)
{
    const Hero *h = &w->heroes[i];
    s->hero = &h->st;
    s->army = h->st.army;
    s->color = h->color;
    s->human = (uint8_t)is_human(w, h->color);
    s->spread = !(h->st.modes & HM_GROUPED); /* the hero screen's formation */
    s->morale_bonus = (int8_t)action_morale_bonus(w, i);
    s->luck_bonus = (int8_t)action_luck_bonus(w, i);
    s->gold = h->color < 6 ? (uint32_t)w->kingdoms[h->color].res[RS_GOLD] : 0;
    s->can_rehire = 1; /* TODO: AI::BattlePlanner's last-hero rule */
    s->at_sea = (uint8_t)hero_on_boat(w, h);
}

/* Troop::GetStrength. SIMPLIFIED: without the commander's attack and defense (fheroes2's
 * ArmyTroop adds them; it only changes the order of troops of different armies) */
static uint32_t troop_strength(const Troop *t)
{
    Army a;
    army_clear(&a);
    a.t[0] = *t;
    return army_strength(&a);
}

/* AI::OptimizeTroopsOrder without the splitting of weak stacks (SIMPLIFIED): the same monsters
 * merged, melee troops by speed / flying / strength and archers by strength in the slot order
 * fheroes2 uses for the number of archers. */
static void optimize_troops_order(Army *a)
{
    Troop arch[ARMY_SLOTS], oth[ARMY_SLOTS], all[ARMY_SLOTS];
    static const uint8_t orders[8][5] = { { 2, 1, 3, 0, 4 }, { 0, 2, 1, 3, 4 }, { 0, 1, 2, 3, 4 }, { 0, 2, 3, 1, 4 },
                                          { 0, 4, 2, 1, 3 }, { 0, 3, 2, 1, 4 }, { 0, 4, 2, 3, 1 }, { 0, 4, 1, 2, 3 } };
    const uint8_t *order;
    int n = 0, na = 0, no = 0, i, j, k;

    for (i = 0; i < ARMY_SLOTS; i++) { /* MergeSameMonsterTroops */
        if (!troop_is_valid(&a->t[i]))
            continue;
        for (j = 0; j < n && all[j].monster != a->t[i].monster; j++)
            ;
        if (j < n) {
            uint32_t c = (uint32_t)all[j].count + a->t[i].count;
            all[j].count = (uint16_t)(c > 65535 ? 65535 : c);
        } else {
            all[n++] = a->t[i];
        }
    }
    if (n == 0)
        return;
    for (i = 0; i < n; i++) {
        if (monster_is_archer(all[i].monster))
            arch[na++] = all[i];
        else
            oth[no++] = all[i];
    }
    /* ascending sorts (stable insertion sorts): the strongest is taken from the back */
    for (i = 1; i < no; i++)
        for (j = i; j > 0; j--) {
            const MonsterInfo *l = monster_info(oth[j - 1].monster), *r = monster_info(oth[j].monster);
            int fl = (l->flags & MF_FLYING) != 0, fr = (r->flags & MF_FLYING) != 0, less;
            if (l->speed != r->speed)
                less = r->speed < l->speed;
            else if (fl != fr)
                less = fl; /* right.isFlying() */
            else
                less = troop_strength(&oth[j]) < troop_strength(&oth[j - 1]);
            if (!less)
                break;
            {
                Troop t = oth[j];
                oth[j] = oth[j - 1];
                oth[j - 1] = t;
            }
        }
    for (i = 1; i < na; i++)
        for (j = i; j > 0 && troop_strength(&arch[j]) < troop_strength(&arch[j - 1]); j--) {
            Troop t = arch[j];
            arch[j] = arch[j - 1];
            arch[j - 1] = t;
        }
    switch (na) { /* by the number of archers (and melee troops) */
    case 1: order = orders[no == 1 ? 1 : 2]; break;
    case 2: order = orders[no == 3 ? 3 : 4]; break;
    case 3: order = orders[no == 1 ? 4 : 5]; break;
    case 4: order = orders[6]; break;
    case 5: order = orders[7]; break;
    default: order = orders[0]; break;
    }
    army_clear(a);
    for (k = 0; k < ARMY_SLOTS; k++) {
        Troop *t = &a->t[order[k]];
        if (na)
            *t = arch[--na];
        else if (no)
            *t = oth[--no];
        else
            break;
    }
}

/* Army::MergeSameMonsterOnce */
static int merge_same_once(Army *a)
{
    int i, j;

    for (i = 0; i < ARMY_SLOTS; i++)
        for (j = i + 1; j < ARMY_SLOTS; j++)
            if (troop_is_valid(&a->t[i]) && troop_is_valid(&a->t[j]) && a->t[i].monster == a->t[j].monster) {
                uint32_t c = (uint32_t)a->t[i].count + a->t[j].count;
                a->t[i].count = (uint16_t)(c > 65535 ? 65535 : c);
                a->t[j].count = 0;
                a->t[j].monster = MON_UNKNOWN;
                return 1;
            }
    return 0;
}

int fight_arrange_castle_defense(Army *army, Army *garrison, int ai)
{
    int result = 0, i, j, n = 0;
    Troop *g[ARMY_SLOTS];

    if (!ai) { /* the garrison's troops move into the same slots, if those are empty */
        for (i = 0; i < ARMY_SLOTS; i++) {
            if (!troop_is_valid(&garrison->t[i]) || troop_is_valid(&army->t[i]))
                continue;
            army->t[i] = garrison->t[i];
            garrison->t[i].count = 0;
            garrison->t[i].monster = MON_UNKNOWN;
            result = 1;
        }
        return result;
    }
    /* squeeze in as many garrison troops as possible, the strongest first */
    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&garrison->t[i]))
            g[n++] = &garrison->t[i];
    for (i = 1; i < n; i++) /* StrongestTroop (stable here) */
        for (j = i; j > 0 && troop_strength(g[j]) > troop_strength(g[j - 1]); j--) {
            Troop *t = g[j];
            g[j] = g[j - 1];
            g[j - 1] = t;
        }
    for (i = 0; i < n; i++) {
        if (army_add(army, g[i]->monster, g[i]->count) || (merge_same_once(army) && army_add(army, g[i]->monster, g[i]->count))) {
            g[i]->count = 0;
            g[i]->monster = MON_UNKNOWN;
            result = 1;
        }
    }
    if (result) /* AI::Planner::CastlePreBattle */
        optimize_troops_order(army);
    return result;
}

int fight_castle_guest(const World *w, int castle)
{
    const Castle *c = &w->castles[castle];
    return w->hero_at[world_index(w, c->x, c->y)] - 1;
}

void fight_setup(World *w, int hero, const ActBattle *ab, BattleSetup *s)
{
    int tile = ab->tile >= 0 ? ab->tile : world_index(w, w->heroes[hero].x, w->heroes[hero].y);
    Castle *cs = ab->castle >= 0 ? &w->castles[ab->castle] : NULL;

    memset(s, 0, sizeof *s);
    side_from_hero(w, hero, &s->side[0]);
    if (ab->enemy_hero >= 0) {
        Hero *e = &w->heroes[ab->enemy_hero];
        if (cs && fight_castle_guest(w, ab->castle) == ab->enemy_hero) /* Castle::ActionPreBattle */
            fight_arrange_castle_defense(&e->st.army, &cs->army, !is_human(w, e->color));
        side_from_hero(w, ab->enemy_hero, &s->side[1]);
        s->side[1].army = cs ? e->st.army : ab->army;
        s->side[1].in_castle = cs != NULL;
    } else {
        s->side[1].army = ab->army;
        s->side[1].color = cs ? cs->color : C_NONE;
        s->side[1].human = cs ? (uint8_t)is_human(w, cs->color) : 0;
        s->side[1].spread = 1;
        s->side[1].in_castle = cs != NULL;
        if (cs && castle_has_captain(cs)) { /* the castle army's commander, trained in the guild */
            battle_captain_stats(&captain, cs->race, cs->name);
            castle_train_hero(cs, &captain);
            s->side[1].hero = &captain;
            s->side[1].captain = 1;
            s->side[1].gold = cs->color < 6 ? (uint32_t)w->kingdoms[cs->color].res[RS_GOLD] : 0;
        }
    }
    if (cs) { /* the castle's modificators for its defenders (Army::inCastle, HeroBase::inCastle) */
        s->side[1].morale_bonus = (int8_t)(s->side[1].morale_bonus + castle_morale_bonus(cs));
        s->side[1].luck_bonus = (int8_t)(s->side[1].luck_bonus + castle_luck_bonus(cs));
        if (s->side[1].hero)
            s->side[1].power_bonus = (int8_t)castle_power_bonus(cs);
        if (castle_is_castle(cs)) { /* a town has no walls: Arena drops the castle */
            s->siege = 1;
            s->castle_race = cs->race;
            s->castle_buildings = cs->buildings;
            s->castle_count = (uint8_t)castle_count_buildings(cs);
        }
    }
    s->ground = (uint16_t)ground_of_terrain(w->map.tiles[tile].terrain);
    s->town = cs != NULL;
    s->difficulty = w->difficulty;
    s->obstacle_seed = w->world_seed + (uint32_t)tile;
    /* Board::SetCobjObjects: tile.getMainObjectType( false ), the object under a hero too */
    s->graveyard = (w->hero_at[tile] ? w->heroes[w->hero_at[tile] - 1].under : w->types[tile]) == OBJ_GRAVEYARD;
}

static int is_ultimate(unsigned art) /* Artifact::isUltimate */
{
    return art >= ART_ULTIMATE_BOOK && art <= ART_GOLDEN_GOOSE;
}

void fight_transfer_artifacts(HeroStats *winner, HeroStats *loser)
{
    int room = 0, i, n = 0, nu = 0;
    uint8_t *plan[HERO_ARTIFACTS], *ult[HERO_ARTIFACTS];
    for (i = 0; i < HERO_ARTIFACTS; i++)
        room += winner->artifacts[i] == ART_UNKNOWN;
    /* planArtifactTransfer: as many as there is room for, the ultimate ones last */
    for (i = 0; i < HERO_ARTIFACTS && n + nu < room; i++) {
        unsigned art = loser->artifacts[i];
        if (!artifact_is_valid(art) || art == ART_MAGIC_BOOK)
            continue;
        if (is_ultimate(art))
            ult[nu++] = &loser->artifacts[i];
        else
            plan[n++] = &loser->artifacts[i];
    }
    for (i = 0; i < nu; i++)
        plan[n++] = ult[i];
    for (i = 0; i < n; i++) {
        if (!is_ultimate(*plan[i]))
            herostats_add_artifact(winner, *plan[i]);
        *plan[i] = ART_UNKNOWN;
    }
}

/* What a battle did to hero i, on side `side` of r. */
static void apply_to_hero(World *w, int i, const BattleResult *r, int side)
{
    Hero *h = &w->heroes[i];
    h->st.army = r->army[side];
    h->st.spell_points = r->spell_points[side];
    if (r->hero_lost[side]) {
        if (!(r->res[side] & (BR_RETREAT | BR_SURRENDER)))
            campaign_hero_defeated(w, i); /* setEnemyDefeatedAward */
        world_remove_hero(w, i);
        return;
    }
    if (r->exp[side])
        world_hero_add_experience(w, i, r->exp[side]);
}

int fight(World *w, int hero, const ActionResult *r, BattleResult *out, FightFn fn, void *ctx)
{
    BattleSetup s;
    const ActBattle *ab = &r->battle;

    memset(out, 0, sizeof *out);
    fight_setup(w, hero, ab, &s);
    if (battle_init(&battle, &s, &w->seed, &events) != BATTLE_OK)
        return -1;
    if (fn) {
        if (fn(&battle, out, ctx) != 0)
            return -1;
    } else
        battle_auto(&battle, out, NULL, NULL);

    if (ab->enemy_hero >= 0 && out->winner <= 1 && !(out->res[1 - out->winner] & (BR_RETREAT | BR_SURRENDER))) {
        HeroStats *a = &w->heroes[hero].st, *d = &w->heroes[ab->enemy_hero].st;
        if (out->winner == 0)
            fight_transfer_artifacts(a, d);
        else
            fight_transfer_artifacts(d, a);
    }
    if (out->winner <= 1 && (out->winner == 0 || ab->enemy_hero >= 0)) { /* Eagle Eye */
        HeroStats *st = &w->heroes[out->winner == 0 ? hero : ab->enemy_hero].st;
        int k;
        for (k = 0; k < HERO_SPELL_WORDS; k++)
            st->spells[k] |= out->learned[k];
    }
    apply_to_hero(w, hero, out, 0);
    if (ab->enemy_hero >= 0)
        apply_to_hero(w, ab->enemy_hero, out, 1);
    if (ab->castle >= 0) { /* Castle::ActionAfterBattle */
        Castle *cs = &w->castles[ab->castle];
        if (out->winner == 0)
            army_clear(&cs->army); /* the garrison falls with the castle */
        else if (ab->enemy_hero < 0)
            cs->army = out->army[1];
    }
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
