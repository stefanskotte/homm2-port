/* The battle: setup, turn order, commands and the result. Ported from fheroes2
 * (GPL-2.0-or-later): battle/battle_arena.cpp (Arena constructor, Turns, UnitTurn,
 * GetCurrentUnit, CanRetreatOpponent, CanSurrenderOpponent), battle_action.cpp (ApplyAction*,
 * BattleProcess, moveUnit, GetTargetsForDamage, TargetsApplyDamage), battle_army.cpp (Force:
 * placement, surrender cost, experience, necromancy count, syncOriginalArmy), battle_troop.cpp
 * (NewTurn, PostKilledAction, PostAttackAction) and battle_main.cpp (Loader: the result,
 * necromancy).
 *
 * The siege rules (catapult, towers, bridge, Earthquake) are in battle_siege.c; this file
 * calls them from the turn order (Arena::Turns), the movement (moveUnit) and the spell cast.
 *
 * Differences from fheroes2: no Mirror Image; the AI's limit of 50 rounds without deaths is
 * counted per round
 * here (fheroes2 counts on the attacker's turns, which is the same unless the attacker has no
 * unit able to act in a round). */
#include "battle_int.h"

#include <string.h>

#include "rnd.h"

/* --- events --- */

BattleEvent *ev_add(BattleEvents *ev, unsigned type, int unit)
{
    BattleEvent *e;

    if (!ev)
        return NULL;
    if (ev->n >= BATTLE_MAX_EVENTS) {
        ev->lost++;
        return NULL;
    }
    e = &ev->ev[ev->n++];
    memset(e, 0, sizeof *e);
    e->type = (uint8_t)type;
    e->unit = (int8_t)unit;
    e->target = -1;
    e->side = 0xFF;
    return e;
}

/* --- placing units --- */

void unit_lift(Battle *b, int ui)
{
    BattleUnit *u = &b->u[ui];

    if (u->head >= 0 && b->at[u->head] == ui)
        b->at[u->head] = -1;
    if (u->tail >= 0 && b->at[u->tail] == ui)
        b->at[u->tail] = -1;
    b->gen++;
}

void unit_put(Battle *b, int ui)
{
    BattleUnit *u = &b->u[ui];

    if (u->head >= 0)
        b->at[u->head] = (int8_t)ui;
    if (u->tail >= 0)
        b->at[u->tail] = (int8_t)ui;
    b->gen++;
}

void unit_set_pos(Battle *b, int ui, int head, int tail)
{
    BattleUnit *u = &b->u[ui];

    unit_lift(b, ui);
    u->head = (int8_t)head;
    u->tail = (int8_t)tail;
    unit_put(b, ui);
    if (u_wide(u) && head >= 0 && tail >= 0)
        u->reflect = head < tail;
}

void unit_set_reflect(Battle *b, int ui, int reflect)
{
    BattleUnit *u = &b->u[ui];

    if ((int)u->reflect == (reflect != 0))
        return;
    if (u->head >= 0 && u->tail >= 0) { /* Position::Swap */
        int8_t t = u->head;
        u->head = u->tail;
        u->tail = t;
    }
    u->reflect = reflect != 0;
    b->gen++;
}

int unit_rect_x(const BattleUnit *u)
{
    int x = bd_px_x(u->head);

    if (u->tail >= 0 && bd_px_x(u->tail) < x)
        x = bd_px_x(u->tail);
    return x;
}

void unit_face_x(Battle *b, int ui, int x)
{
    int rx = unit_rect_x(&b->u[ui]);

    if (rx != x)
        unit_set_reflect(b, ui, rx > x);
}

void unit_face_default(Battle *b, int ui)
{
    unit_set_reflect(b, ui, b->u[ui].side == 1);
}

static void face_event(Battle *b, int ui, int was, BattleEvents *ev)
{
    if (b->u[ui].reflect != was) {
        BattleEvent *e = ev_add(ev, BE_FACE, ui);
        if (e) {
            e->a = b->u[ui].reflect;
            e->b = b->u[ui].head;
        }
    }
}

/* --- forces --- */

int arena_enemy_side(int side)
{
    return !side;
}

uint32_t force_dead_total(const Battle *b, int side)
{
    uint32_t n = 0;
    int i;

    for (i = 0; i < b->nunits; i++)
        if (b->u[i].side == side)
            n += b->u[i].dead;
    return n;
}

int force_has_monster(const Battle *b, int side, unsigned monster)
{
    int i;

    for (i = 0; i < b->nunits; i++)
        if (b->u[i].side == side && b->u[i].monster == monster)
            return 1;
    return 0;
}

static int force_valid(const Battle *b, int side)
{
    int i;

    for (i = 0; i < b->nunits; i++)
        if (b->u[i].side == side && u_valid(&b->u[i]))
            return 1;
    return 0;
}

/* Force::isValid(false): a troop of the original army is not all dead */
static int force_valid_orig(const Battle *b, int side)
{
    int i;

    for (i = 0; i < b->nunits; i++)
        if (b->u[i].side == side && b->u[i].slot != NO_SLOT && b->u[i].dead < b->u[i].max_count)
            return 1;
    return 0;
}

static int battle_valid(const Battle *b)
{
    return force_valid(b, 0) && force_valid(b, 1) && b->f[0].result == 0 && b->f[1].result == 0;
}

int can_retreat_side(const Battle *b, int side)
{
    return b->f[side].has_hero && !b->f[side].captain && (side == 0 || !b->f[side].in_castle);
}

int can_surrender_side(const Battle *b, int side)
{
    /* CanSurrenderOpponent: a hero (not a captain) to a hero or a captain */
    return b->f[side].has_hero && !b->f[side].captain && b->f[!side].has_hero;
}

uint32_t surrender_cost_side(const Battle *b, int side)
{
    const HeroStats *h = b->f[side].has_hero ? &b->f[side].hero : NULL;
    uint64_t sum = 0;
    SDbl res, half = sd_from_bits(0x3fe0000000000000ull);
    int i;

    for (i = 0; i < b->nunits; i++) {
        const BattleUnit *u = &b->u[i];
        if (u->side != side || u->slot == NO_SLOT || !u_valid(u))
            continue;
        sum += (uint64_t)um(u)->gold * (u->dead > u->max_count ? 0u : (unsigned)(u->max_count - u->dead));
    }
    res = sd_from_u(sum);
    if (h) {
        SDbl mod = half;
        unsigned lvl = herostats_skill_level(h, SK_DIPLOMACY);
        if (herostats_has_artifact(h, ART_STATESMAN_QUILL)) /* mod = 1 * 10 / 100 */
            mod = sd_div_u(sd_mul_u(sd_from_u(1), 10), 100);
        if (lvl > SKL_NONE) {
            static const uint8_t discount[4] = { 0, 40, 30, 20 }; /* GetDiplomacySurrenderCostDiscount */
            mod = sd_scale2(mod, 1);
            mod = sd_mul(mod, sd_div_u(sd_from_u(discount[lvl]), 100));
        }
        res = sd_mul(res, mod);
    }
    return sd_trunc_u32(res) >= 1 ? sd_trunc_u32(sd_add(res, half)) : 1;
}

