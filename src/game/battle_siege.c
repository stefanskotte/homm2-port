/* Castle sieges, ported from fheroes2 (GPL-2.0-or-later): battle/battle_arena.cpp (Arena
 * constructor's castle part, Turns: CatapultAction / TowerAction, IsShootingPenalty,
 * applyDamageToCastleDefenseStructure, getCastleDefenseStructureCondition,
 * getEarthquakeDamageRange), battle_action.cpp (ApplyActionTower, ApplyActionCatapult,
 * _applyActionSpellEarthquake), battle_tower.cpp, battle_catapult.cpp, battle_bridge.cpp,
 * battle_board.cpp (isCastleIndex, isOutOfWallsIndex, isMoatIndex), battle_troop.cpp
 * (isOutOfCastleWalls) and castle/captain.cpp + heroes/skill.cpp (Captain::LoadDefaults).
 *
 * The board objects (Battle.obj) only say "blocked" (0x40) for the castle cells; the
 * conditions fheroes2 keeps in the cell objects (walls 3/2/1/0, towers 2/1) are in
 * BattleSiege.cond. The towers are BattleUnits outside the board (BattleSiege.tu, BU_TOWER),
 * so the damage formula and the threat evaluation work on them as fheroes2's Tower : Unit. */
#include "battle_int.h"

#include <string.h>

#include "castle.h" /* BUILD_* */
#include "rnd.h"

static const int8_t wall_cell[4] = { 8, 29, 73, 96 }; /* CASTLE_FIRST..FOURTH_TOP_WALL_POS */
#define CELL_TOP_TOWER 19       /* CASTLE_TOP_ARCHER_TOWER_POS */
#define CELL_BOTTOM_TOWER 85    /* CASTLE_BOTTOM_ARCHER_TOWER_POS */
#define CELL_TOP_GATE_TOWER 40  /* CASTLE_TOP_GATE_TOWER_POS */
#define CELL_BOTTOM_GATE_TOWER 62
#define CELL_ABOVE_BRIDGE 39    /* Bridge enum */
#define CELL_BEFORE_MOAT 48
#define CELL_AFTER_GATES 51
#define CELL_BELOW_BRIDGE 61
#define BLOCKED 0x40

/* --- board indexes --- */

int siege_castle_index(int i)
{
    return (8 <= i && i <= 10) || (19 < i && i <= 21) || (29 <= i && i <= 32) || (40 < i && i <= 43)
           || (50 < i && i <= 54) || (62 < i && i <= 65) || (73 <= i && i <= 76) || (85 < i && i <= 87)
           || (96 <= i && i <= 98);
}

int siege_out_of_walls_index(int i)
{
    return (i >= 0 && i <= 8) || (11 <= i && i <= 19) || (22 <= i && i <= 29) || (33 <= i && i <= 40)
           || (44 <= i && i <= 50) || (55 <= i && i <= 62) || (66 <= i && i <= 73) || (77 <= i && i <= 85)
           || (88 <= i && i <= 96);
}

int siege_unit_out_of_walls(const BattleUnit *u)
{
    return siege_out_of_walls_index(u->head) || (u_wide(u) && siege_out_of_walls_index(u->tail));
}

/* --- the bridge --- */

/* Bridge::isOccupied: troops alive or dead (the graveyard) on the moat or gate cell */
static int bridge_occupied(const Battle *b)
{
    int i;

    if (b->at[SIEGE_CELL_BRIDGE] >= 0 || b->at[SIEGE_CELL_GATE] >= 0)
        return 1;
    for (i = 0; i < b->nunits; i++) {
        const BattleUnit *u = &b->u[i];
        if (u->count || !u->grave)
            continue;
        if (u->head == SIEGE_CELL_BRIDGE || u->head == SIEGE_CELL_GATE || u->tail == SIEGE_CELL_BRIDGE
            || u->tail == SIEGE_CELL_GATE)
            return 1;
    }
    return 0;
}