/* Board::removeDeadUnits / Unit::PostKilledAction */
void units_remove_dead(Battle *b, BattleEvents *ev)
{
    int i;

    for (i = 0; i < b->nunits; i++) {
        BattleUnit *u = &b->u[i];
        if (u->count != 0 || u->head < 0 || b->at[u->head] != i)
            continue;
        u_remove_affection(u, BU_MAGIC);
        u->aff = 0;
        if (u->mirror >= 0) { /* the owner or its image: the other forgets it */
            BattleUnit *m = &b->u[(int)u->mirror];
            if (m->mirror == i) {
                m->mirror = -1;
                m->modes &= ~BU_MIRROR_OWNER;
                m->aff &= ~BU_MIRROR_OWNER;
            }
            u->mirror = -1;
            u->modes &= ~BU_MIRROR_OWNER;
        }
        if (!(u->modes & BU_MIRROR_IMAGE) && !u_has(u, MF_ELEMENTAL))
            u->grave = ++b->grave_seq;
        unit_lift(b, i);
        ev_add(ev, BE_DIED, i);
    }
}

/* --- setup --- */

static int army_morale_mod(const Army *a, const HeroStats *h)
{
    int races[8], nr = 0, i, j, undead = 0, same = 1, first = -1, r = 0;

    for (i = 0; i < ARMY_SLOTS; i++) {
        const Troop *t = &a->t[i];
        int race;
        if (!troop_is_valid(t))
            continue;
        race = monster_info(t->monster)->race;
        for (j = 0; j < nr && races[j] != race; j++)
            ;
        if (j == nr)
            races[nr++] = race;
        if (monster_info(t->monster)->flags & MF_UNDEAD)
            undead = 1;
        if (first < 0)
            first = t->monster;
        else if (t->monster != first)
            same = 0;
    }
    /* TODO castle morale modifiers: the caller adds them in BattleSide.morale_bonus */
    if (h && herostats_has_artifact(h, ART_ARM_MARTYR))
        undead = 1;
    if (nr == 1) {
        if (!undead && !same)
            r++;
    } else if (nr > 2) {
        r -= nr - 2;
    }
    if (undead)
        r--;
    return r;
}

static int clamp3(int v)
{
    return v < -3 ? -3 : v > 3 ? 3 : v;
}

static int unique_art_sum(const HeroStats *h, const uint8_t *arts, int n)
{
    int i, s = 0;

    for (i = 0; i < n; i++)
        s += herostats_has_artifact(h, arts[i]);
    return s;
}

static void setup_force(Battle *b, int side, const BattleSide *s)
{
    BattleForce *f = &b->f[side];
    static const uint8_t morale_arts[] = { ART_MEDAL_VALOR, ART_MEDAL_COURAGE, ART_MEDAL_HONOR, ART_MEDAL_DISTINCTION };
    static const uint8_t luck_arts[] = { ART_RABBIT_FOOT, ART_GOLDEN_HORSESHOE, ART_GAMBLER_LUCKY_COIN, ART_FOUR_LEAF_CLOVER };
    int i;

    f->has_hero = s->hero != NULL;
    f->captain = s->hero != NULL && s->captain;
    f->human = s->human;
    f->color = s->color;
    f->in_castle = s->in_castle;
    f->necro_shrines = s->necro_shrines;
    f->can_rehire = s->can_rehire;
    f->gold = s->gold;
    if (s->hero) {
        const HeroStats *h = s->hero;
        int m, l;
        f->hero = *h;
        f->attack = (uint8_t)herostats_attack(h);
        f->defense = (uint8_t)herostats_defense(h);
        m = herostats_power(h) + s->power_bonus; /* GetPowerModificator: the castle (Storm) */
        f->power = (uint8_t)(m < 1 ? 1 : m > 255 ? 255 : m);
        f->knowledge = (uint8_t)herostats_knowledge(h);
        /* Heroes::getMoraleWithModifiers / getLuckWithModifiers */
        m = (int)herostats_skill_value(h, SK_LEADERSHIP) + s->morale_bonus + army_morale_mod(&s->army, h)
            + unique_art_sum(h, morale_arts, 4) - 2 * herostats_has_artifact(h, ART_FIZBIN_MISFORTUNE);
        l = (int)herostats_skill_value(h, SK_LUCK) + s->luck_bonus + unique_art_sum(h, luck_arts, 4);
        if (s->at_sea && herostats_has_artifact(h, ART_MASTHEAD)) { /* SEA_BATTLE_MORALE/LUCK_BOOST */
            m++;
            l++;
        }
        f->morale = (int8_t)(herostats_has_artifact(h, ART_BATTLE_GARB) ? 3 : clamp3(m));
        f->luck = (int8_t)(herostats_has_artifact(h, ART_BATTLE_GARB) ? 3 : clamp3(l));
    } else {
        f->morale = (int8_t)(army_morale_mod(&s->army, NULL) + s->morale_bonus); /* Army::GetMoraleModificator */
        f->luck = s->luck_bonus;
    }
    /* Force: units in army slot order */
    for (i = 0; i < ARMY_SLOTS && b->nunits < BATTLE_MAX_UNITS; i++) {
        const Troop *t = &s->army.t[i];
        BattleUnit *u;
        int idx, wide;
        if (!troop_is_valid(t))
            continue;
        u = &b->u[b->nunits];
        memset(u, 0, sizeof *u);
        u->monster = t->monster;
        u->side = (uint8_t)side;
        u->slot = (uint8_t)i;
        u->reflect = (uint8_t)side;
        u->mirror = -1;
        wide = u_wide(u);
        idx = s->spread ? i * 22 : 22 + i * 11;
        if (side)
            idx += wide ? 9 : 10;
        else if (wide)
            idx += 1;
        u->head = (int8_t)idx;
        u->tail = (int8_t)(wide ? (side ? idx + 1 : idx - 1) : -1);
        u->count = u->initial = u->max_count = t->count;
        u->hp = (uint32_t)u_monster_hp(u) * t->count;
        u->shots = monster_info(t->monster)->shots;
        unit_put(b, b->nunits);
        b->nunits++;
    }
}

/* --- turn order --- */

/* Arena GetCurrentUnit: the fastest unit able to act (speed > Standing) of each army, in army
 * order on equal speeds; between the armies the faster one, on equal speeds the army that did
 * not act last. */
static int next_unit(const Battle *b)
{
    int best[2] = { -1, -1 }, i, pref;
    unsigned sp[2] = { 0, 0 };

    for (i = 0; i < b->nunits; i++) {
        const BattleUnit *u = &b->u[i];
        unsigned s;
        if (!u_valid(u))
            continue;
        s = u_speed(u);
        if (s > SPD_STANDING && (best[u->side] < 0 || s > sp[u->side])) {
            best[u->side] = i;
            sp[u->side] = s;
        }
    }
    if (best[0] < 0 || best[1] < 0)
        return best[0] >= 0 ? best[0] : best[1];
    if (sp[0] != sp[1])
        return sp[0] > sp[1] ? best[0] : best[1];
    pref = b->last_side == 0 ? 1 : 0; /* GetOppositeColor(last active army); attacker at first */
    return best[pref];
}

static void new_round(Battle *b, BattleEvents *ev)
{
    BattleEvent *e;
    uint32_t dead[2];
    int i, k;

    b->round++;
    e = ev_add(ev, BE_ROUND, -1);
    if (e)
        e->a = (int16_t)b->round;
    b->f[0].cast_this_round = b->f[1].cast_this_round = 0;
    b->siege.cat_acted = b->siege.towers_acted = 0;
    for (i = 0; i < b->nunits; i++) { /* Unit::NewTurn */
        BattleUnit *u = &b->u[i];
        if (u_has(u, MF_HP_REGENERATION))
            u->hp = (uint32_t)u_monster_hp(u) * u->count;
        u->modes &= ~(BU_RETALIATED | BU_MOVED | BU_SKIP | BU_LUCK_GOOD | BU_LUCK_BAD | BU_MORALE_GOOD | BU_MORALE_BAD);
        for (k = 0; k < 32; k++)
            if ((u->aff >> k & 1) && u->dur[k])
                u->dur[k]--;
        for (k = 0; k < 32; k++)
            if ((u->aff >> k & 1) && u->dur[k] == 0) {
                u_remove_affection(u, 1u << k);
                e = ev_add(ev, BE_EXPIRE, i);
                if (e)
                    e->value = 1u << k;
                if ((1u << k) == BU_MIRROR_OWNER && u->mirror >= 0)
                    mirror_destroy(b, u->mirror, ev); /* RedrawActionRemoveMirrorImage */
            }
    }
    /* AI::BattlePlanner::isLimitOfTurnsExceeded bookkeeping */
    dead[0] = force_dead_total(b, 0);
    dead[1] = force_dead_total(b, 1);
    if (b->round == 1 || dead[0] != b->dead_prev[0] || dead[1] != b->dead_prev[1]) {
        b->dead_prev[0] = dead[0];
        b->dead_prev[1] = dead[1];
        b->turns_left = 50; /* MAX_TURNS_WITHOUT_DEATHS */
    } else if (b->turns_left) {
        b->turns_left--;
    }
}

static void finish(Battle *b, BattleEvents *ev)
{
    BattleEvent *e;

    if (!force_valid(b, 0) || (b->f[0].result & (BR_RETREAT | BR_SURRENDER))) {
        b->f[0].result |= BR_LOSS;
        b->f[1].result = force_valid_orig(b, 1) ? BR_WINS : BR_LOSS;
    } else if (!force_valid(b, 1) || (b->f[1].result & (BR_RETREAT | BR_SURRENDER))) {
        b->f[1].result |= BR_LOSS;
        b->f[0].result = force_valid_orig(b, 0) ? BR_WINS : BR_LOSS;
    }
    b->over = 1;
    b->cur = -1;
    e = ev_add(ev, BE_OVER, -1);
    if (e)
        e->side = (b->f[0].result & BR_WINS) ? 0 : (b->f[1].result & BR_WINS) ? 1 : 0xFF;
}

/* Run the turn order until a unit has to act or the battle ends. */
static void advance(Battle *b, BattleEvents *ev)
{
    for (;;) {
        if (!battle_valid(b) || b->round > 2000) {
            if (battle_valid(b)) /* nobody can act any more: the attacker gives up */
                b->f[0].result = BR_RETREAT;
            finish(b, ev);
            return;
        }
        if (b->cur >= 0) {
            BattleUnit *u = &b->u[b->cur];
            if (u_valid(u) && !(u->modes & BU_MOVED) && u_speed(u) > SPD_STANDING) {
                if (u->modes & BU_MORALE_BAD) {
                    u->modes &= ~BU_MORALE_BAD;
                    u->modes |= BU_MOVED;
                    ev_add(ev, BE_MORALE_BAD, b->cur);
                    continue;
                }
                b->last_side = u->side;
                siege_set_passability(b, u); /* Bridge::SetPassability for the acting unit */
                return; /* waiting for its command */
            }
            b->cur = -1;
        }
        b->cur = (int8_t)next_unit(b);
        if (b->siege.active) {
            /* the catapult and the towers act before the unit's turn (Arena::Turns) */
            siege_turn_actions(b, b->cur, ev);
            if (!battle_valid(b))
                continue;
        }
        if (b->cur < 0) { /* nobody left to act: the next round */
            new_round(b, ev);
            continue;
        }
        {
            BattleUnit *u = &b->u[b->cur];
            BattleEvent *e = ev_add(ev, BE_TURN, b->cur);
            if (e)
                e->side = u->side;
            if (u_affected_by_morale(u))
                u_set_random_morale(b, u);
        }
    }
}

int battle_init(Battle *b, const BattleSetup *s, uint32_t *seed, BattleEvents *ev)
{
    uint32_t oseed;
    int i;

    memset(b, 0, sizeof *b);
    if (ev) {
        ev->n = 0;
        ev->lost = 0;
    }
    memset(b->at, -1, sizeof b->at);
    b->cur = -1;
    b->last_side = 0xFF;
    b->gen = 1;
    b->pc[0].unit = b->pc[1].unit = -1;
    b->rng = rnd_next(seed);
    b->ground = s->ground;
    b->town = s->town;
    b->difficulty = s->difficulty;
    b->turns_left = 50;
    for (i = 0; i < 2; i++)
        setup_force(b, i, &s->side[i]);
    if (!force_valid(b, 0) || !force_valid(b, 1))
        return BATTLE_ERR_INVALID;
    if (s->siege) { /* the castle instead of obstacles */
        siege_setup(b, s);
    } else {
        oseed = s->obstacle_seed ? s->obstacle_seed : rnd_next(&b->rng);
        board_obstacles(b, s->ground, s->graveyard, &oseed);
    }
    new_round(b, ev);
    advance(b, ev);
    return BATTLE_OK;
}

/* --- queries --- */

const BattleUnit *battle_current(const Battle *b)
{
    return b->cur >= 0 && !b->over ? &b->u[b->cur] : NULL;
}

static int cur_side(const Battle *b)
{
    return b->cur >= 0 ? u_cur_or_army_side(&b->u[b->cur]) : 0;
}

int battle_current_is_ai(const Battle *b)
{
    const BattleUnit *u = battle_current(b);

    if (!u)
        return 0;
    if (u->modes & BU_BERSERKER)
        return 1;
    return !b->f[u_cur_or_army_side(u)].human;
}

/* --- attacks --- */

/* calculateAttackTarget */
static int attack_target(const Battle *b, int ai, int h, int t, int di)
{
    const BattleUnit *d = &b->u[di];

    if (can_attack_from_cell(b, ai, h)) {
        if (bd_near(h, d->head))
            return d->head;
        if (d->tail >= 0 && bd_near(h, d->tail))
            return d->tail;
    }
    if (t >= 0 && can_attack_from_cell(b, ai, t)) {
        if (bd_near(t, d->head))
            return d->head;
        if (d->tail >= 0 && bd_near(t, d->tail))
            return d->tail;
    }
    return d->head;
}

/* calculateAttackDirection */
static unsigned attack_direction(const Battle *b, int ai, int h, int t, int tgt)
{
    if (can_attack_from_cell(b, ai, h) && bd_near(h, tgt))
        return bd_direction(h, tgt);
    if (t >= 0 && can_attack_from_cell(b, ai, t) && bd_near(t, tgt))
        return bd_direction(t, tgt);
    return BD_UNKNOWN;
}