/* Bridge::isPassable: lowered (or destroyed), or the unit is the castle's and nobody blocks it */
static int bridge_passable(const Battle *b, const BattleUnit *u)
{
    return b->siege.bridge != BRIDGE_UP || (u->side == 1 && !bridge_occupied(b));
}

int siege_bridge_need_down(const Battle *b, const BattleUnit *u, int dst)
{
    int h = u->head;

    if (!b->siege.active || b->siege.bridge != BRIDGE_UP || u->side != 1 || bridge_occupied(b))
        return 0;
    if (u_flying(u))
        return dst == SIEGE_CELL_GATE;
    if (dst == SIEGE_CELL_GATE && (h == CELL_AFTER_GATES || h == CELL_BELOW_BRIDGE || h == CELL_ABOVE_BRIDGE))
        return 1;
    if (dst == SIEGE_CELL_BRIDGE && h != SIEGE_CELL_GATE)
        return 1;
    if (u_wide(u) && dst == CELL_BEFORE_MOAT && (u->tail == CELL_BELOW_BRIDGE || u->tail == CELL_ABOVE_BRIDGE))
        return 1;
    return 0;
}

int siege_bridge_allow_up(const Battle *b)
{
    return b->siege.active && b->siege.bridge == BRIDGE_DOWN && !bridge_occupied(b);
}

void siege_bridge_move(Battle *b, int ui, unsigned state, int step, BattleEvents *ev)
{
    BattleEvent *e;

    b->siege.bridge = (uint8_t)state;
    b->gen++; /* the moat cell under the bridge changes */
    e = ev_add(ev, BE_BRIDGE, ui);
    if (e) {
        e->a = (int16_t)state;
        e->value = (uint32_t)step;
    }
}

void siege_set_passability(Battle *b, const BattleUnit *u)
{
    uint8_t o;

    if (!b->siege.active)
        return;
    o = bridge_passable(b, u) ? 0 : BLOCKED;
    if (b->obj[SIEGE_CELL_GATE] != o) {
        b->obj[SIEGE_CELL_GATE] = o;
        b->gen++;
    }
}

int siege_moat(const Battle *b, int c, const BattleUnit *u)
{
    if (!b->siege.active || !b->siege.moat)
        return 0;
    switch (c) {
    case 7: case 18: case 28: case 39: case 61: case 72: case 84: case 95:
        return 1;
    case SIEGE_CELL_BRIDGE:
        return u_flying(u) || !bridge_passable(b, u);
    default:
        return 0;
    }
}

/* --- the shooting penalty --- */