static int check_move(const Battle *b, int ui, int dst)
{
    int h, t;

    if (b->u[ui].head == dst)
        return 0;
    if (!pos_reachable(b, ui, dst, -1, &h, &t))
        return 0;
    return h == dst;
}

/* ApplyActionAttack checkParameters */
static int attack_ok(const Battle *b, int ai, int di, int dst, int tgt, int dir)
{
    const BattleUnit *a, *d;
    int h, t, idx;
    unsigned cd;

    if (ai < 0 || di < 0 || ai >= b->nunits || di >= b->nunits)
        return 0;
    a = &b->u[ai];
    d = &b->u[di];
    if (!u_valid(a) || !u_valid(d) || (a->modes & BU_MOVED) || u_cur_side(a) == d->side)
        return 0;
    if (dst != -1 && !check_move(b, ai, dst))
        return 0;
    if (u_archer(a) && !u_hand_fighting(b, a)) {
        if (dst != -1)
            return 0;
        if (tgt < 0)
            tgt = attack_target(b, ai, a->head, a->tail, di);
        cd = dir < 0 ? attack_direction(b, ai, a->head, a->tail, tgt) : (unsigned)dir;
        return (d->head == tgt || d->tail == tgt) && cd == BD_UNKNOWN;
    }
    if (dst == -1) {
        h = a->head;
        t = a->tail;
    } else if (!pos_reachable(b, ai, dst, -1, &h, &t)) {
        return 0;
    }
    if (tgt < 0)
        tgt = attack_target(b, ai, h, t, di);
    cd = dir < 0 ? attack_direction(b, ai, h, t, tgt) : (unsigned)dir;
    if (d->head != tgt && d->tail != tgt)
        return 0;
    if (cd == BD_UNKNOWN)
        return 0;
    idx = bd_neighbour(tgt, bd_reflect(cd));
    if (idx < 0 || (idx != h && idx != t))
        return 0;
    return can_attack_from_cell(b, ai, idx);
}

/* The drawbridge during a walk (moveUnit without an interface): step by step it is lowered
 * when the unit needs it (Bridge::NeedDown) and raised once 49/50 are free again (AllowUp).
 * Records the changes (step numbers, states) and leaves the unit where it was. */
static int bridge_walk(Battle *b, int ui, const int8_t *path, int n, int8_t *steps, uint8_t *states)
{
    BattleUnit *u = &b->u[ui];
    int h0 = u->head, t0 = u->tail, k, m = 0;

    for (k = 0; k < n && m < 8; k++) {
        int idx = path[k];
        if (siege_bridge_need_down(b, u, idx)) {
            b->siege.bridge = BRIDGE_DOWN;
            steps[m] = (int8_t)k, states[m++] = BRIDGE_DOWN;
        }
        if (u_wide(u) && u->tail == idx) { /* SetReflection( !isReflect ): turn around */
            unit_set_pos(b, ui, u->tail, u->head);
        } else {
            int tl = -1;
            if (u_wide(u))
                tl = bd_neighbour(idx, u->reflect ? BD_RIGHT : BD_LEFT);
            unit_set_pos(b, ui, idx, tl);
        }
        if (m < 8 && siege_bridge_allow_up(b)) {
            b->siege.bridge = BRIDGE_UP;
            steps[m] = (int8_t)(k + 1), states[m++] = BRIDGE_UP;
        }
    }
    unit_set_pos(b, ui, h0, t0);
    return m;
}

static void bridge_events(Battle *b, int ui, const int8_t *steps, const uint8_t *states, int m, int down, BattleEvents *ev)
{
    int k;

    for (k = 0; k < m; k++)
        if ((states[k] == BRIDGE_DOWN) == down)
            siege_bridge_move(b, ui, states[k], steps[k], ev);
}

static void move_unit(Battle *b, int ui, int dst, BattleEvents *ev)
{
    BattleUnit *u = &b->u[ui];
    int h, t, fh, ft, was, nb = 0;
    int8_t bsteps[8];
    uint8_t bstates[8], bridge0 = b->siege.bridge, bridge1 = bridge0;
    BattleEvent *e;

    if (dst < 0 || !pos_reachable(b, ui, dst, -1, &h, &t))
        return;
    if (u_flying(u)) {
        int px = bd_px_x(h);
        if (t >= 0 && bd_px_x(t) < px)
            px = bd_px_x(t);
        unit_face_x(b, ui, px);
        if (t >= 0 && (int)u->reflect != (h < t)) { /* Position::Swap */
            int x = h;
            h = t;
            t = x;
        }
        fh = h;
        ft = t;
        if (b->siege.active && (siege_bridge_need_down(b, u, fh) || (u_wide(u) && siege_bridge_need_down(b, u, ft))))
            siege_bridge_move(b, ui, BRIDGE_DOWN, 0, ev); /* lowered for the landing */
        e = ev_add(ev, BE_FLY, ui);
        if (e) {
            e->a = (int16_t)fh;
            e->b = (int16_t)ft;
        }
        unit_set_pos(b, ui, fh, ft);
        if (siege_bridge_allow_up(b))
            siege_bridge_move(b, ui, BRIDGE_UP, 1, ev);
    } else {
        int8_t path[BATTLE_MAX_PATH];
        int n = bpath_build(b, ui, h, t, path), initial = u->head;
        if (n == 0)
            return;
        if (u_wide(u)) {
            int dh = path[n - 1], dt = n > 1 ? path[n - 2] : initial;
            int refl = bd_right_side(bd_direction(dh, dt));
            fh = dh;
            ft = bd_neighbour(dh, refl ? BD_RIGHT : BD_LEFT);
        } else {
            fh = path[n - 1];
            ft = -1;
        }
        if (b->siege.active && b->siege.bridge != BRIDGE_DESTROYED) {
            nb = bridge_walk(b, ui, path, n, bsteps, bstates);
            bridge1 = b->siege.bridge;
            b->siege.bridge = bridge0; /* the events set it again */
            bridge_events(b, ui, bsteps, bstates, nb, 1, ev);
        }
        e = ev_add(ev, BE_MOVE, ui);
        if (e) {
            e->npath = (uint8_t)n;
            memcpy(e->path, path, (size_t)n);
            e->a = (int16_t)fh;
            e->b = (int16_t)ft;
        }
        if (nb) {
            unit_set_pos(b, ui, fh, ft);
            bridge_events(b, ui, bsteps, bstates, nb, 0, ev);
            b->siege.bridge = bridge1;
        }
    }
    unit_set_pos(b, ui, fh, ft);
    was = u->reflect;
    unit_face_default(b, ui);
    face_event(b, ui, was, ev);
}

/* directionIsValidForAttack: a wide unit attacks from its head */
static int dir_ok_for_attack(const BattleUnit *u, int tgt, unsigned dir)
{
    return bd_neighbour(tgt, bd_reflect(dir)) == u->head;
}

typedef struct {
    int8_t unit;
    uint32_t damage, killed;
} DamageTarget;

static void monster_spell(Battle *b, int ai, DamageTarget *t, int n, BattleEvents *ev)
{
    unsigned spell, pct;
    int8_t cand[BATTLE_MAX_UNITS];
    int nc = 0, i, ti;
    BattleEvent *e;

    if (!u_spell_caster(&b->u[ai], &spell, &pct))
        return;
    if (rnd_range(&b->rng, 1, 100) > pct) /* Unit::GetSpellMagic */
        return;
    for (i = 0; i < n; i++) {
        const BattleUnit *d = &b->u[(int)t[i].unit];
        if (u_valid(d) && u_allow_spell(b, d, spell, -1, 0))
            cand[nc++] = t[i].unit;
    }
    if (nc == 0)
        return;
    ti = nc > 1 ? cand[rnd_range(&b->rng, 0, (uint32_t)nc - 1)] : cand[0];
    if (spell == SPELL_DISPEL && !(b->u[ti].modes & BU_GOOD_MAGIC))
        return;
    e = ev_add(ev, BE_SPELL, ai);
    if (e) {
        e->a = (int16_t)spell;
        e->b = b->u[ti].head;
        e->target = (int8_t)ti;
        e->side = b->u[ai].side;
    }
    if (spell == SPELL_DISPEL) {
        u_remove_affection(&b->u[ti], BU_GOOD_MAGIC);
        e = ev_add(ev, BE_SPELL_APPLY, ti);
        if (e) {
            e->a = (int16_t)spell;
            e->value = b->u[ti].modes;
        }
    } else {
        SpellTarget st;
        st.unit = (int8_t)ti;
        st.resist = 0;
        st.damage = st.killed = 0;
        spell_apply_unit(b, ti, spell, -1, &st, ev);
    }
}

/* Arena::BattleProcess: one strike of ai at di (and the targets around). */
static void battle_process(Battle *b, int ai, int di, int tgt, int dir, unsigned flags, BattleEvents *ev)
{
    BattleUnit *a = &b->u[ai], *d = &b->u[di];
    DamageTarget t[BATTLE_MAX_UNITS];
    uint8_t seen[BATTLE_MAX_UNITS];
    int n = 0, i, wa = a->reflect, wd = d->reflect;
    unsigned cd;
    BattleEvent *e;

    if (tgt < 0)
        tgt = attack_target(b, ai, a->head, a->tail, di);
    cd = dir < 0 ? attack_direction(b, ai, a->head, a->tail, tgt) : (unsigned)dir;
    if (cd != BD_UNKNOWN) {
        if (u_wide(a)) {
            if (!dir_ok_for_attack(a, tgt, cd))
                unit_set_reflect(b, ai, !a->reflect);
        } else {
            unit_face_x(b, ai, bd_px_x(tgt));
        }
        if (!u_has(a, MF_NO_ENEMY_RETALIATION) && u_retaliation_allowed(d)) {
            int rt = attack_target(b, di, d->head, d->tail, ai);
            unsigned rd = attack_direction(b, di, d->head, d->tail, rt);
            if (u_wide(d)) {
                if (!dir_ok_for_attack(d, rt, rd))
                    unit_set_reflect(b, di, !d->reflect);
            } else {
                unit_face_x(b, di, bd_px_x(rt));
            }
        }
    } else {
        unit_face_x(b, ai, unit_rect_x(d));
    }
    face_event(b, ai, wa, ev);
    face_event(b, di, wd, ev);

    u_set_random_luck(b, a);
    if (a->modes & (BU_LUCK_GOOD | BU_LUCK_BAD))
        ev_add(ev, (a->modes & BU_LUCK_GOOD) ? BE_LUCK_GOOD : BE_LUCK_BAD, ai);
    e = ev_add(ev, BE_ATTACK, ai);
    if (e) {
        e->target = (int8_t)di;
        e->a = (int16_t)tgt;
        e->b = (int16_t)cd;
        e->flags = (uint8_t)(flags | (cd == BD_UNKNOWN ? BEF_RANGED : 0));
        e->side = a->side;
    }

    /* Arena::GetTargetsForDamage */
    memset(seen, 0, sizeof seen);
    t[0].unit = (int8_t)di;
    t[0].damage = u_get_damage(b, a, d);
    t[0].killed = 0;
    if (u_has(a, MF_ENEMY_HALVING)) {
        uint32_t halving = (uint32_t)(d->count / 2 + d->count % 2) * u_monster_hp(d);
        if (halving > t[0].damage && rnd_range(&b->rng, 1, 100) <= 10) { /* Genie: 10% */
            t[0].damage = halving < d->hp ? halving : d->hp;
            e = ev_add(ev, BE_HALVING, ai);
            if (e)
                e->target = (int8_t)di;
        }
    }
    n = 1;
    seen[di] = 1;
    if (u_has(a, MF_TWO_CELL_MELEE_ATTACK)) {
        int c = bd_neighbour(tgt, cd);
        int o = c >= 0 ? b->at[c] : -1;
        if (o >= 0 && !seen[o]) {
            seen[o] = 1;
            t[n].unit = (int8_t)o;
            t[n].damage = u_get_damage(b, a, &b->u[o]);
            t[n].killed = 0;
            n++;
        }
    } else if (u_has(a, MF_ALL_ADJACENT_CELL_MELEE_ATTACK)) {
        int8_t around[8];
        int m = pos_around(a->head, a->tail, around), cs = u_cur_side(a);
        for (i = 0; i < m; i++) {
            int o = b->at[(int)around[i]];
            if (o >= 0 && b->u[o].side != cs && !seen[o]) {
                seen[o] = 1;
                t[n].unit = (int8_t)o;
                t[n].damage = u_get_damage(b, a, &b->u[o]);
                t[n].killed = 0;
                n++;
            }
        }
    } else if (u_has(a, MF_AREA_SHOT) && !u_hand_fighting2(a, d)) {
        int8_t around[6];
        int m = bd_around(tgt, around);
        for (i = 0; i < m; i++) {
            int o = b->at[(int)around[i]];
            if (o >= 0 && !seen[o]) {
                seen[o] = 1;
                t[n].unit = (int8_t)o;
                t[n].damage = u_get_damage(b, a, &b->u[o]);
                t[n].killed = 0;
                n++;
            }
        }
    }

    /* TargetsApplyDamage */
    for (i = 0; i < n; i++) {
        BattleUnit *v = &b->u[(int)t[i].unit];
        int alive = v->count > 0;
        uint32_t res = 0;
        t[i].killed = u_apply_damage_raw(b, t[i].unit, t[i].damage);
        if (t[i].killed) {
            if (u_has(a, MF_SOUL_EATER))
                res = u_resurrect(a, t[i].killed * u_monster_hp(a), 1, 0);
            else if (u_has(a, MF_HP_DRAIN))
                res = u_resurrect(a, t[i].killed * u_monster_hp(v), 0, 0);
        }
        e = alive ? ev_add(ev, BE_DAMAGE, t[i].unit) : NULL; /* already dead: nothing to show */
        if (e) {
            e->target = (int8_t)ai;
            e->value = t[i].damage;
            e->value2 = t[i].killed;
            if (alive && v->count == 0)
                e->flags |= BEF_DIED;
        }
        if (res) {
            e = ev_add(ev, BE_DRAIN, ai);
            if (e)
                e->value2 = res;
        }
    }

    monster_spell(b, ai, t, n, ev);

    /* PostAttackAction */
    if (u_archer(a) && !u_hand_fighting2(a, d)) {
        const HeroStats *h = u_commander(b, a);
        if ((!h || !herostats_has_artifact(h, ART_AMMO_CART)) && a->shots)
            a->shots--;
    }
    a->modes &= ~(BU_LUCK_GOOD | BU_LUCK_BAD);
}