static uint32_t isqrt_u32(uint32_t v)
{
    uint32_t r = 0, bit = 1u << 30;

    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

static int floordiv(int a, int n)
{
    return a >= 0 ? a / n : -((-a + n - 1) / n);
}

static int cell_y(int c)
{
    return 62 + (52 - (52 - 32) / 2) * (c / BATTLE_W);
}

/* Unit::GetBackPoint: the middle of the back edge of the unit's cells */
static void back_point(const BattleUnit *u, int *x, int *y)
{
    int x0 = bd_px_x(u->head), y0 = cell_y(u->head), x1 = x0 + 44;

    if (u->tail >= 0) {
        int tx = bd_px_x(u->tail);
        if (tx < x0)
            x0 = tx;
        if (tx + 44 > x1)
            x1 = tx + 44;
    }
    *x = u->reflect ? x1 : x0;
    *y = y0 + 52 / 2;
}

/* any point of the line (fheroes2::getLinePoints, step Cell::widthPx / 3) in the rectangle of a
 * destroyed wall cell */
static int line_through_broken_wall(const Battle *b, int x1, int y1, int x2, int y2)
{
    int dx = x2 - x1, dy = y2 - y1, n, i, k, px[64], py[64], np = 0;
    uint32_t dist = isqrt_u32((uint32_t)(dx * dx + dy * dy));

    n = (int)((dist + 14 / 2) / 14);
    if (n < 2) {
        px[np] = x1, py[np++] = y1;
        if (dx || dy)
            px[np] = x2, py[np++] = y2;
    } else {
        /* FP: fheroes2 adds dx / n in doubles and truncates; the exact value is used here (can
         * differ by a pixel where the sum should be a whole number) */
        if (n > 62)
            n = 62;
        px[np] = x1, py[np++] = y1;
        for (i = 1; i < n; i++)
            px[np] = x1 + floordiv(i * dx, n), py[np++] = y1 + floordiv(i * dy, n);
        px[np] = x2, py[np++] = y2;
    }
    for (k = 0; k < 4; k++) {
        int c = wall_cell[k], rx, ry;
        if (b->siege.cond[BS_WALL1 + k])
            continue;
        rx = bd_px_x(c);
        ry = cell_y(c);
        for (i = 0; i < np; i++)
            if (px[i] >= rx && py[i] >= ry && px[i] < rx + 44 && py[i] < ry + 52)
                return 1;
    }
    return 0;
}

int siege_shooting_penalty(const Battle *b, const BattleUnit *a, const BattleUnit *d)
{
    const HeroStats *h;
    int ax, ay, dx, dy;

    if (!b->siege.active)
        return 0;
    if (u_tower(a) || u_tower(d))
        return 0;
    h = u_commander(b, a);
    if (h && (herostats_has_artifact(h, ART_GOLDEN_BOW) || herostats_skill_level(h, SK_ARCHERY) != SKL_NONE))
        return 0;
    if (!siege_unit_out_of_walls(a))
        return 0;
    if (siege_unit_out_of_walls(d))
        return 0;
    back_point(a, &ax, &ay);
    back_point(d, &dx, &dy);
    return !line_through_broken_wall(b, ax, ay, dx, dy);
}

/* --- setup --- */

void siege_setup(Battle *b, const BattleSetup *s)
{
    BattleSiege *g = &b->siege;
    uint32_t bl = s->castle_buildings;
    unsigned n = s->castle_count > 20 ? 20 : s->castle_count, t, k;
    const HeroStats *ah = s->side[0].hero;

    memset(g, 0, sizeof *g);
    g->active = 1;
    g->moat = (bl & BUILD_MOAT) != 0;
    g->wall_max = (s->castle_race == R_KNIGHT && (bl & BUILD_SPEC)) ? 3 : 2; /* isFortificationBuilt */
    for (k = 0; k < 4; k++) {
        g->cond[BS_WALL1 + k] = g->wall_max;
        b->obj[(int)wall_cell[k]] = BLOCKED;
    }
    /* towers and gate towers can be damaged but never become passable */
    g->cond[BS_TOWER1] = g->cond[BS_TOWER2] = 2;
    g->cond[BS_TOP_BRIDGE_TOWER] = g->cond[BS_BOTTOM_BRIDGE_TOWER] = 2;
    g->cond[BS_BRIDGE] = g->cond[BS_CENTRAL_TOWER] = 1;
    b->obj[SIEGE_CELL_CATAPULT] = b->obj[CELL_TOP_TOWER] = b->obj[CELL_BOTTOM_TOWER] = BLOCKED;
    b->obj[CELL_TOP_GATE_TOWER] = b->obj[CELL_BOTTOM_GATE_TOWER] = BLOCKED;
    b->obj[SIEGE_CELL_GATE] = BLOCKED;
    g->bridge = BRIDGE_UP;
    for (k = 5; k >= 1; k--) /* GetLevelMageGuild */
        if (bl & (BUILD_MAGEGUILD1 << (k - 1)))
            break;
    g->tower_bonus = (uint8_t)k;
    g->tower[BT_CENTER] = BTS_ACTIVE;
    g->tower[BT_LEFT] = (bl & BUILD_LEFTTURRET) ? BTS_ACTIVE : BTS_NONE;
    g->tower[BT_RIGHT] = (bl & BUILD_RIGHTTURRET) ? BTS_ACTIVE : BTS_NONE;
    for (t = 0; t < 3; t++) { /* Tower: Troop( ARCHER, min( buildings, 20 ) ), turrets half, at least 1 */
        BattleUnit *u = &g->tu[t];
        unsigned cnt = t == BT_CENTER ? n : n / 2;
        if (cnt < 1)
            cnt = 1;
        g->tower_count[t] = (uint16_t)cnt;
        memset(u, 0, sizeof *u);
        u->monster = MON_ARCHER;
        u->side = 1;
        u->slot = NO_SLOT;
        u->reflect = 1;
        u->head = u->tail = -1;
        u->mirror = -1;
        u->count = u->initial = u->max_count = (uint16_t)cnt;
        u->hp = (uint32_t)u_monster_hp(u) * cnt;
        u->shots = monster_info(MON_ARCHER)->shots;
        u->modes = BU_TOWER;
    }
    if (ah) { /* Catapult( hero ) */
        unsigned shots = 1, dbl = 25, miss = 1;
        switch (herostats_skill_level(ah, SK_BALLISTICS)) {
        case SKL_BASIC: dbl = 50; miss = 0; break;
        case SKL_ADVANCED: dbl = 50; shots++; miss = 0; break;
        case SKL_EXPERT: dbl = 100; shots++; miss = 0; break;
        default: break;
        }
        shots += herostats_has_artifact(ah, ART_BALLISTA) ? 1u : 0u; /* EXTRA_CATAPULT_SHOTS */
        g->catapult = (uint8_t)shots;
        g->cat_double = (uint8_t)dbl;
        g->cat_miss = (uint8_t)miss;
    }
}

int siege_any_tower(const Battle *b)
{
    int t;

    for (t = 0; t < 3; t++)
        if (b->siege.tower[t] == BTS_ACTIVE)
            return 1;
    return 0;
}

/* --- castle defense structures --- */

static int tower_of(unsigned target)
{
    return target == BS_TOWER1 ? BT_LEFT : target == BS_TOWER2 ? BT_RIGHT : BT_CENTER;
}

int siege_condition(const Battle *b, unsigned target, int weapon)
{
    const BattleSiege *g = &b->siege;

    switch (target) {
    case BS_WALL1: case BS_WALL2: case BS_WALL3: case BS_WALL4:
        return g->cond[target];
    case BS_TOP_BRIDGE_TOWER: case BS_BOTTOM_BRIDGE_TOWER: /* Earthquake only */
        return g->cond[target] - 1;
    case BS_TOWER1: case BS_TOWER2: case BS_CENTRAL_TOWER:
        if (weapon == SW_CATAPULT)
            return g->tower[tower_of(target)] == BTS_ACTIVE;
        return target == BS_CENTRAL_TOWER ? 0 : g->cond[target] - 1;
    case BS_BRIDGE:
        return g->bridge != BRIDGE_DESTROYED;
    default:
        return 0;
    }
}

/* applyDamageToCastleDefenseStructure; 1 if the structure is destroyed by it */
static int apply_structure_damage(Battle *b, unsigned target, unsigned damage)
{
    BattleSiege *g = &b->siege;

    switch (target) {
    case BS_WALL1: case BS_WALL2: case BS_WALL3: case BS_WALL4:
        g->cond[target] = (uint8_t)(g->cond[target] > damage ? g->cond[target] - damage : 0);
        if (g->cond[target])
            return 0;
        b->obj[(int)wall_cell[target - BS_WALL1]] = 0; /* rubble: passable */
        b->gen++;
        return 1;
    case BS_TOP_BRIDGE_TOWER: case BS_BOTTOM_BRIDGE_TOWER:
        if (g->cond[target] > 1)
            g->cond[target]--;
        return 0;
    case BS_TOWER1: case BS_TOWER2: case BS_CENTRAL_TOWER: {
        int t = tower_of(target);
        if (g->tower[t] != BTS_NONE) { /* Tower::SetDestroyed */
            g->tower[t] = BTS_DESTROYED;
            if (target == BS_CENTRAL_TOWER)
                g->cond[target] = 0;
            else
                g->cond[target] = 1;
            return 1;
        }
        if (g->cond[target] > 1) /* an archer tower without a turret: only its top */
            g->cond[target]--;
        return 0;
    }
    case BS_BRIDGE: /* Bridge::SetDestroyed */
        g->bridge = BRIDGE_DESTROYED;
        g->cond[target] = 0;
        b->obj[SIEGE_CELL_GATE] = 0;
        b->gen++;
        return 1;
    default:
        return 0;
    }
}

static void structure_event(Battle *b, unsigned type, unsigned target, unsigned damage, int hit, int destroyed,
                            BattleEvents *ev)
{
    BattleEvent *e = ev_add(ev, type, -1);

    if (e) {
        e->side = type == BE_CATAPULT ? 0 : 0xFF;
        e->a = (int16_t)target;
        e->b = (int16_t)hit;
        e->value = damage;
        e->value2 = b->siege.cond[target];
        e->flags = destroyed ? BEF_DESTROYED : 0;
    }
    if (destroyed) {
        e = ev_add(ev, BE_DESTROYED, -1);
        if (e)
            e->a = (int16_t)target;
    }
}

/* Catapult::GetTarget: walls first, then the turrets, then the bridge, then the keep */
static unsigned catapult_target(Battle *b, const int *state)
{
    static const uint8_t groups[4][4] = {
        { BS_WALL1, BS_WALL2, BS_WALL3, BS_WALL4 }, { BS_TOWER1, BS_TOWER2, 0, 0 }, { BS_BRIDGE, 0, 0, 0 },
        { BS_CENTRAL_TOWER, 0, 0, 0 },
    };
    uint8_t tg[4];
    int g, i, n;

    for (g = 0; g < 4; g++) {
        for (i = n = 0; i < 4 && groups[g][i]; i++)
            if (state[groups[g][i]] > 0)
                tg[n++] = groups[g][i];
        if (n)
            return tg[rnd_range(&b->rng, 0, (uint32_t)n - 1)];
    }
    return BS_NONE;
}

/* Arena::CatapultAction + ApplyActionCatapult: the targets of all shots are chosen first (with
 * the expected state after the earlier hits), then the shots are applied in order */
static void catapult_action(Battle *b, BattleEvents *ev)
{
    static const uint8_t allowed[] = { BS_WALL1, BS_WALL2, BS_WALL3, BS_WALL4, BS_TOWER1, BS_TOWER2, BS_BRIDGE, BS_CENTRAL_TOWER };
    BattleSiege *g = &b->siege;
    int state[BS_COUNT];
    uint8_t tgt[8], dmg[8], hit[8];
    unsigned i, shots = g->catapult > 8 ? 8 : g->catapult;

    if (!shots)
        return;
    memset(state, 0, sizeof state);
    for (i = 0; i < sizeof allowed; i++)
        state[allowed[i]] = siege_condition(b, allowed[i], SW_CATAPULT);
    for (i = 0; i < shots; i++) {
        unsigned t = catapult_target(b, state), d;
        /* Catapult::GetDamage, IsNextShotHit (miss chance 25%) */
        d = (g->cat_double == 100 || (unsigned)g->cat_double >= rnd_range(&b->rng, 1, 100)) ? 2u : 1u;
        if ((int)d > state[t])
            d = state[t] > 0 ? (unsigned)state[t] : 0u;
        hit[i] = (uint8_t)(!g->cat_miss || rnd_range(&b->rng, 1, 20) >= 6);
        tgt[i] = (uint8_t)t;
        dmg[i] = (uint8_t)d;
        if (hit[i])
            state[t] -= (int)d;
    }
    for (i = 0; i < shots; i++) {
        int destroyed = 0;
        if (tgt[i] == BS_NONE || dmg[i] == 0)
            continue;
        if (hit[i])
            destroyed = apply_structure_damage(b, tgt[i], dmg[i]);
        structure_event(b, BE_CATAPULT, tgt[i], dmg[i], hit[i], destroyed, ev);
    }
}

/* Arena::TowerAction + ApplyActionTower: shoot the attacker's unit that threatens the tower
 * most (Unit::evaluateThreatForUnit; the first one on the board on a tie) */
static void tower_action(Battle *b, int t, BattleEvents *ev)
{
    const BattleUnit *tw = &b->siege.tu[t];
    int c, best = -1;
    bval bt = 0;
    uint32_t dmg, killed;
    BattleEvent *e;

    for (c = 0; c < BATTLE_CELLS; c++) {
        int o = b->at[c];
        bval v;
        if (o < 0 || b->u[o].side == tw->side || (u_wide(&b->u[o]) && b->u[o].tail == c))
            continue;
        v = u_threat(b, &b->u[o], tw);
        if (best < 0 || bt < v) {
            best = o;
            bt = v;
        }
    }
    if (best < 0)
        return;
    dmg = u_get_damage(b, tw, &b->u[best]);
    killed = u_apply_damage_raw(b, best, dmg);
    e = ev_add(ev, BE_TOWER, best);
    if (e) {
        e->a = (int16_t)t;
        e->side = 1;
        e->value = dmg;
        e->value2 = killed;
        if (b->u[best].count == 0)
            e->flags |= BEF_DIED;
    }
    units_remove_dead(b, ev);
}

void siege_turn_actions(Battle *b, int cur, BattleEvents *ev)
{
    BattleSiege *g = &b->siege;

    if (!g->active)
        return;
    /* the catapult acts on the turn of the attacker's first unit (or at the end of the round
     * if none of its units can act), the towers on the defender's */
    if (!g->cat_acted && (cur < 0 || b->u[cur].side == 0)) {
        catapult_action(b, ev);
        g->cat_acted = 1;
    }
    if (!g->towers_acted && (cur < 0 || b->u[cur].side == 1)) {
        static const uint8_t order[3] = { BT_CENTER, BT_LEFT, BT_RIGHT };
        int k;
        for (k = 0; k < 3; k++)
            if (g->tower[order[k]] == BTS_ACTIVE)
                tower_action(b, order[k], ev);
        g->towers_acted = 1;
    }
}

/* --- Earthquake --- */

void siege_earthquake_range(unsigned power, unsigned *lo, unsigned *hi)
{
    if (power > 0 && power < 3)
        *lo = 0, *hi = 1;
    else if (power >= 3 && power < 6)
        *lo = 0, *hi = 2;
    else if (power >= 6 && power < 10)
        *lo = 0, *hi = 3;
    else if (power >= 10)
        *lo = 1, *hi = 3;
    else
        *lo = *hi = 0;
}

void siege_earthquake(Battle *b, int side, BattleEvents *ev)
{
    /* getEarthQuakeSpellTargets, in std::map (enum) order */
    static const uint8_t targets[] = { BS_WALL1, BS_WALL2, BS_WALL3, BS_WALL4, BS_TOWER1, BS_TOWER2, BS_BRIDGE,
                                       BS_TOP_BRIDGE_TOWER, BS_BOTTOM_BRIDGE_TOWER };
    uint8_t dmg[BS_COUNT];
    unsigned lo, hi, i;

    if (!b->siege.active)
        return;
    siege_earthquake_range(b->f[side].power, &lo, &hi);
    memset(dmg, 0, sizeof dmg);
    for (i = 0; i < sizeof targets; i++) {
        unsigned t = targets[i], d;
        int cond = siege_condition(b, t, SW_EARTHQUAKE);
        if (cond <= 0)
            continue;
        /* the bridge is missed half of the time (closer to the original game) */
        if (t == BS_BRIDGE && rnd_range(&b->rng, 0, 1) == 0)
            continue;
        d = rnd_range(&b->rng, lo, hi);
        if (d == 0)
            continue;
        dmg[t] = (uint8_t)(d < (unsigned)cond ? d : (unsigned)cond);
    }
    for (i = 0; i < sizeof targets; i++) {
        unsigned t = targets[i];
        int destroyed;
        if (!dmg[t])
            continue;
        destroyed = apply_structure_damage(b, t, dmg[t]);
        structure_event(b, BE_EARTHQUAKE, t, dmg[t], 1, destroyed, ev);
    }
}

/* --- public --- */

/* SIMPLIFIED: fheroes2 also teaches the captain the castle's mage guild spells (up to level 2,
 * the captain has no Wisdom); the game has no guild spell lists yet. */
void battle_captain_stats(HeroStats *out, unsigned race, const char *name)
{
    /* FactionProperties captainPrimarySkills and initialSpell (game_static.cpp) */
    static const uint8_t skills[6][4] = { { 1, 1, 1, 1 }, { 1, 1, 1, 1 }, { 0, 0, 2, 2 },
                                          { 0, 0, 2, 2 }, { 0, 0, 2, 2 }, { 0, 0, 2, 2 } };
    static const uint8_t spell[6] = { SPELL_NONE, SPELL_NONE, SPELL_BLESS, SPELL_CURSE, SPELL_STONESKIN, SPELL_HASTE };
    int i;

    memset(out, 0, sizeof *out);
    for (i = 0; i < HERO_ARTIFACTS; i++)
        out->artifacts[i] = ART_UNKNOWN;
    out->race = (uint8_t)race;
    if (race < 6) {
        out->attack = skills[race][0];
        out->defense = skills[race][1];
        out->power = skills[race][2];
        out->knowledge = skills[race][3];
    }
    herostats_add_artifact(out, ART_MAGIC_BOOK); /* SpellBookActivate */
    if (race < 6 && spell[race])
        out->spells[spell[race] / 32] |= 1u << (spell[race] % 32);
    out->spell_points = (uint16_t)herostats_max_spell_points(out);
    if (name) {
        strncpy(out->name, name, sizeof out->name - 1);
        out->name[sizeof out->name - 1] = 0;
    }
}

void battle_siege_target_point(unsigned target, int hit, int *x, int *y)
{
    static const int16_t pt[BS_COUNT][4] = { /* hit x, y, miss x, y */
        { 0, 0, 0, 0 }, { 475, 45, 495, 105 }, { 420, 115, 460, 175 }, { 415, 280, 455, 280 }, { 490, 390, 530, 390 },
        { 430, 40, 490, 120 }, { 430, 300, 490, 340 }, { 400, 195, 450, 235 }, { 580, 160, 610, 320 },
        { 395, 152, 445, 202 }, { 395, 240, 445, 290 },
    };

    if (target >= BS_COUNT)
        target = BS_NONE;
    *x = pt[target][hit ? 0 : 2];
    *y = pt[target][hit ? 1 : 3];
}

void battle_tower_port(unsigned t, int *x, int *y)
{
    switch (t) {
    case BT_LEFT: *x = 410, *y = 70; break;
    case BT_RIGHT: *x = 410, *y = 320; break;
    case BT_CENTER: *x = 560, *y = 170; break;
    default: *x = *y = 0; break;
    }
}

int battle_is_moat_cell(const Battle *b, int cell)
{
    const BattleUnit *u = battle_current(b);

    return u && bd_valid(cell) && siege_moat(b, cell, u);
}

int battle_is_castle_cell(int cell) { return siege_castle_index(cell); }
int battle_is_out_of_walls_cell(int cell) { return siege_out_of_walls_index(cell); }

int battle_shot_penalty(const Battle *b, int cell)
{
    const BattleUnit *u = battle_current(b);
    int o = bd_valid(cell) ? b->at[cell] : -1;

    return u && o >= 0 && siege_shooting_penalty(b, u, &b->u[o]);
}