static int do_attack(Battle *b, const BattleCommand *c, BattleEvents *ev)
{
    int ai = b->cur, di = c->target, hand, dbl, wa, wd;
    BattleUnit *a, *d;

    if (!attack_ok(b, ai, di, c->cell, c->tcell, c->dir))
        return BATTLE_ERR_INVALID;
    a = &b->u[ai];
    d = &b->u[di];
    move_unit(b, ai, c->cell, ev);
    hand = u_hand_fighting2(a, d);
    dbl = u_double_attack(b, a);
    d->blind_ret = (d->modes & BU_BLIND) != 0;
    battle_process(b, ai, di, c->tcell, c->dir, 0, ev);
    if (u_valid(d)) {
        if (hand && !u_has(a, MF_NO_ENEMY_RETALIATION) && u_retaliation_allowed(d)) {
            battle_process(b, di, ai, -1, -1, BEF_RETALIATION, ev);
            if (!u_has(d, MF_UNLIMITED_RETALIATION))
                d->modes |= BU_RETALIATED;
        }
        if (dbl && u_valid(a) && !u_immovable(a))
            battle_process(b, ai, di, c->tcell, c->dir, BEF_DOUBLE, ev);
    }
    d->blind_ret = 0;
    u_remove_affection(a, BU_BERSERKER | BU_HYPNOTIZE);
    wa = a->reflect;
    wd = d->reflect;
    if (u_valid(a))
        unit_face_default(b, ai);
    if (u_valid(d))
        unit_face_default(b, di);
    face_event(b, ai, wa, ev);
    face_event(b, di, wd, ev);
    a->modes |= BU_MOVED;
    return BATTLE_OK;
}

/* --- spells --- */

int battle_can_cast(const Battle *b, unsigned spell, int cell)
{
    int side = cur_side(b), o;

    if (b->over || b->cur < 0 || spell >= SPELL_COUNT || !sp_has(spell, SPF_COMBAT))
        return 0;
    if (!hero_knows_spell(b, side, spell) || b->f[side].hero.spell_points < spell_cost(spell, &b->f[side].hero))
        return 0;
    if (spell_disabled(b, side, spell))
        return 0;
    if (cell < 0 || sp_has(spell, SPF_NOFOCUS))
        return 1;
    if (!bd_valid(cell))
        return 0;
    o = b->at[cell];
    if (spell == SPELL_TELEPORT)
        return o >= 0 && u_allow_spell(b, &b->u[o], spell, side, 0);
    if (sp_has(spell, SPF_SINGLE))
        return (o >= 0 && u_allow_spell(b, &b->u[o], spell, side, 0)) || (o < 0 && grave_can_resurrect(b, cell, spell, side));
    if (spell == SPELL_CHAINLIGHTNING)
        return o >= 0;
    return 1; /* area spells: any cell */
}

static int do_cast(Battle *b, const BattleCommand *c, BattleEvents *ev)
{
    int side = cur_side(b);
    unsigned spell = c->spell;
    BattleForce *f = &b->f[side];
    BattleEvent *e;

    if (!battle_can_cast(b, spell, sp_has(spell, SPF_NOFOCUS) ? -1 : c->cell))
        return BATTLE_ERR_INVALID;
    if (!sp_has(spell, SPF_NOFOCUS) && !bd_valid(c->cell))
        return BATTLE_ERR_INVALID;
    if (spell == SPELL_TELEPORT) {
        int ui = b->at[(int)c->cell], h, t;
        if (ui < 0 || !bd_valid(c->dest) || !pos_get(b, ui, c->dest, &h, &t))
            return BATTLE_ERR_INVALID;
        e = ev_add(ev, BE_SPELL, -1);
        if (e) {
            e->a = (int16_t)spell;
            e->b = c->cell;
            e->side = (uint8_t)side;
        }
        unit_set_pos(b, ui, h, t);
        e = ev_add(ev, BE_TELEPORT, ui);
        if (e) {
            e->a = (int16_t)h;
            e->b = (int16_t)t;
        }
    } else {
        e = ev_add(ev, BE_SPELL, -1);
        if (e) {
            e->a = (int16_t)spell;
            e->b = sp_has(spell, SPF_NOFOCUS) ? -1 : c->cell;
            e->side = (uint8_t)side;
        }
        if (spell == SPELL_EARTHQUAKE) {
            siege_earthquake(b, side, ev); /* _applyActionSpellEarthquake */
        } else if (sp_has(spell, SPF_SUMMON)) {
            if (spell_summon(b, side, spell, ev) != BATTLE_OK)
                return BATTLE_ERR_INVALID;
        } else if (spell == SPELL_MIRRORIMAGE) {
            if (spell_mirror(b, side, c->cell, ev) != BATTLE_OK)
                return BATTLE_ERR_INVALID;
        } else {
            SpellTarget t[BATTLE_MAX_UNITS];
            int n = spell_targets(b, side, spell, sp_has(spell, SPF_NOFOCUS) ? -1 : c->cell, 1, t);
            spell_apply(b, side, spell, c->cell, t, n, ev);
        }
    }
    f->cast_this_round = 1;
    {
        unsigned cost = spell_cost(spell, &f->hero);
        f->hero.spell_points = (uint16_t)(f->hero.spell_points > cost ? f->hero.spell_points - cost : 0);
    }
    b->used_spells[spell / 32] |= 1u << (spell % 32);
    return BATTLE_OK;
}

static int do_retreat(Battle *b, BattleEvents *ev)
{
    int side = cur_side(b);
    BattleEvent *e;

    if (!can_retreat_side(b, side))
        return BATTLE_ERR_INVALID;
    b->f[side].result = BR_RETREAT;
    e = ev_add(ev, BE_RETREAT, -1);
    if (e)
        e->side = (uint8_t)side;
    return BATTLE_OK;
}

static int do_surrender(Battle *b, BattleEvents *ev)
{
    int side = cur_side(b);
    uint32_t cost;
    BattleEvent *e;

    if (!can_surrender_side(b, side))
        return BATTLE_ERR_INVALID;
    cost = surrender_cost_side(b, side);
    if (cost > b->f[side].gold)
        return BATTLE_ERR_INVALID;
    b->f[side].result = BR_SURRENDER;
    b->surrender_gold = cost;
    e = ev_add(ev, BE_SURRENDER, -1);
    if (e) {
        e->side = (uint8_t)side;
        e->value = cost;
    }
    return BATTLE_OK;
}

static int apply_one(Battle *b, unsigned type, const BattleCommand *c, BattleEvents *ev)
{
    BattleUnit *u = &b->u[b->cur];

    switch (type) {
    case BC_MOVE:
        if (!u_valid(u) || (u->modes & BU_MOVED) || !bd_valid(c->cell) || !check_move(b, b->cur, c->cell))
            return BATTLE_ERR_INVALID;
        move_unit(b, b->cur, c->cell, ev);
        u->modes |= BU_MOVED;
        return BATTLE_OK;
    case BC_ATTACK:
        return do_attack(b, c, ev);
    case BC_SKIP:
        if (!u_valid(u) || (u->modes & BU_MOVED))
            return BATTLE_ERR_INVALID;
        u->modes |= BU_SKIP | BU_MOVED;
        ev_add(ev, BE_SKIP, b->cur);
        return BATTLE_OK;
    case BC_CAST:
        return do_cast(b, c, ev);
    case BC_RETREAT:
        return do_retreat(b, ev);
    case BC_SURRENDER:
        return do_surrender(b, ev);
    default:
        return BATTLE_ERR_INVALID;
    }
}

/* after each action (Arena::UnitTurn) */
static int after_action(Battle *b, BattleEvents *ev)
{
    BattleUnit *u;

    units_remove_dead(b, ev);
    if (!battle_valid(b))
        return 0;
    u = &b->u[b->cur];
    if ((u->modes & (BU_MOVED | BU_MORALE_GOOD)) == (BU_MOVED | BU_MORALE_GOOD) && !(u->modes & BU_SKIP)
        && u_speed2(u, 0, 1) > SPD_STANDING) {
        u->modes &= ~(BU_MOVED | BU_MORALE_GOOD);
        ev_add(ev, BE_MORALE_GOOD, b->cur);
    }
    return 1;
}

int battle_command(Battle *b, const BattleCommand *cmd, BattleEvents *ev)
{
    int r;

    if (ev) {
        ev->n = 0;
        ev->lost = 0;
    }
    if (b->over || b->cur < 0)
        return BATTLE_ERR_OVER;
    r = apply_one(b, cmd->type, cmd, ev);
    if (r != BATTLE_OK)
        return r;
    if (after_action(b, ev) && (cmd->then == BC_RETREAT || cmd->then == BC_SURRENDER)) {
        if (apply_one(b, cmd->then, cmd, ev) == BATTLE_OK)
            after_action(b, ev);
    }
    advance(b, ev);
    return BATTLE_OK;
}

/* --- UI helpers --- */

int battle_reachable(const Battle *b, uint8_t cells[BATTLE_CELLS])
{
    const BattleUnit *u = battle_current(b);
    int c, n = 0, h, t, shoot;

    memset(cells, 0, BATTLE_CELLS);
    if (!u)
        return 0;
    shoot = u_archer(u) && !u_hand_fighting(b, u);
    for (c = 0; c < BATTLE_CELLS; c++) {
        int o = b->at[c];
        if (o == b->cur) {
            cells[c] |= BRC_SELF;
            continue;
        }
        if (o < 0) {
            if (pos_reachable(b, b->cur, c, -1, &h, &t)) {
                cells[c] |= BRC_MOVE;
                n++;
            }
        } else if (b->u[o].side != u_cur_side(u)) {
            if (shoot || battle_attack_dirs(b, c))
                cells[c] |= BRC_ATTACK;
        }
    }
    return n;
}

int battle_move_head(const Battle *b, int cell)
{
    int h, t;

    if (!battle_current(b) || !pos_reachable(b, b->cur, cell, -1, &h, &t) || h == b->u[b->cur].head)
        return -1;
    return h;
}

static unsigned cell_to_attack_dir(unsigned d)
{
    switch (d) {
    case BD_TOP_LEFT: return BA_TOP_LEFT;
    case BD_TOP_RIGHT: return BA_TOP_RIGHT;
    case BD_RIGHT: return BA_RIGHT;
    case BD_BOTTOM_RIGHT: return BA_BOTTOM_RIGHT;
    case BD_BOTTOM_LEFT: return BA_BOTTOM_LEFT;
    case BD_LEFT: return BA_LEFT;
    default: return BA_UNKNOWN;
    }
}

/* getAttackingCellDirectionForAttackDirection */
static unsigned attacking_cell_dir(const BattleUnit *u, unsigned ad)
{
    switch (ad) {
    case BA_TOP: return u->reflect ? BD_TOP_LEFT : BD_TOP_RIGHT;
    case BA_BOTTOM: return u->reflect ? BD_BOTTOM_LEFT : BD_BOTTOM_RIGHT;
    case BA_TOP_LEFT: return BD_TOP_LEFT;
    case BA_TOP_RIGHT: return BD_TOP_RIGHT;
    case BA_RIGHT: return BD_RIGHT;
    case BA_BOTTOM_RIGHT: return BD_BOTTOM_RIGHT;
    case BA_BOTTOM_LEFT: return BD_BOTTOM_LEFT;
    case BA_LEFT: return BD_LEFT;
    case BA_CENTER: return BD_CENTER;
    default: return BD_UNKNOWN;
    }
}

unsigned battle_attack_dirs(const Battle *b, int cell)
{
    static const uint8_t dirs[6] = { BD_BOTTOM_RIGHT, BD_BOTTOM_LEFT, BD_RIGHT, BD_TOP_RIGHT, BD_TOP_LEFT, BD_LEFT };
    const BattleUnit *u = battle_current(b);
    unsigned r = 0;
    int i, o, h, t;

    if (!u || !bd_valid(cell) || (o = b->at[cell]) < 0 || b->u[o].side == u_cur_side(u))
        return 0;
    if (u_archer(u) && !u_hand_fighting(b, u))
        return 0;
    for (i = 0; i < 6; i++)
        if (bd_dir_valid(cell, dirs[i]) && can_attack_from_cell(b, b->cur, bd_neighbour(cell, dirs[i])))
            r |= cell_to_attack_dir(dirs[i]);
    if (u_wide(u)) {
        unsigned td = u->reflect ? BD_TOP_LEFT : BD_TOP_RIGHT, bdir = u->reflect ? BD_BOTTOM_LEFT : BD_BOTTOM_RIGHT;
        int dst = bd_neighbour(cell, td);
        if (bd_dir_valid(cell, BD_TOP_LEFT) && bd_dir_valid(cell, BD_TOP_RIGHT)
            && pos_reachable(b, b->cur, dst, -1, &h, &t) && h == dst)
            r |= BA_TOP;
        dst = bd_neighbour(cell, bdir);
        if (bd_dir_valid(cell, BD_BOTTOM_LEFT) && bd_dir_valid(cell, BD_BOTTOM_RIGHT)
            && pos_reachable(b, b->cur, dst, -1, &h, &t) && h == dst)
            r |= BA_BOTTOM;
    }
    return r;
}

int battle_attack_command(const Battle *b, int cell, unsigned dir, BattleCommand *out)
{
    const BattleUnit *u = battle_current(b);
    int o, h, t;
    unsigned acd;

    memset(out, 0, sizeof *out);
    out->type = BC_ATTACK;
    out->cell = out->tcell = out->dest = -1;
    out->dir = -1;
    if (!u || !bd_valid(cell) || (o = b->at[cell]) < 0)
        return 0;
    out->target = (int8_t)o;
    if (u_archer(u) && !u_hand_fighting(b, u)) {
        out->tcell = (int8_t)cell;
        out->dir = BD_UNKNOWN;
        return attack_ok(b, b->cur, o, -1, cell, BD_UNKNOWN);
    }
    if (!(battle_attack_dirs(b, cell) & dir))
        return 0;
    acd = attacking_cell_dir(u, dir);
    if (!bd_dir_valid(cell, acd) || acd == BD_CENTER)
        return 0;
    {
        int aci = bd_neighbour(cell, acd);
        if (!pos_reachable(b, b->cur, aci, -1, &h, &t))
            return 0;
        if (u_wide(u)) { /* calculateAttackPosition */
            int tail_attack = u->reflect ? (dir == BA_TOP_LEFT || dir == BA_BOTTOM_LEFT)
                                         : (dir == BA_TOP_RIGHT || dir == BA_BOTTOM_RIGHT);
            unsigned adj = u->reflect ? BD_LEFT : BD_RIGHT;
            int ah, at;
            if (tail_attack && t != aci && bd_dir_valid(aci, adj)
                && pos_reachable(b, b->cur, bd_neighbour(aci, adj), -1, &ah, &at) && at == aci) {
                h = ah;
                t = at;
            }
        }
        out->cell = (int8_t)(h == u->head ? -1 : h);
        out->tcell = (int8_t)cell;
        out->dir = (int8_t)bd_reflect(acd);
    }
    return attack_ok(b, b->cur, o, out->cell, out->tcell, out->dir);
}

uint32_t battle_surrender_cost(const Battle *b)
{
    int side = cur_side(b);

    return b->cur >= 0 && can_surrender_side(b, side) ? surrender_cost_side(b, side) : 0;
}

int battle_can_retreat(const Battle *b)
{
    return b->cur >= 0 && can_retreat_side(b, cur_side(b));
}

/* --- result --- */

int battle_over(const Battle *b, BattleResult *r)
{
    int s, i, w;

    if (!b->over)
        return 0;
    if (!r)
        return 1;
    memset(r, 0, sizeof *r);
    r->res[0] = b->f[0].result;
    r->res[1] = b->f[1].result;
    w = (r->res[0] & BR_WINS) ? 0 : (r->res[1] & BR_WINS) ? 1 : -1;
    r->winner = (uint8_t)(w < 0 ? 0xFF : w);
    for (s = 0; s < 2; s++) {
        uint32_t exp = 0;
        for (i = 0; i < b->nunits; i++) { /* calculateExperienceBasedOnLosses of the enemy */
            const BattleUnit *u = &b->u[i];
            if (u->side == s || u->slot == NO_SLOT)
                continue;
            exp += u_monster_hp(u) * (uint32_t)(u->initial < u->dead ? u->initial : u->dead);
        }
        if (b->f[!s].has_hero && !b->f[!s].captain && !(b->f[!s].result & (BR_RETREAT | BR_SURRENDER)))
            exp += 500; /* a defeated hero (isHeroes: not a captain) */
        if (s == 0 && b->town)
            exp += 500;
        r->exp[s] = exp;
        r->spell_points[s] = b->f[s].has_hero ? b->f[s].hero.spell_points : 0;
        r->hero_lost[s] = b->f[s].has_hero && !b->f[s].captain && (b->f[s].result & BR_LOSS)
                          && !(b->f[s].result & (BR_RETREAT | BR_SURRENDER));
    }
    /* Force::syncOriginalArmy */
    for (i = 0; i < b->nunits; i++) {
        const BattleUnit *u = &b->u[i];
        unsigned left;
        if (u->slot == NO_SLOT)
            continue;
        left = u->dead >= u->max_count ? 0u : (unsigned)(u->max_count - u->dead);
        if (left) {
            r->army[u->side].t[u->slot].monster = u->monster;
            r->army[u->side].t[u->slot].count = (uint16_t)left;
        }
        r->killed[u->side][u->slot] = (uint16_t)(u->initial > left ? u->initial - left : 0);
    }
    s = (r->res[0] & BR_LOSS) ? 0 : (r->res[1] & BR_LOSS) ? 1 : -1;
    if (s >= 0)
        for (i = 0; i < b->nunits; i++)
            if (b->u[i].side == s)
                r->necro_dead += b->u[i].initial < b->u[i].dead ? b->u[i].initial : b->u[i].dead;
    /* necromancySkillAction */
    if (w >= 0 && b->f[w].has_hero && herostats_skill_level(&b->f[w].hero, SK_NECROMANCY) && r->necro_dead) {
        Army *a = &r->army[w];
        int full = army_troop_count(a) == ARMY_SLOTS, has = 0;
        for (i = 0; i < ARMY_SLOTS; i++)
            has |= troop_is_valid(&a->t[i]) && a->t[i].monster == MON_SKELETON;
        if (!full || has) {
            unsigned bonus = b->f[w].necro_shrines + herostats_has_artifact(&b->f[w].hero, ART_SPADE_NECROMANCY);
            uint32_t pct = herostats_skill_value(&b->f[w].hero, SK_NECROMANCY) + 10u * (bonus > 7 ? 7 : bonus), n;
            if (pct > 100)
                pct = 100;
            n = r->necro_dead * pct / 100;
            r->raised = (uint16_t)(n < 1 ? 1 : n > 0xFFFF ? 0xFFFF : n);
            army_add(a, MON_SKELETON, r->raised);
        }
    }
    r->surrender_gold = b->surrender_gold;
    memcpy(r->used_spells, b->used_spells, sizeof r->used_spells);
    /* eagleEyeSkillAction: a hero beating a hero (not a captain) may learn the spells either side
     * cast, up to level 2 / 3 / 4 by skill level, each with the skill's chance (20 / 30 / 40%).
     * SIMPLIFIED: in spell id order, not casting order (the rolls fall on other spells); a copy
     * of the battle's generator, so the result is the same each time it is asked for. */
    if (w >= 0 && b->f[w].has_hero && b->f[!w].has_hero && !b->f[!w].captain && herostats_has_spell_book(&b->f[w].hero)) {
        unsigned lvl = herostats_skill_level(&b->f[w].hero, SK_EAGLE_EYE), sp;
        uint32_t rng = b->rng, chance = herostats_skill_value(&b->f[w].hero, SK_EAGLE_EYE);
        for (sp = 0; lvl && sp < 32 * HERO_SPELL_WORDS; sp++)
            if ((b->used_spells[sp / 32] >> (sp % 32) & 1) && !(b->f[w].hero.spells[sp / 32] >> (sp % 32) & 1)
                && spell_info(sp)->level < lvl + 2 && chance >= rnd_range(&rng, 1, 100))
                r->learned[sp / 32] |= 1u << (sp % 32);
    }
    return 1;
}

/* --- AI and auto --- */

int battle_ai_command(const Battle *b, BattleCommand *out)
{
    if (b->over || b->cur < 0)
        return BATTLE_ERR_OVER;
    /* the AI changes the battle only temporarily (fheroes2's UnitRemover, TELEPORT_ABILITY)
     * and restores it before returning */
    return ai_command((Battle *)b, out);
}

int battle_auto(Battle *b, BattleResult *r, BattleLogFn log, void *ctx)
{
    static BattleEvents ev; /* 4 KB: not on the stack */
    BattleCommand cmd;
    int n = 0;

    while (!b->over) {
        if (battle_ai_command(b, &cmd) != BATTLE_OK)
            break;
        if (battle_command(b, &cmd, &ev) != BATTLE_OK) {
            /* should not happen: skip the unit instead */
            memset(&cmd, 0, sizeof cmd);
            cmd.type = BC_SKIP;
            if (battle_command(b, &cmd, &ev) != BATTLE_OK)
                break;
        }
        if (log)
            log(b, &cmd, &ev, ctx);
        n++;
    }
    battle_over(b, r);
    return n;
}
