/* The battle AI, ported from fheroes2 (GPL-2.0-or-later) ai/ai_battle.cpp and
 * ai/ai_battle_spell.cpp (AI::BattlePlanner): retreat / surrender, spell selection, archers
 * (retreat from danger, melee when blocked, target choice incl. area shots), melee offense
 * (best attack position, distant targets, cautious approach) and defense (covering archers,
 * attacking from the own half), berserk units.
 *
 * fheroes2's doubles are fixed point here (bval, 1000 = 1.0; FP: values can differ in the
 * last digits, so near-ties may be broken differently). Its std::sort calls are replaced by
 * stable sorts (fheroes2's order of equal elements is unspecified anyway). Sieges: the towers'
 * strength and the wall penalty in the shooter ratios, defending inside the castle, rushing
 * into the moat and towards the walls, Earthquake. The AI changes the battle only temporarily
 * (removing the archer from the board to rate retreat positions, the teleport ability) and
 * restores it. */
#include "battle_int.h"

#include <string.h>

#include "castle.h" /* DIFF_* */

#define BV_LOWEST INT64_MIN
static int human_autocast = 1; /* Settings::BattleAutoSpellcast for human heroes in auto combat */

void battle_set_auto_spellcast(int on) { human_autocast = on != 0; }

typedef struct {
    Battle *b;
    int cur;            /* the current unit */
    int my;             /* _myColor: the current unit's current side */
    const HeroStats *hero; /* _commander */
    bval my_str, enemy_str, my_shooters, enemy_shooters, my_ranged, enemy_ranged;
    bval my_speed, enemy_speed; /* average speeds, milli */
    bval enemy_spell;
    int consider_retreat, defensive, cautious, avoid_stacking;
    int attacking_castle, defending_castle; /* a siege with a tower standing */
} Ai;

static const int8_t cells_under_walls[5] = { 7, 28, 49, 72, 95 }; /* cellsUnderWallsIndexes */

typedef struct {
    int cell;
    int unit;
} Target;

typedef struct {
    int from;
    bval attack, position;
    int imm;
} Outcome;

/* --- helpers --- */

static bval bv_abs(bval v)
{
    return v < 0 ? -v : v;
}

/* a * b / c without overflow (c > 0) */
static bval bv_muldiv(bval a, bval b, bval c)
{
    int neg = (a < 0) != (b < 0);
    uint64_t ua = (uint64_t)bv_abs(a), ub = (uint64_t)bv_abs(b), uc = (uint64_t)c, hi, lo, q = 0, r = 0;
    int i;

    if (c <= 0)
        return 0;
    if (ua == 0 || ub == 0)
        return 0;
    if (ua <= UINT32_MAX && ub <= UINT32_MAX) {
        uint64_t p = ua * ub / uc;
        return neg ? -(bval)p : (bval)p;
    }
    { /* 128-bit product, then binary long division */
        uint64_t a0 = ua & 0xFFFFFFFFu, a1 = ua >> 32, b0 = ub & 0xFFFFFFFFu, b1 = ub >> 32;
        uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
        uint64_t mid = (p00 >> 32) + (p01 & 0xFFFFFFFFu) + (p10 & 0xFFFFFFFFu);
        lo = (p00 & 0xFFFFFFFFu) | (mid << 32);
        hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    }
    for (i = 127; i >= 0; i--) {
        uint64_t bit = i >= 64 ? (hi >> (i - 64)) & 1 : (lo >> i) & 1;
        r = (r << 1) | bit; /* r < c < 2^63: no carry out */
        if (r >= uc) {
            r -= uc;
            if (i >= 64)
                return neg ? -INT64_MAX : INT64_MAX; /* the quotient does not fit */
            q |= 1ull << i;
        }
    }
    if (q > (uint64_t)INT64_MAX)
        q = (uint64_t)INT64_MAX;
    return neg ? -(bval)q : (bval)q;
}

/* integer square root; 32 bits (the argument is below 2^32), avoiding 64-bit shift loops
 * that bebbo's m68k gcc miscompiles */
static int64_t isqrt32(uint32_t v)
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
    return (int64_t)r;
}

static int ai_extra_logic(const Ai *ai, const BattleUnit *u)
{
    /* Difficulty::isBasicAIBattleLogicApplicable */
    int human = ai->b->f[u->side].human;

    return ai->b->difficulty == DIFF_EASY ? human : !human;
}

/* Units( force, REMOVE_INVALID_UNITS_AND_SPECIFIED_UNIT ) etc. */
static int list_units(const Battle *b, int side, int except, int true_side_only, int8_t *out)
{
    int i, n = 0;

    for (i = 0; i < b->nunits; i++) {
        const BattleUnit *u = &b->u[i];
        if (u->side != side || !u_valid(u) || i == except)
            continue;
        if (true_side_only && u_cur_side(u) != u->side)
            continue;
        out[n++] = (int8_t)i;
    }
    return n;
}

static bval threat(const Ai *ai, int from, int to)
{
    return u_threat(ai->b, &ai->b->u[from], &ai->b->u[to]);
}

static void pos_set(int head, int wide, int reflect, int *h, int *t)
{
    *h = head;
    *t = wide ? bd_neighbour(head, reflect ? BD_RIGHT : BD_LEFT) : -1;
}

static int node_of(int h, int t)
{
    return h * 2 + (t > h);
}

/* --- unit movement helpers --- */

static int able_to_approach(const Ai *ai, int ui, int h, int t)
{
    const BattleUnit *u = &ai->b->u[ui];
    unsigned speed = u_speed2(u, 0, 1);
    int8_t around[8];
    int n, i, rh, rt;

    if (speed == SPD_STANDING)
        return 0;
    n = pos_around(h, t, around);
    for (i = 0; i < n; i++)
        if (pos_reachable(ai->b, ui, around[i], (int)speed, &rh, &rt))
            return 1;
    return 0;
}

typedef struct {
    int idx;
    unsigned dist;
} CellDist;

static CellDist nearest_cell_next_to(const Ai *ai, int ui, int ti)
{
    const Battle *b = ai->b;
    const BattleUnit *u = &b->u[ui], *t = &b->u[ti];
    int8_t idx[64];
    int n = pos_distance_indexes(t->head, t->tail, u_wide(u) ? 2 : 1, idx), i;
    CellDist r = { -1, 0xFFFFFFFFu };

    for (i = 0; i < n; i++) {
        int h, tl;
        unsigned md;
        if (!pos_get(b, ui, idx[i], &h, &tl))
            continue;
        if (pos_distance(h, tl, t->head, t->tail) != 1)
            continue;
        if (!bpath_reachable(b, ui, h, tl, 0))
            continue;
        md = path_dist(b, ui, h, tl);
        if (r.idx == -1 || md < r.dist) {
            r.idx = idx[i];
            r.dist = md;
        }
    }
    return r;
}

static int movement_target(const Ai *ai, int ui, int idx)
{
    int h, t, ch, ct;

    if (pos_reachable(ai->b, ui, idx, -1, &h, &t))
        return h;
    if (!pos_get(ai->b, ui, idx, &h, &t))
        return ai->b->u[ui].head;
    if (bpath_closest(ai->b, ui, h, t, &ch, &ct))
        return ch;
    return ai->b->u[ui].head;
}

/* --- melee evaluation --- */

static bval double_cell_value(const Ai *ai, int a, int tg, int from, int tcell)
{
    int c = bd_neighbour(tcell, bd_direction(from, tcell)), o = c >= 0 ? ai->b->at[c] : -1;

    if (o >= 0 && o != tg && o != a)
        return threat(ai, o, a);
    return 0;
}

static void optimal_vector(const Ai *ai, int a, int tg, int h, int t, int *otgt, unsigned *odir)
{
    const BattleUnit *T = &ai->b->u[tg];
    int ac[2] = { h, t }, tc[2] = { T->head, T->tail }, i, j, found = 0;
    bval best = 0;

    *otgt = -1;
    *odir = BD_UNKNOWN;
    for (i = 0; i < 2; i++) {
        if (ac[i] < 0 || !can_attack_from_cell(ai->b, a, ac[i]))
            continue;
        for (j = 0; j < 2; j++) {
            bval v;
            if (tc[j] < 0 || !bd_near(ac[i], tc[j]))
                continue;
            if (!u_has(&ai->b->u[a], MF_TWO_CELL_MELEE_ATTACK)) {
                *otgt = tc[j];
                *odir = bd_direction(ac[i], tc[j]);
                return;
            }
            v = double_cell_value(ai, a, tg, ac[i], tc[j]);
            if (!found || best < v) {
                found = 1;
                best = v;
                *otgt = tc[j];
                *odir = bd_direction(ac[i], tc[j]);
            }
        }
    }
}

static bval optimal_attack_value(const Ai *ai, int a, int tg, int h, int t, bval all_threat)
{
    const Battle *b = ai->b;
    const BattleUnit *A = &b->u[a], *T = &b->u[tg];
    bval v;

    if (u_has(A, MF_ALL_ADJACENT_CELL_MELEE_ATTACK)) {
        int8_t around[8];
        uint8_t seen[BATTLE_MAX_UNITS];
        int n = pos_around(h, t, around), i;
        memset(seen, 0, sizeof seen);
        v = 0;
        for (i = 0; i < n; i++) {
            int o = b->at[(int)around[i]];
            if (o < 0 || o == a || b->u[o].side == u_cur_side(A) || seen[o])
                continue;
            seen[o] = 1;
            v += threat(ai, o, a);
        }
        return v;
    }
    v = threat(ai, tg, a);
    if (u_has(A, MF_TWO_CELL_MELEE_ATTACK) && can_attack_target_from(b, a, tg, h)) {
        int tc;
        unsigned dir;
        optimal_vector(ai, a, tg, h, t, &tc, &dir);
        if (tc >= 0)
            v += double_cell_value(ai, a, tg, bd_neighbour(tc, bd_reflect(dir)), tc);
    }
    if (u_has(A, MF_SOUL_EATER | MF_HP_DRAIN)) {
        uint32_t killed, points;
        bval pr, ktr, excess;
        if (!ai_extra_logic(ai, A))
            return v;
        killed = u_how_many_killed(T, u_potential_damage(b, A, T));
        if (u_has(A, MF_SOUL_EATER)) {
            points = killed * u_monster_hp(A);
        } else {
            points = killed * u_monster_hp(T);
            if (points > u_missing_hp(A))
                points = u_missing_hp(A);
        }
        v += (bval)points * BV_ONE * 2 / 3; /* / avgNumberOfPowerfulTargets 1.5 */
        excess = (bval)points * BV_ONE - all_threat / 2;
        pr = BV_ONE + (excess > 0 && A->hp ? excess * 2 / A->hp : 0); /* 1 + excess / (hp * 0.5) */
        ktr = BV_ONE * BV_ONE / pr;
        v += bv_muldiv(all_threat / 2, 5 * (BV_ONE - ktr), BV_ONE); /* avgBattleTurns 5 */
    }
    return v;
}

typedef struct {
    uint8_t present[2 * BATTLE_CELLS];
    bval value[2 * BATTLE_CELLS];
} PosValues;

static void sort_enemies_melee_first(const Battle *b, int8_t *e, int n)
{
    int8_t tmp[BATTLE_MAX_UNITS];
    int i, k = 0;

    for (i = 0; i < n; i++)
        if (!u_archer(&b->u[(int)e[i]]))
            tmp[k++] = e[i];
    for (i = 0; i < n; i++)
        if (u_archer(&b->u[(int)e[i]]))
            tmp[k++] = e[i];
    memcpy(e, tmp, (size_t)n);
}

static bval sum_threat(const Ai *ai, const int8_t *e, int n, int to)
{
    bval s = 0;
    int i;

    for (i = 0; i < n; i++)
        s += threat(ai, e[i], to);
    return s;
}

static void potential_attack_positions(const Ai *ai, int a, PosValues *pv)
{
    const Battle *b = ai->b;
    const BattleUnit *A = &b->u[a];
    int8_t enemies[BATTLE_MAX_UNITS];
    int ne, i, k, cs = u_cur_side(A);
    bval all;

    memset(pv->present, 0, sizeof pv->present);
    ne = cs == SIDE_NONE ? 0 : list_units(b, !cs, a, 0, enemies);
    sort_enemies_melee_first(b, enemies, ne);
    all = sum_threat(ai, enemies, ne, a);
    for (i = 0; i < ne; i++) {
        const BattleUnit *E = &b->u[(int)enemies[i]];
        uint8_t done[2 * BATTLE_CELLS];
        int8_t idx[64];
        int n = pos_distance_indexes(E->head, E->tail, u_wide(A) ? 2 : 1, idx);
        memset(done, 0, sizeof done);
        for (k = 0; k < n; k++) {
            int h, t, nd;
            bval v;
            if (!pos_get(b, a, idx[k], &h, &t))
                continue;
            if (pos_distance(h, t, E->head, E->tail) != 1)
                continue;
            if (!bpath_reachable(b, a, h, t, 0))
                continue;
            nd = node_of(h, t);
            if (done[nd])
                continue;
            done[nd] = 1;
            v = optimal_attack_value(ai, a, enemies[i], h, t, all);
            if (!pv->present[nd]) {
                pv->present[nd] = 1;
                pv->value[nd] = v;
            } else if (u_has(A, MF_ALL_ADJACENT_CELL_MELEE_ATTACK)) {
                /* already counted */
            } else if (u_archer(E)) {
                pv->value[nd] += v;
            } else if (v > pv->value[nd]) {
                pv->value[nd] = v;
            }
        }
    }
}

static int outcome_improved(const Outcome *n, const Outcome *p)
{
    /* ValueHasImproved(position, attack): |a - b| < 0.001 is equality in milli units */
    return (n->imm && !p->imm)
           || (n->imm == p->imm && (p->position < n->position || (p->attack < n->attack && p->position == n->position)));
}

static void outcome_init(Outcome *o)
{
    o->from = -1;
    o->attack = o->position = BV_LOWEST;
    o->imm = 0;
}

typedef int (*PosFilter)(const Ai *ai, int h, int t);

static Outcome best_attack_outcome(const Ai *ai, int a, int d, const PosValues *pv, bval all, PosFilter filter)
{
    const Battle *b = ai->b;
    const BattleUnit *A = &b->u[a], *D = &b->u[d];
    int16_t nodes[2 * BATTLE_CELLS];
    uint8_t dist[2 * BATTLE_CELLS];
    int nn = 0, n, i, j;
    Outcome best;

    outcome_init(&best);
    for (n = 0; n < 2 * BATTLE_CELLS; n++) {
        int h = n / 2, t = u_wide(A) ? ((n & 1) ? h + 1 : h - 1) : -1;
        if (!pv->present[n] || pos_distance(h, t, D->head, D->tail) != 1)
            continue;
        nodes[nn] = (int16_t)n;
        dist[nn] = (uint8_t)pos_distance(A->head, A->tail, h, t);
        nn++;
    }
    for (i = 1; i < nn; i++) /* stable sort by distance from the attacker */
        for (j = i; j > 0 && dist[j - 1] > dist[j]; j--) {
            uint8_t dd = dist[j];
            int16_t nd = nodes[j];
            dist[j] = dist[j - 1];
            nodes[j] = nodes[j - 1];
            dist[j - 1] = dd;
            nodes[j - 1] = nd;
        }
    for (i = 0; i < nn; i++) {
        int h = nodes[i] / 2, t = u_wide(A) ? ((nodes[i] & 1) ? h + 1 : h - 1) : -1;
        Outcome c;
        if (filter && !filter(ai, h, t))
            continue;
        c.attack = optimal_attack_value(ai, a, d, h, t, all);
        c.position = pv->value[nodes[i]];
        c.imm = can_attack_target_from(b, a, d, h);
        c.from = h;
        if (outcome_improved(&c, &best))
            best = c;
    }
    return best;
}

static bval melee_best(const Ai *ai, int a, const int8_t *enemies, int ne, Target *t)
{
    static PosValues pv; /* 1.4 KB */
    Outcome best;
    bval all;
    int i;

    potential_attack_positions(ai, a, &pv);
    outcome_init(&best);
    all = sum_threat(ai, enemies, ne, a);
    for (i = 0; i < ne; i++) {
        Outcome o = best_attack_outcome(ai, a, enemies[i], &pv, all, NULL);
        if (!o.imm)
            continue;
        if (outcome_improved(&o, &best)) {
            best = o;
            t->cell = o.from;
            t->unit = enemies[i];
        }
    }
    return best.attack;
}

static int optimal_subsequent_position(const Ai *ai, const int8_t *path, int len, int a, const int8_t *enemies, int ne)
{
    const Battle *b = ai->b;
    const BattleUnit *A = &b->u[a];
    int sh[BATTLE_MAX_PATH], st[BATTLE_MAX_PATH], ns = 0, i, k, h = A->head, t = A->tail, wide = u_wide(A), target = -1;
    int cur_reflect = A->tail >= 0 && A->head < A->tail;
    bval lv[BATTLE_MAX_PATH], lowest = 0;

    for (i = 0; i < len; i++) {
        int refl = t >= 0 && h < t;
        if (wide && path[i] == t) { /* turning around is not a movement */
            pos_set(path[i], wide, !refl, &h, &t);
            continue;
        }
        pos_set(path[i], wide, refl, &h, &t);
        sh[ns] = h;
        st[ns] = t;
        lv[ns] = 0;
        ns++;
    }
    for (k = 0; k < ne; k++) {
        const BattleUnit *E = &b->u[(int)enemies[k]];
        if (u_flying(E) || (u_archer(E) && !u_hand_fighting(b, E)))
            continue; /* archers and flyers are always a threat */
        for (i = 0; i < ns; i++)
            if (able_to_approach(ai, enemies[k], sh[i], st[i]))
                lv[i] += threat(ai, enemies[k], a);
    }
    for (i = 0; i < ns; i++) {
        if (target == -1 || lv[i] <= lowest) { /* the furthest of the least threatened */
            int refl = st[i] >= 0 && sh[i] < st[i];
            lowest = lv[i];
            target = (!wide || refl == cur_reflect) ? sh[i] : st[i];
        }
    }
    return target;
}

static int in_defended_area(const Ai *ai, int h, int t)
{
    const BattleUnit *A = &ai->b->u[ai->cur];
    int reflect = A->side == ai->my ? A->reflect : !A->reflect;

    if (ai->defending_castle) /* the castle cells */
        return siege_castle_index(h) && (t < 0 || siege_castle_index(t));
    if (bd_edge_distance(h, reflect) > BATTLE_W / 2)
        return 0;
    if (t >= 0 && bd_edge_distance(t, reflect) > BATTLE_W / 2)
        return 0;
    return 1;
}

static Target melee_offense(const Ai *ai, int a)
{
    const Battle *b = ai->b;
    const BattleUnit *A = &b->u[a];
    int8_t enemies[BATTLE_MAX_UNITS];
    int ne = list_units(b, !ai->my, a, 0, enemies), pass;
    Target t = { -1, -1 };

    melee_best(ai, a, enemies, ne, &t);
    if (t.unit >= 0)
        return t;
    for (pass = 0; pass < 2; pass++) {
        bval maxp = BV_LOWEST;
        int i;
        for (i = 0; i < ne; i++) {
            const BattleUnit *E = &b->u[(int)enemies[i]];
            CellDist cd = nearest_cell_next_to(ai, a, enemies[i]);
            bval p;
            int h, tl, len;
            int8_t path[BATTLE_MAX_PATH];
            if (cd.idx == -1)
                continue;
            if (pass == 0) { /* targets that cannot evade the engagement */
                unsigned es = u_speed2(E, 0, 1);
                if (!u_archer(E) && es != SPD_STANDING && (u_flying(E) || es >= u_speed2(A, 0, 1)))
                    continue;
            }
            p = threat(ai, enemies[i], a) / (bval)(cd.dist ? cd.dist : 1);
            if (p < maxp)
                continue;
            if (!pos_get(b, a, cd.idx, &h, &tl))
                continue;
            len = bpath_build(b, a, h, tl, path);
            if (len == 0)
                continue;
            maxp = p;
            if (siege_moat(b, path[len - 1], A)) /* rush through the moat: stop in it */
                t.cell = path[len - 1];
            else
                t.cell = ai->cautious ? optimal_subsequent_position(ai, path, len, a, enemies, ne) : path[len - 1];
        }
        if (t.cell != -1)
            return t;
    }
    if (ai->attacking_castle) { /* 3. get closer to the castle walls */
        unsigned shortest = 0xFFFFFFFFu;
        int i;
        for (i = 0; i < 5; i++) {
            int h, tl;
            unsigned d;
            if (!pos_get(b, a, cells_under_walls[i], &h, &tl) || !bpath_reachable(b, a, h, tl, 0))
                continue;
            d = path_dist(b, a, h, tl);
            if (t.cell == -1 || d < shortest) {
                shortest = d;
                t.cell = cells_under_walls[i];
            }
        }
    }
    return t;
}

static Target melee_defense(const Ai *ai, int a)
{
    static PosValues pv;
    const Battle *b = ai->b;
    const BattleUnit *A = &b->u[a];
    int8_t friendly[BATTLE_MAX_UNITS], enemies[BATTLE_MAX_UNITS];
    int nf = list_units(b, ai->my, a, 0, friendly), ne = list_units(b, !ai->my, a, 0, enemies), i, k;
    bval all = sum_threat(ai, enemies, ne, a);
    Target tg = { -1, -1 };

    potential_attack_positions(ai, a, &pv);
    if (A->side == ai->my) { /* 1. cover our archers, attack those blocking them */
        int any_imm = 0;
        bval mod = ai->my_ranged / 15, best_archer = BV_LOWEST;
        for (i = 0; i < ne && !any_imm; i++)
            any_imm = best_attack_outcome(ai, a, enemies[i], &pv, all, NULL).imm;
        for (k = 0; k < nf; k++) {
            const BattleUnit *F = &b->u[(int)friendly[k]];
            uint8_t pri[6];
            int8_t nearby[16], adj[BATTLE_MAX_UNITS];
            int nn = 0, nadj = 0, side_cover, j, c, reach;
            CellDist cover = { -1, 0xFFFFFFFFu };
            unsigned dist;
            bval av;
            if (!u_archer(F))
                continue;
            /* priorityDirections */
            if (!u_wide(A))
                side_cover = 0;
            else if (u_wide(F))
                side_cover = 1;
            else
                side_cover = F->reflect ? ((F->head / BATTLE_W) % 2 == 1) : ((F->head / BATTLE_W) % 2 == 0);
            if (side_cover) {
                static const uint8_t l[6] = { BD_TOP_LEFT, BD_BOTTOM_LEFT, BD_LEFT, BD_TOP_RIGHT, BD_BOTTOM_RIGHT, BD_RIGHT };
                static const uint8_t r[6] = { BD_TOP_RIGHT, BD_BOTTOM_RIGHT, BD_RIGHT, BD_TOP_LEFT, BD_BOTTOM_LEFT, BD_LEFT };
                memcpy(pri, F->reflect ? l : r, 6);
            } else {
                static const uint8_t l[6] = { BD_LEFT, BD_TOP_LEFT, BD_BOTTOM_LEFT, BD_TOP_RIGHT, BD_BOTTOM_RIGHT, BD_RIGHT };
                static const uint8_t r[6] = { BD_RIGHT, BD_TOP_RIGHT, BD_BOTTOM_RIGHT, BD_TOP_LEFT, BD_BOTTOM_LEFT, BD_LEFT };
                memcpy(pri, F->reflect ? l : r, 6);
            }
            for (c = 0; c < 2; c++) {
                int idx = c ? F->tail : F->head;
                if (!bd_valid(idx))
                    continue;
                for (j = 0; j < 6; j++) {
                    int ni, m, dup = 0;
                    if (!bd_dir_valid(idx, pri[j]))
                        continue;
                    ni = bd_neighbour(idx, pri[j]);
                    if (ai->avoid_stacking) {
                        if (!bd_dir_valid(ni, pri[j]))
                            continue;
                        ni = bd_neighbour(ni, pri[j]);
                        if (u_wide(A)) {
                            if (pri[j] == (F->reflect ? BD_LEFT : BD_RIGHT)) {
                                if (!bd_dir_valid(ni, pri[j]))
                                    continue;
                                ni = bd_neighbour(ni, pri[j]);
                            } else if (pri[j] == (F->reflect ? BD_RIGHT : BD_LEFT)) {
                                int ph, pt;
                                if (!pos_get(b, a, ni, &ph, &pt))
                                    continue;
                                if (pos_distance(ph, pt, F->head, F->tail) == 1)
                                    continue;
                            }
                        }
                    }
                    for (m = 0; m < nn; m++)
                        dup |= nearby[m] == ni;
                    if (!dup && nn < 16)
                        nearby[nn++] = (int8_t)ni;
                }
            }
            for (j = 0; j < nn; j++) {
                int ph, pt;
                if (!pos_get(b, a, nearby[j], &ph, &pt) || !bpath_reachable(b, a, ph, pt, 0))
                    continue;
                cover.idx = nearby[j];
                cover.dist = path_dist(b, a, ph, pt);
                break;
            }
            for (j = 0; j < ne; j++)
                if (pos_distance(F->head, F->tail, b->u[(int)enemies[j]].head, b->u[(int)enemies[j]].tail) == 1)
                    adj[nadj++] = enemies[j];
            if (cover.idx == -1 && nadj == 0)
                continue;
            reach = cover.idx != -1;
            dist = cover.dist;
            for (j = 0; j < nadj; j++) {
                CellDist cd = nearest_cell_next_to(ai, a, adj[j]);
                if (cd.idx == -1)
                    continue;
                if (!reach || cd.dist < dist) {
                    reach = 1;
                    dist = cd.dist;
                }
            }
            if (!reach)
                continue;
            if (any_imm && !u_flying(A) && dist > u_speed(A) * 2)
                continue;
            av = u_strength(b, F) - (bval)dist * mod;
            if (av < best_archer)
                continue;
            best_archer = av;
            tg.cell = cover.idx;
            tg.unit = -1;
            {
                Outcome bo;
                outcome_init(&bo);
                for (j = 0; j < nadj; j++) {
                    Outcome o = best_attack_outcome(ai, a, adj[j], &pv, all, NULL);
                    if (outcome_improved(&o, &bo)) {
                        bo = o;
                        tg.cell = o.from;
                        tg.unit = o.imm ? adj[j] : -1;
                    }
                }
            }
            if (!bd_valid(tg.cell))
                continue;
            if (tg.unit >= 0)
                continue;
            if (!u_has(A, MF_NO_ENEMY_RETALIATION) && !u_has(F, MF_AREA_SHOT))
                continue;
            {
                bval bav = 0;
                for (j = 0; j < ne; j++) {
                    int ph, pt;
                    bval v;
                    if (!can_attack_target_from(b, a, enemies[j], tg.cell))
                        continue;
                    if (!pos_reachable(b, a, tg.cell, -1, &ph, &pt))
                        continue;
                    v = optimal_attack_value(ai, a, enemies[j], ph, pt, all);
                    if (bav < v) {
                        bav = v;
                        tg.unit = enemies[j];
                    }
                }
            }
        }
        if (tg.cell != -1)
            return tg;
    }
    { /* 2. attack what can be attacked from our half */
        Outcome bo;
        outcome_init(&bo);
        for (i = 0; i < ne; i++) {
            Outcome o = best_attack_outcome(ai, a, enemies[i], &pv, all, in_defended_area);
            if (!bd_valid(o.from))
                continue;
            if (outcome_improved(&o, &bo)) {
                bo = o;
                tg.cell = o.from;
                tg.unit = o.imm ? enemies[i] : -1;
            }
        }
    }
    return tg;
}

/* --- archers --- */

static int archer_retreat(const Ai *ai, int a, const int8_t *enemies, int ne)
{
    Battle *b = ai->b;
    BattleUnit *A = &b->u[a];
    uint8_t mask[BATTLE_CELLS], present[2 * BATTLE_CELLS], threatened[2 * BATTLE_CELLS], nearest[2 * BATTLE_CELLS];
    uint8_t threats_cur[BATTLE_MAX_UNITS];
    int c, n, k, safest = -1, best_d = 0, best_c = 0, cur_node = node_of(A->head, A->tail), worth = 1;
    unsigned speed;

    for (k = 0; k < ne; k++)
        if (u_flying(&b->u[(int)enemies[k]]))
            return -1;
    memset(present, 0, sizeof present);
    present[cur_node] = 1;
    bpath_all_moves(b, a, mask);
    for (c = 0; c < BATTLE_CELLS; c++) {
        int h, t;
        if (mask[c] && pos_reachable(b, a, c, -1, &h, &t))
            present[node_of(h, t)] = 1;
    }
    memset(threatened, 0, sizeof threatened);
    memset(nearest, 0xFF, sizeof nearest);
    memset(threats_cur, 0, sizeof threats_cur);
    /* UnitRemover: rate the positions without the archer on the board */
    unit_lift(b, a);
    for (k = 0; k < ne; k++) {
        const BattleUnit *E = &b->u[(int)enemies[k]];
        for (n = 0; n < 2 * BATTLE_CELLS; n++) {
            int h = n / 2, t = u_wide(A) ? ((n & 1) ? h + 1 : h - 1) : -1, th;
            unsigned d;
            if (!present[n])
                continue;
            d = pos_distance(h, t, E->head, E->tail);
            th = d == 1 || (!(u_archer(E) && !u_hand_fighting(b, E)) && able_to_approach(ai, enemies[k], h, t));
            if (th) {
                threatened[n] = 1;
                if (n == cur_node)
                    threats_cur[k] = 1;
            }
            if (d < nearest[n])
                nearest[n] = (uint8_t)d;
        }
    }
    unit_put(b, a);
    if (!threatened[cur_node])
        return -1;
    speed = u_speed(A);
    for (k = 0; k < ne; k++) {
        unsigned es;
        if (!threats_cur[k])
            continue;
        es = u_speed2(&b->u[(int)enemies[k]], 0, 1);
        if (es != SPD_STANDING && !(es + 2 < speed))
            worth = 0;
    }
    if (!worth)
        return -1;
    for (n = 0; n < 2 * BATTLE_CELLS; n++) {
        int h = n / 2, dc;
        if (!present[n] || threatened[n])
            continue;
        dc = (int)bd_distance(h, BATTLE_CELLS / 2);
        if (dc == 0)
            dc = 1;
        /* (distance to the nearest enemy, 1 / distance to the centre), lexicographic */
        if (safest < 0 || nearest[n] > best_d || (nearest[n] == best_d && dc < best_c)) {
            safest = h;
            best_d = nearest[n];
            best_c = dc;
        }
    }
    return safest;
}

static int archer_decision(const Ai *ai, int a, BattleCommand *cmd)
{
    Battle *b = ai->b;
    const BattleUnit *A = &b->u[a];
    int8_t enemies[BATTLE_MAX_UNITS];
    int ne = list_units(b, !ai->my, a, 0, enemies), r, i;

    r = archer_retreat(ai, a, enemies, ne);
    if (r != -1) {
        int mv = movement_target(ai, a, r);
        if (mv != A->head) {
            cmd->type = BC_MOVE;
            cmd->cell = (int8_t)mv;
            return 1;
        }
        return 0;
    }
    if (u_hand_fighting(b, A)) {
        int64_t best = INT64_MIN;
        int t = -1;
        for (i = 0; i < ne; i++) {
            const BattleUnit *E = &b->u[(int)enemies[i]];
            uint32_t dmg, ret;
            int64_t diff;
            if (pos_distance(A->head, A->tail, E->head, E->tail) != 1)
                continue;
            dmg = u_potential_damage(b, A, E);
            ret = u_estimate_retaliation(E, dmg);
            diff = (int64_t)dmg - (int64_t)ret;
            if (best < diff) {
                best = diff;
                t = enemies[i];
            }
        }
        if (t >= 0) {
            cmd->type = BC_ATTACK;
            cmd->target = (int8_t)t;
            return 1;
        }
        return 0;
    }
    {
        bval hi = BV_LOWEST;
        int tu = -1, tc = -1, area = u_has(A, MF_AREA_SHOT);
        for (i = 0; i < ne; i++) {
            const BattleUnit *E = &b->u[(int)enemies[i]];
            if (area) {
                int cells[2] = { E->head, E->tail }, k;
                for (k = 0; k < 2; k++) {
                    uint8_t heads[BATTLE_CELLS];
                    int8_t around[6];
                    int m, j, h;
                    bval pr = 0;
                    uint64_t fdmg = 0, edmg = 0;
                    if (cells[k] < 0)
                        continue;
                    memset(heads, 0, sizeof heads);
                    heads[E->head] = 1;
                    m = bd_around(cells[k], around);
                    for (j = 0; j < m; j++) {
                        int o = b->at[(int)around[j]];
                        if (o >= 0)
                            heads[b->u[o].head] = 1;
                    }
                    for (h = 0; h < BATTLE_CELLS; h++) { /* by head cell, as fheroes2 */
                        int o;
                        if (!heads[h] || (o = b->at[h]) < 0)
                            continue;
                        if (ai_extra_logic(ai, A)) {
                            uint32_t d = u_potential_damage(b, A, &b->u[o]);
                            if (d > b->u[o].hp)
                                d = b->u[o].hp;
                            if (A->side == u_cur_side(&b->u[o]))
                                fdmg += d;
                            else
                                edmg += d;
                        }
                        pr += threat(ai, o, a);
                    }
                    if (ai_extra_logic(ai, A) && fdmg >= 3 * edmg)
                        continue; /* dangerous for our own troops */
                    if (hi < pr) {
                        hi = pr;
                        tu = enemies[i];
                        tc = cells[k];
                    }
                }
                continue;
            }
            {
                bval pr = threat(ai, enemies[i], a);
                if (hi < pr) {
                    hi = pr;
                    tu = enemies[i];
                    tc = -1;
                }
            }
        }
        if (tu >= 0) {
            cmd->type = BC_ATTACK;
            cmd->target = (int8_t)tu;
            cmd->tcell = (int8_t)tc;
            cmd->dir = BD_UNKNOWN;
            return 1;
        }
    }
    return 0;
}

/* --- spells --- */

typedef struct {
    int cell;
    bval value;
    int dest;
} SpellOutcome;

static void so_update(SpellOutcome *o, bval v, int cell, int mass)
{
    if (mass) {
        o->value += v;
    } else if (v > o->value) {
        o->value = v;
        o->cell = cell;
    }
}

static unsigned ai_spell_power(const Ai *ai) /* getSpellPower: power + duration artifacts */
{
    return hero_spell_power(ai->b, ai->my) + hero_spell_duration_bonus(ai->hero);
}

static int duration_mult(const Ai *ai, const BattleUnit *t)
{
    return (ai_spell_power(ai) < 2 && (t->modes & BU_MOVED)) ? 0 : 1;
}

static int spell_useless(const Ai *ai, const BattleUnit *u, const int8_t *enemies, int ne, unsigned spell)
{
    int i;

    if (u_immovable(u) && spell != SPELL_ANTIMAGIC)
        return 1;
    switch (spell) {
    case SPELL_BLESS: case SPELL_MASSBLESS: return u_mode(u, BU_BLESS);
    case SPELL_BLOODLUST: return u_mode(u, BU_BLOODLUST);
    case SPELL_CURSE: case SPELL_MASSCURSE: return u_mode(u, BU_CURSE);
    case SPELL_HASTE: case SPELL_MASSHASTE: return u_mode(u, BU_HASTE) || u_speed(u) == SPD_INSTANT;
    case SPELL_SHIELD: case SPELL_MASSSHIELD:
        if (ai_spell_power(ai) == 1) {
            int active = 0;
            for (i = 0; i < ne; i++) {
                const BattleUnit *e = &ai->b->u[(int)enemies[i]];
                if (u_archer(e) && !u_immovable(e) && !(e->modes & BU_MOVED))
                    active++;
            }
            if (!active)
                return 1;
        }
        return u_mode(u, BU_SHIELD);
    case SPELL_SLOW: case SPELL_MASSSLOW: return u_mode(u, BU_SLOW) || u_speed(u) == SPD_CRAWLING;
    case SPELL_STONESKIN: case SPELL_STEELSKIN: return u_mode(u, BU_STONESKIN | BU_STEELSKIN);
    case SPELL_BLIND: case SPELL_PARALYZE: case SPELL_PETRIFY: return u_mode(u, BU_BLIND | BU_PARALYZE | BU_STONE);
    case SPELL_DRAGONSLAYER: return u_mode(u, BU_DRAGONSLAYER);
    case SPELL_ANTIMAGIC: return u_mode(u, BU_ANTIMAGIC);
    case SPELL_BERSERKER: return u_mode(u, BU_BERSERKER);
    case SPELL_HYPNOTIZE: return u_mode(u, BU_HYPNOTIZE);
    case SPELL_MIRRORIMAGE: return u_mode(u, BU_MIRROR_OWNER);
    case SPELL_DISRUPTINGRAY: return u_defense(ai->b, u) <= 1;
    default: return 0;
    }
}

static unsigned speed_after_slow(unsigned s)
{
    switch (s) {
    case SPD_CRAWLING: case SPD_VERYSLOW: return SPD_CRAWLING;
    case SPD_SLOW: case SPD_AVERAGE: return SPD_VERYSLOW;
    case SPD_FAST: case SPD_VERYFAST: return SPD_SLOW;
    case SPD_ULTRAFAST: case SPD_BLAZING: return SPD_AVERAGE;
    case SPD_INSTANT: return SPD_FAST;
    default: return SPD_STANDING;
    }
}

/* spellEffectValue for one unit; ratios in milli */
static bval effect_value(const Ai *ai, unsigned spell, int ti, const int8_t *enemies, int ne, int last, int for_dispel)
{
    const Battle *b = ai->b;
    const BattleUnit *t = &b->u[ti];
    bval ratio = 0;

    if (!for_dispel && (spell_useless(ai, t, enemies, ne, spell) || !u_allow_spell(b, t, spell, ai->my, 0)))
        return 0;
    switch (spell) {
    case SPELL_SLOW: case SPELL_MASSSLOW:
        if (u_archer(t) || ai->attacking_castle) {
            ratio = 10; /* useless against archers and castle defenders */
        } else {
            unsigned cs = u_speed2(t, 0, 1), lost = cs - speed_after_slow(cs);
            ratio = 100 * (bval)lost;
            if ((bval)cs * BV_ONE < ai->my_speed)
                ratio /= 2;
            if (t->modes & BU_HASTE)
                ratio *= 2;
            else if (!u_flying(t))
                ratio /= (bval)bd_edge_distance(t->head, t->reflect);
        }
        break;
    case SPELL_BLIND:
        if (last) {
            if (u_has(t, MF_UNLIMITED_RETALIATION) || !u_retaliation_allowed(t))
                return 0;
            ratio = 400;
        } else {
            ratio = 800;
        }
        break;
    case SPELL_CURSE: case SPELL_MASSCURSE:
        if (um(t)->dmg_min == um(t)->dmg_max)
            return 0;
        ratio = 150;
        break;
    case SPELL_BERSERKER:
        if (last)
            return 0;
        ratio = 850;
        break;
    case SPELL_PARALYZE:
        if (last) {
            if (u_has(t, MF_UNLIMITED_RETALIATION) || !u_retaliation_allowed(t) || duration_mult(ai, t) < 1)
                return 0;
            ratio = 500;
        } else {
            ratio = 850;
        }
        break;
    case SPELL_HYPNOTIZE: ratio = 1500; break;
    case SPELL_DISRUPTINGRAY: {
        unsigned def = u_defense(b, t);
        bval str = u_strength(b, t);
        if (def <= 1)
            return 0;
        ratio = 200;
        if (def <= spell_info(SPELL_DISRUPTINGRAY)->extra)
            ratio = ratio * (bval)(def - 1) / spell_info(SPELL_DISRUPTINGRAY)->extra;
        if (ai->my_str < str && str > 0)
            ratio = bv_muldiv(ratio, ai->my_str, str);
        break;
    }
    case SPELL_HASTE: case SPELL_MASSHASTE: {
        unsigned cs = u_speed2(t, 0, 1);
        ratio = 50 * 2; /* 0.05 * gained speed (2) */
        if ((bval)cs * BV_ONE < ai->enemy_speed)
            ratio *= 2;
        if (t->modes & BU_SLOW)
            ratio *= 2;
        else if (u_archer(t) || ai->defensive)
            ratio /= 2;
        break;
    }
    case SPELL_BLOODLUST: ratio = 100; break;
    case SPELL_BLESS: case SPELL_MASSBLESS:
        if (um(t)->dmg_min == um(t)->dmg_max)
            return 0;
        ratio = 150;
        break;
    case SPELL_STONESKIN: ratio = 100; break;
    case SPELL_STEELSKIN: ratio = 200; break;
    case SPELL_ANTIMAGIC: case SPELL_MIRRORIMAGE: case SPELL_SHIELD: case SPELL_MASSSHIELD: ratio = 0; break;
    default: return 0;
    }
    if ((t->modes & BU_BLESS) && (spell == SPELL_CURSE || spell == SPELL_MASSCURSE)) {
        ratio *= 2;
    } else if ((t->modes & BU_CURSE) && (spell == SPELL_BLESS || spell == SPELL_MASSBLESS)) {
        ratio *= 2;
    } else if (spell == SPELL_ANTIMAGIC && !(t->modes & BU_GOOD_MAGIC) && ai->enemy_spell > 200 * BV_ONE) {
        bval limit = 900;
        unsigned s;
        for (s = 1; s < SPELL_COUNT; s++)
            if (sp_has(s, SPF_RESURRECT) && hero_knows_spell(b, ai->my, s)
                && ai->hero->spell_points >= spell_cost(s, ai->hero) && u_allow_spell(b, t, s, ai->my, 0)) {
                limit = 350;
                break;
            }
        ratio = ai->enemy_spell * 36 / (200 * BV_ONE); /* enemySpell / 200 * 0.036 */
        if (ratio > limit)
            ratio = limit;
        if (ai->enemy_spell > ai->enemy_str)
            ratio = ratio * 3 / 2;
        if (t->modes & BU_BAD_MAGIC)
            ratio *= 2;
    } else if (spell == SPELL_MIRRORIMAGE) {
        ratio = u_archer(t) ? 1000 : u_flying(t) ? 550 : 330;
        if ((bval)u_speed(t) * BV_ONE < ai->enemy_speed) /* it might be destroyed before it acts */
            ratio /= 5;
    } else if (spell == SPELL_BERSERKER && !u_archer(t)) {
        ratio /= (bval)bd_edge_distance(t->head, t->reflect);
    } else if (spell == SPELL_SHIELD || spell == SPELL_MASSSHIELD) {
        ratio = ai->enemy_str > 0 ? bv_muldiv(ai->enemy_ranged, 300, ai->enemy_str) : 0;
        if (u_archer(t))
            ratio = ratio * 5 / 4;
    }
    return bv_muldiv(u_strength(b, t), ratio, BV_ONE) * duration_mult(ai, t);
}

static SpellOutcome effect_value_list(const Ai *ai, unsigned spell, const int8_t *targets, int nt, const int8_t *enemies, int ne)
{
    SpellOutcome o = { -1, 0, -1 };
    int i, mass = sp_has(spell, SPF_MASS);

    for (i = 0; i < nt; i++)
        so_update(&o, effect_value(ai, spell, targets[i], enemies, ne, nt == 1, 0), ai->b->u[(int)targets[i]].head, mass);
    return o;
}

static int current_effects(const BattleUnit *u, uint8_t *out)
{
    static const struct { uint32_t m; uint8_t s; } map[] = {
        { BU_BLESS, SPELL_BLESS }, { BU_CURSE, SPELL_CURSE }, { BU_HASTE, SPELL_HASTE }, { BU_SLOW, SPELL_SLOW },
        { BU_SHIELD, SPELL_SHIELD }, { BU_BLOODLUST, SPELL_BLOODLUST }, { BU_STONESKIN, SPELL_STONESKIN },
        { BU_STEELSKIN, SPELL_STEELSKIN }, { BU_BLIND, SPELL_BLIND }, { BU_PARALYZE, SPELL_PARALYZE },
        { BU_STONE, SPELL_PETRIFY }, { BU_DRAGONSLAYER, SPELL_DRAGONSLAYER }, { BU_BERSERKER, SPELL_BERSERKER },
        { BU_HYPNOTIZE, SPELL_HYPNOTIZE }, { BU_MIRROR_OWNER, SPELL_MIRRORIMAGE },
    };
    int i, n = 0;

    for (i = 0; i < (int)(sizeof map / sizeof map[0]); i++)
        if (u->modes & map[i].m)
            out[n++] = map[i].s;
    return n;
}

static SpellOutcome dispel_value(const Ai *ai, unsigned spell, const int8_t *friendly, int nf, const int8_t *enemies, int ne)
{
    SpellOutcome o = { -1, 0, -1 };
    int mass = sp_has(spell, SPF_MASS), disp = spell == SPELL_DISPEL || spell == SPELL_MASSDISPEL, i, k;
    uint8_t eff[16];

    for (i = 0; i < nf; i++) {
        const BattleUnit *u = &ai->b->u[(int)friendly[i]];
        bval v = 0;
        int n;
        if (!(u->modes & BU_MAGIC))
            continue;
        n = current_effects(u, eff);
        for (k = 0; k < n; k++) {
            bval e = effect_value(ai, eff[k], friendly[i], enemies, ne, 0, 1);
            if (sp_has(eff[k], SPF_ENEMIES))
                v += e;
            else if (disp && sp_has(eff[k], SPF_FRIENDS))
                v -= e;
        }
        so_update(&o, v, u->head, mass);
    }
    if (disp) {
        for (i = 0; i < ne; i++) {
            const BattleUnit *u = &ai->b->u[(int)enemies[i]];
            bval v = 0;
            int n;
            if (!(u->modes & BU_MAGIC))
                continue;
            n = current_effects(u, eff);
            for (k = 0; k < n; k++) {
                bval e = effect_value(ai, eff[k], enemies[i], enemies, ne, ne == 1, 1);
                v += sp_has(eff[k], SPF_FRIENDS) ? e : -e;
            }
            so_update(&o, v, u->head, mass);
        }
    }
    return o;
}

static bval damage_heuristic(const Ai *ai, unsigned spell, uint32_t sdmg, int ui, bval army_str, bval army_speed, int retreating)
{
    const Battle *b = ai->b;
    const BattleUnit *u = &b->u[ui];
    uint32_t dmg = sdmg * (100 - u_magic_resist(b, u, spell, ai->my)) / 100, hp;

    if (dmg == 0)
        return 0;
    if (retreating) {
        if (u->modes & BU_MIRROR_IMAGE)
            return 0;
        return u_monster_strength(b, u) * (bval)u_how_many_killed(u, dmg);
    }
    hp = (u->modes & BU_MIRROR_IMAGE) ? 1 : u->hp;
    if (dmg >= hp) { /* the whole stack: its strength (and its mirror image's) plus a bonus */
        bval str = u_strength(b, u);
        if ((u->modes & BU_MIRROR_OWNER) && u->mirror >= 0)
            str += u_strength(b, &b->u[(int)u->mirror]);
        return str + army_str * (((bval)u_speed(u) * BV_ONE > army_speed) ? 70 : 35) / BV_ONE;
    }
    {
        bval pct = (bval)dmg * BV_ONE / hp;
        if (pct > BV_ONE)
            pct = BV_ONE;
        if (u_immovable(u)) /* penalty for waking it up */
            pct += pct - BV_ONE;
        return bv_muldiv(pct, u_strength(b, u), BV_ONE);
    }
}

static SpellOutcome damage_value(const Ai *ai, unsigned spell, const int8_t *friendly, int nf, const int8_t *enemies, int ne, int retreating)
{
    Battle *b = ai->b;
    uint32_t sdmg = spell_damage_hero(b, spell, ai->my);
    SpellOutcome o = { -1, 0, -1 };
    int i;

    if (sp_has(spell, SPF_SINGLE)) {
        for (i = 0; i < ne; i++)
            so_update(&o, damage_heuristic(ai, spell, sdmg, enemies[i], ai->enemy_str, ai->enemy_speed, retreating),
                      b->u[(int)enemies[i]].head, 0);
    } else if (sp_has(spell, SPF_NOFOCUS)) {
        bval h = 0;
        for (i = 0; i < ne; i++)
            h += damage_heuristic(ai, spell, sdmg, enemies[i], ai->enemy_str, ai->enemy_speed, retreating);
        for (i = 0; i < nf; i++) {
            bval lost = damage_heuristic(ai, spell, sdmg, friendly[i], ai->my_str, ai->my_speed, retreating);
            if (retreating && friendly[i] == ai->cur && lost == u_strength(b, &b->u[(int)friendly[i]]))
                return o;
            h -= lost;
        }
        so_update(&o, h, -1, 0);
    } else {
        SpellTarget t[BATTLE_MAX_UNITS];
        int c;
        for (c = 0; c < BATTLE_CELLS; c++) {
            int n, k, skip = 0;
            bval h = 0;
            if (spell == SPELL_CHAINLIGHTNING) {
                int o2 = b->at[c];
                if (o2 < 0 || b->u[o2].side == ai->my || b->u[o2].head != c
                    || !u_allow_spell(b, &b->u[o2], spell, ai->my, 0))
                    continue;
            }
            n = spell_targets(b, ai->my, spell, c, 0, t);
            for (k = 0; k < n; k++) {
                int ui = t[k].unit;
                if (u_cur_side(&b->u[ui]) == ai->my) {
                    bval lost = damage_heuristic(ai, spell, sdmg, ui, ai->my_str, ai->my_speed, retreating);
                    if (retreating && ui == ai->cur && lost == u_strength(b, &b->u[ui])) {
                        skip = 1;
                        break;
                    }
                    h -= lost;
                } else {
                    h += damage_heuristic(ai, spell, sdmg, ui, ai->enemy_str, ai->enemy_speed, retreating);
                }
            }
            if (!skip)
                so_update(&o, h, c, 0);
        }
    }
    return o;
}

static SpellOutcome resurrect_value(const Ai *ai, unsigned spell)
{
    const Battle *b = ai->b;
    uint32_t restored = spell_resurrect_points(b, spell, ai->my);
    SpellOutcome o = { -1, 0, -1 };
    int i, c;

#define RES_UPDATE(ui)                                                                  \
    do {                                                                                \
        const BattleUnit *u_ = &b->u[ui];                                               \
        uint32_t miss = u_missing_hp(u_);                                               \
        bval v;                                                                         \
        if (miss > restored)                                                            \
            miss = restored;                                                            \
        v = (bval)miss * u_monster_strength(b, u_) / (bval)u_monster_hp(u_);            \
        if (ai->my_str > ai->enemy_str && spell != SPELL_RESURRECT)                     \
            v *= 2;                                                                     \
        so_update(&o, v, u_->head, 0);                                                  \
    } while (0)
    for (i = 0; i < b->nunits; i++)
        if (b->u[i].side == ai->my && u_valid(&b->u[i]) && u_allow_spell(b, &b->u[i], spell, ai->my, 0))
            RES_UPDATE(i);
    for (c = 0; c < BATTLE_CELLS; c++) {
        int g;
        if (!grave_can_resurrect(b, c, spell, ai->my))
            continue;
        g = grave_last_resurrectable(b, c, spell, ai->my);
        if (g >= 0)
            RES_UPDATE(g);
    }
#undef RES_UPDATE
    return o;
}

static SpellOutcome summon_value(const Ai *ai, unsigned spell)
{
    const Battle *b = ai->b;
    SpellOutcome o = { -1, 0, -1 };
    unsigned mon = spell == SPELL_SUMMONEELEMENT ? MON_EARTH_ELEMENT : spell == SPELL_SUMMONAELEMENT ? MON_AIR_ELEMENT
                   : spell == SPELL_SUMMONFELEMENT ? MON_FIRE_ELEMENT : MON_WATER_ELEMENT;
    const MonsterInfo *m = monster_info(mon);

    if (free_position_near_hero(b, ai->my) < 0)
        return o;
    /* Troop::GetStrengthWithBonus(hero attack, defense) */
    o.value = (bval)m->strength100 * (20 + 2 * (bval)(m->attack + b->f[ai->my].attack) + m->defense + b->f[ai->my].defense)
              * spell_summon_count(b, spell, ai->my) / 2;
    if (ai->my_str > ai->enemy_str * 2)
        o.value /= 2;
    return o;
}

static SpellOutcome dragonslayer_value(const Ai *ai, unsigned spell, const int8_t *friendly, int nf, const int8_t *enemies, int ne)
{
    const Battle *b = ai->b;
    SpellOutcome o = { -1, 0, -1 };
    bval es = 0, ds = 0, ratio;
    int i, nd = 0;

    for (i = 0; i < ne; i++) {
        bval s = u_strength(b, &b->u[(int)enemies[i]]);
        if (u_has(&b->u[(int)enemies[i]], MF_DRAGON)) {
            nd++;
            ds += s;
        }
        es += s;
    }
    if (nd == 0 || es <= 0)
        return o;
    /* bloodLustRatio * 5 / 3 * dragons / all */
    ratio = bv_muldiv(100 * (bval)spell_info(spell)->extra / spell_info(SPELL_BLOODLUST)->extra, ds, es);
    for (i = 0; i < nf; i++) {
        const BattleUnit *u = &b->u[(int)friendly[i]];
        if (spell_useless(ai, u, enemies, ne, spell))
            continue;
        so_update(&o, bv_muldiv(u_strength(b, u), ratio, BV_ONE) * duration_mult(ai, u), u->head, 0);
    }
    return o;
}

static SpellOutcome teleport_value(const Ai *ai, const int8_t *enemies, int ne)
{
    Battle *b = ai->b;
    BattleUnit *A = &b->u[ai->cur];
    SpellOutcome o = { -1, 0, -1 };
    Target t = { -1, -1 }, bt = { -1, -1 };
    bval cur, best;

    if ((A->modes & BU_HYPNOTIZE) || ai->defensive || spell_useless(ai, A, enemies, ne, SPELL_TELEPORT) || u_flying(A)
        || u_archer(A))
        return o;
    cur = melee_best(ai, ai->cur, enemies, ne, &t);
    if (cur > BV_ONE / 10)
        return o; /* it can reach some enemy already */
    A->modes |= BU_TELEPORT; /* temporarily: the unit can reach any cell */
    best = melee_best(ai, ai->cur, enemies, ne, &bt);
    A->modes &= ~BU_TELEPORT;
    if (best < BV_ONE / 10 || bt.cell < 0)
        return o;
    o.cell = A->head;
    o.value = u_strength(b, A) / 10; /* bloodLustRatio */
    o.dest = bt.cell;
    return o;
}

/* spellEarthquakeValue */
static SpellOutcome earthquake_value(const Ai *ai, const int8_t *friendly, int nf)
{
    static const uint8_t targets[] = { BS_WALL1, BS_WALL2, BS_WALL3, BS_WALL4, BS_TOWER1, BS_TOWER2, BS_BRIDGE };
    const Battle *b = ai->b;
    SpellOutcome o = { -1, 0, -1 };
    bval melee = 0, v;
    int i, nm = 0, total = 0, left = 0;
    unsigned lo, hi;

    if (!ai->attacking_castle || ai->my_str <= 0 || ai->enemy_str <= 0)
        return o;
    for (i = 0; i < nf; i++) {
        const BattleUnit *u = &b->u[(int)friendly[i]];
        if (!u_flying(u) && !u_archer(u)) {
            nm++;
            melee += u_strength(b, u);
        }
    }
    if (nm == 0)
        return o; /* fliers and archers do not care about the walls */
    for (i = 0; i < (int)sizeof targets; i++) { /* the bridge towers are only cosmetic */
        total++;
        if (siege_condition(b, targets[i], SW_EARTHQUAKE) > 0)
            left++;
    }
    siege_earthquake_range(b->f[ai->my].power, &lo, &hi);
    /* meleeUnits * meleeStrength * meleeRatio * targetRatio * (max - min) / 2 * enemyShooterRatio * 0.2
     * (sic: fheroes2's "average" damage) */
    v = bv_muldiv((bval)nm * melee, melee, ai->my_str);
    v = v * left / total;
    v = v * (bval)(hi - lo) / 2;
    v = bv_muldiv(v, ai->enemy_shooters, ai->enemy_str);
    o.cell = 0;
    o.value = v / 5;
    return o;
}

static bval spell_strategic_value(const Ai *ai, unsigned spell, bval army, unsigned sp, unsigned power)
{
    unsigned cost = spell_info(spell)->cost, casts = cost ? sp / cost : 0;
    bval amount;

    if (casts > 10)
        casts = 10;
    if (casts == 0)
        return 0;
    amount = casts == 1 ? BV_ONE : (bval)casts * BV_ONE - 50 * (bval)casts * casts;
    if (sp_has(spell, SPF_DAMAGE))
        return amount * sp_damage(spell) * power;
    if (sp_has(spell, SPF_RESURRECT | SPF_MASS) || spell == SPELL_BLIND || spell == SPELL_PARALYZE)
        return bv_muldiv(army, amount, 10 * BV_ONE);
    if (sp_has(spell, SPF_SUMMON)) {
        const MonsterInfo *m = monster_info(spell == SPELL_SUMMONEELEMENT ? MON_EARTH_ELEMENT
                                            : spell == SPELL_SUMMONAELEMENT ? MON_AIR_ELEMENT
                                            : spell == SPELL_SUMMONFELEMENT ? MON_FIRE_ELEMENT : MON_WATER_ELEMENT);
        return (bval)m->strength100 * (20 + 2 * m->attack + m->defense) / 2 * spell_info(spell)->extra * power;
    }
    (void)ai;
    return bv_muldiv(army, amount * 4, 100 * BV_ONE);
}

/* HeroBase::GetMagicStrategicValue */
static bval magic_strategic_value(const Ai *ai, int side, bval army)
{
    const Battle *b = ai->b;
    unsigned sp = b->f[side].hero.spell_points, s, power = hero_spell_power(b, side);
    bval best = 0;

    if (!b->f[side].has_hero || sp == 0)
        return 0;
    for (s = 1; s < SPELL_COUNT; s++) {
        bval v;
        if (!sp_has(s, SPF_COMBAT) || !hero_knows_spell(b, side, s))
            continue;
        v = spell_strategic_value(ai, s, army, sp, power);
        if (v > best)
            best = v;
    }
    return best;
}

/* commanderMaximumSpellDamageValue (milli) */
static bval max_spell_damage(const Ai *ai, int side)
{
    const Battle *b = ai->b;
    unsigned s;
    bval best = 0;

    if (!b->f[side].has_hero)
        return 0;
    for (s = 1; s < SPELL_COUNT; s++) {
        bval v;
        if (!sp_has(s, SPF_DAMAGE) || !hero_knows_spell(b, side, s))
            continue;
        if (b->f[side].hero.spell_points < spell_info(s)->cost)
            continue;
        v = (bval)spell_damage_hero(b, s, side) * BV_ONE;
        if (v > best)
            best = v;
    }
    return best;
}

static int commander_can_cast(const Ai *ai)
{
    const Battle *b = ai->b;

    return ai->hero && (!b->f[ai->my].human || human_autocast) && herostats_has_spell_book(ai->hero)
           && !b->f[ai->my].cast_this_round && !spellcast_disabled(b);
}

static int select_spell(const Ai *ai, int retreating, BattleCommand *cmd)
{
    Battle *b = ai->b;
    int8_t friendly[BATTLE_MAX_UNITS], enemies[BATTLE_MAX_UNITS], tfriendly[BATTLE_MAX_UNITS], tenemies[BATTLE_MAX_UNITS];
    int nf = list_units(b, ai->my, -1, 0, friendly), ne = list_units(b, !ai->my, -1, 0, enemies);
    int ntf = list_units(b, ai->my, -1, 1, tfriendly), nte = list_units(b, !ai->my, -1, 1, tenemies);
    bval thr, best_v = 0;
    int best = -1, best_cell = -1, best_dest = -1;
    unsigned s, maxsp = herostats_max_spell_points(ai->hero);

    if (ai->enemy_str <= 0)
        return 0;
    /* conserve spell points: 0.04 * my^2 / enemy */
    thr = bv_muldiv(ai->my_str, ai->my_str, ai->enemy_str) * 4 / 100;
    if (ai->enemy_shooters * 2 > ai->enemy_str)
        thr /= 2;
    if ((unsigned)ai->hero->spell_points * 2 < maxsp)
        thr *= 2;
    for (s = 1; s < SPELL_COUNT; s++) {
        SpellOutcome o;
        bval v;
        unsigned cost;
        if (!sp_has(s, SPF_COMBAT) || spell_disabled(b, ai->my, s) || !hero_knows_spell(b, ai->my, s))
            continue;
        cost = spell_cost(s, ai->hero);
        if (ai->hero->spell_points < cost || (retreating && !sp_has(s, SPF_DAMAGE)))
            continue;
        if (sp_has(s, SPF_DAMAGE))
            o = damage_value(ai, s, friendly, nf, enemies, ne, retreating);
        else if (s == SPELL_CURE || s == SPELL_MASSCURE || s == SPELL_DISPEL || s == SPELL_MASSDISPEL)
            o = dispel_value(ai, s, friendly, nf, enemies, ne);
        else if (sp_has(s, SPF_SUMMON))
            o = summon_value(ai, s);
        else if (sp_has(s, SPF_RESURRECT))
            o = resurrect_value(ai, s);
        else if (s == SPELL_DRAGONSLAYER)
            o = dragonslayer_value(ai, s, friendly, nf, enemies, ne);
        else if (s == SPELL_TELEPORT)
            o = teleport_value(ai, tenemies, nte);
        else if (s == SPELL_EARTHQUAKE)
            o = earthquake_value(ai, friendly, nf);
        else if (sp_has(s, SPF_FRIENDS))
            o = effect_value_list(ai, s, tfriendly, ntf, enemies, ne);
        else if (sp_has(s, SPF_ENEMIES))
            o = effect_value_list(ai, s, tenemies, nte, enemies, ne);
        else
            continue;
        /* value / sqrt(cost / 3) */
        v = retreating ? o.value : bv_muldiv(o.value, BV_ONE, isqrt32((uint32_t)(cost * 1000000u / 3u)));
        if (v > best_v && (retreating || sp_has(s, SPF_RESURRECT) || v > thr)) {
            best_v = v;
            best = (int)s;
            best_cell = o.cell;
            best_dest = o.dest;
        }
    }
    if (best < 0)
        return 0;
    if (!sp_has((unsigned)best, SPF_NOFOCUS) && !battle_can_cast(b, (unsigned)best, best_cell))
        return 0; /* no valid target after all */
    cmd->type = BC_CAST;
    cmd->spell = (uint8_t)best;
    cmd->cell = (int8_t)best_cell;
    cmd->dest = (int8_t)best_dest;
    return 1;
}

/* --- state --- */

static void analyze(Ai *ai)
{
    Battle *b = ai->b;
    const BattleUnit *cu = &b->u[ai->cur];
    bval sum_e = 0, sum_m = 0, area = 0, my_ratio, en_ratio;
    int i, initial = 0, over;

    ai->my = u_cur_side(cu);
    ai->hero = b->f[ai->my].has_hero ? &b->f[ai->my].hero : NULL;
    ai->my_str = ai->enemy_str = ai->my_ranged = ai->enemy_ranged = ai->my_speed = ai->enemy_speed = ai->enemy_spell = 0;
    ai->consider_retreat = ai->defensive = ai->cautious = ai->avoid_stacking = 0;
    for (i = 0; i < b->nunits; i++) {
        const BattleUnit *u = &b->u[i];
        bval s;
        if (u->side == ai->my || !u_valid(u))
            continue;
        s = u_strength(b, u);
        ai->enemy_str += s;
        if (u_archer(u) && !u_immovable(u)) {
            ai->enemy_ranged += s;
            if (u_has(u, MF_AREA_SHOT) && !u_hand_fighting(b, u))
                area += s;
        }
        ai->enemy_speed += (bval)u_speed2(u, 0, 1) * s;
        sum_e += s;
    }
    ai->enemy_shooters = ai->enemy_ranged;
    if (sum_e > 0) {
        ai->enemy_speed = bv_muldiv(ai->enemy_speed, BV_ONE, sum_e);
        ai->avoid_stacking = area * 10 > sum_e;
    }
    for (i = 0; i < b->nunits; i++) {
        const BattleUnit *u = &b->u[i];
        bval s;
        if (u->side != ai->my)
            continue;
        if (u->count > 0 || u->dead > 0)
            initial++;
        s = u_strength(b, u);
        ai->my_speed += (bval)u_speed2(u, 0, 1) * s;
        sum_m += s;
        if (u->count == 0 && u->dead > 0) {
            ai->consider_retreat = 1;
            continue;
        }
        ai->my_str += s;
        if (u_archer(u) && !u_immovable(u))
            ai->my_ranged += s;
    }
    ai->my_shooters = ai->my_ranged;
    if (sum_m > 0)
        ai->my_speed = bv_muldiv(ai->my_speed, BV_ONE, sum_m);
    ai->consider_retreat |= initial < 4;
    ai->attacking_castle = ai->defending_castle = 0;
    if (b->siege.active && siege_any_tower(b)) { /* castle siege modifiers */
        const HeroStats *ah = b->f[0].has_hero ? &b->f[0].hero : NULL;
        int ignores_cover = ah && (herostats_has_artifact(ah, ART_GOLDEN_BOW) || herostats_skill_level(ah, SK_ARCHERY) != SKL_NONE);
        bval towers = 0;
        int t;
        for (t = 0; t < 3; t++)
            if (b->siege.tower[t] == BTS_ACTIVE)
                towers += u_strength(b, &b->siege.tu[t]);
        if (ai->my == 1) { /* the castle's colour */
            ai->defending_castle = 1;
            ai->my_shooters += towers;
            if (!ignores_cover) /* / ( 1 + 50 / 100.0 ); FP: truncated milli */
                ai->enemy_shooters = ai->enemy_shooters * 2 / 3;
        } else {
            ai->attacking_castle = 1;
            ai->enemy_shooters += towers;
            if (!ignores_cover)
                ai->my_shooters = ai->my_shooters * 2 / 3;
        }
    }
    if (ai->hero && ai->my_shooters > BV_ONE)
        ai->my_shooters += max_spell_damage(ai, ai->my);
    if (b->f[!ai->my].has_hero) {
        ai->enemy_spell = magic_strategic_value(ai, !ai->my, ai->my_str);
        ai->enemy_shooters += max_spell_damage(ai, !ai->my);
    }
    if (ai->my_str <= 0 || ai->enemy_str <= 0)
        return;
    my_ratio = bv_muldiv(ai->my_shooters, BV_ONE, ai->my_str);
    en_ratio = bv_muldiv(ai->enemy_shooters, BV_ONE, ai->enemy_str);
    over = u_flying(cu) ? 6 : 10;
    if (!in_defended_area(ai, cu->head, cu->tail))
        ai->defensive = 0;
    else if (ai->my_str > ai->enemy_str * over)
        ai->defensive = 0;
    else if (ai->my_shooters < ai->enemy_shooters)
        ai->defensive = 0;
    else if (ai->defending_castle) /* shooters and the walls: defend */
        ai->defensive = 1;
    else if (my_ratio < 150)
        ai->defensive = 0;
    else if (en_ratio > 660)
        ai->defensive = 0;
    else
        ai->defensive = 1;
    ai->cautious = en_ratio < 150;
}

static int berserk_turn(const Ai *ai, BattleCommand *cmd)
{
    Battle *b = ai->b;
    const BattleUnit *A = &b->u[ai->cur];
    int8_t near[BATTLE_MAX_UNITS];
    uint8_t dist[BATTLE_MAX_UNITS];
    int n = 0, c, i, j, tcell = -1, tunit = -1, mv;

    for (c = 0; c < BATTLE_CELLS; c++) { /* GetNearestTroops */
        int o = b->at[c];
        if (o < 0 || o == ai->cur || b->u[o].head != c)
            continue;
        near[n] = (int8_t)o;
        dist[n] = (uint8_t)pos_distance(A->head, A->tail, b->u[o].head, b->u[o].tail);
        n++;
    }
    for (i = 1; i < n; i++)
        for (j = i; j > 0 && dist[j - 1] > dist[j]; j--) {
            uint8_t d = dist[j];
            int8_t o = near[j];
            dist[j] = dist[j - 1];
            near[j] = near[j - 1];
            dist[j - 1] = d;
            near[j - 1] = o;
        }
    if (n == 0)
        return 0;
    if (u_archer(A) && !u_hand_fighting(b, A)) {
        cmd->type = BC_ATTACK;
        cmd->target = near[0];
        cmd->dir = BD_UNKNOWN;
        return 1;
    }
    for (i = 0; i < n && tcell < 0; i++) {
        CellDist cd = nearest_cell_next_to(ai, ai->cur, near[i]);
        if (cd.idx == -1 || !can_attack_target_from(b, ai->cur, near[i], cd.idx))
            continue;
        tcell = cd.idx;
        tunit = near[i];
    }
    for (i = 0; i < n && tcell < 0; i++) {
        CellDist cd = nearest_cell_next_to(ai, ai->cur, near[i]);
        if (cd.idx != -1)
            tcell = cd.idx;
    }
    if (tcell < 0)
        return 0;
    mv = movement_target(ai, ai->cur, tcell);
    if (tunit >= 0) {
        cmd->type = BC_ATTACK;
        cmd->target = (int8_t)tunit;
        cmd->cell = (int8_t)(A->head == mv ? -1 : mv);
        return 1;
    }
    if (mv == A->head)
        return 0;
    cmd->type = BC_MOVE;
    cmd->cell = (int8_t)mv;
    return 1;
}

static int valuable_artifacts(const HeroStats *h)
{
    int i;

    /* TODO: fheroes2 counts artifacts with any bonus; here any artifact but the Magic Book */
    for (i = 0; i < HERO_ARTIFACTS; i++)
        if (artifact_is_valid(h->artifacts[i]) && h->artifacts[i] != ART_MAGIC_BOOK)
            return 1;
    return 0;
}

static int retreat_ratio_ok(const Ai *ai)
{
    /* _myArmyStrength * getArmyStrengthRatioForAIRetreat >= _enemyArmyStrength */
    bval my = ai->my_str, en = ai->enemy_str;

    switch (ai->b->difficulty) {
    case DIFF_NORMAL: return my * 1000 >= en * 75;
    case DIFF_HARD: case DIFF_EXPERT: return my * 1000 >= en * 85;
    case DIFF_IMPOSSIBLE: return my * 10 >= en;
    default: return my * 6 >= en;
    }
}

int ai_command(Battle *b, BattleCommand *out)
{
    Ai ai;
    const BattleUnit *cu;
    int side;

    memset(out, 0, sizeof *out);
    out->type = BC_SKIP;
    out->target = out->cell = out->tcell = out->dest = -1;
    out->dir = -1;
    memset(&ai, 0, sizeof ai);
    ai.b = b;
    ai.cur = b->cur;
    cu = &b->u[ai.cur];
    side = u_cur_or_army_side(cu);

    /* isLimitOfTurnsExceeded: the attacker retreats after 50 rounds without deaths */
    if (side == 0 && b->turns_left == 0 && can_retreat_side(b, 0)) {
        out->type = BC_RETREAT;
        return BATTLE_OK;
    }
    if (cu->modes & BU_BERSERKER) {
        berserk_turn(&ai, out);
        return BATTLE_OK;
    }
    analyze(&ai);
    if (ai.hero && !b->f[ai.my].captain) { /* retreat or surrender (a hero, not a captain) */
        int outcome = 0; /* 1 retreat, 2 surrender */
        if (ai.consider_retreat && !b->f[ai.my].human && !retreat_ratio_ok(&ai)) {
            int valuable = valuable_artifacts(ai.hero);
            int can_surr = can_surrender_side(b, ai.my) && surrender_cost_side(b, ai.my) <= b->f[ai.my].gold;
            int rehire = b->f[ai.my].can_rehire;
            int total = herostats_attack(ai.hero) + herostats_defense(ai.hero) + herostats_power(ai.hero)
                        + herostats_knowledge(ai.hero);
            if (!can_retreat_side(b, ai.my)) {
                if (can_surr && (valuable || (rehire && total >= 10)))
                    outcome = 2;
            } else if (valuable || (rehire && total >= 10)) {
                outcome = 1;
            }
        }
        if (outcome) {
            if (commander_can_cast(&ai) && select_spell(&ai, 1, out)) { /* farewell spell */
                out->then = (uint8_t)(outcome == 1 ? BC_RETREAT : BC_SURRENDER);
                return BATTLE_OK;
            }
            memset(out, 0, sizeof *out);
            out->type = (uint8_t)(outcome == 1 ? BC_RETREAT : BC_SURRENDER);
            out->target = out->cell = out->tcell = out->dest = -1;
            out->dir = -1;
            return BATTLE_OK;
        }
    }
    if (commander_can_cast(&ai) && select_spell(&ai, 0, out))
        return BATTLE_OK;
    out->type = BC_SKIP;
    if (u_archer(cu)) {
        if (!archer_decision(&ai, ai.cur, out))
            out->type = BC_SKIP;
    } else {
        Target t = ai.defensive ? melee_defense(&ai, ai.cur) : melee_offense(&ai, ai.cur);
        if (t.cell != -1) {
            int mv = movement_target(&ai, ai.cur, t.cell);
            if (t.unit >= 0) {
                int h, tl, tc;
                unsigned dir = BD_UNKNOWN;
                tc = -1;
                if (pos_reachable(b, ai.cur, mv, -1, &h, &tl))
                    optimal_vector(&ai, ai.cur, t.unit, h, tl, &tc, &dir);
                out->type = BC_ATTACK;
                out->target = (int8_t)t.unit;
                out->cell = (int8_t)(cu->head == mv ? -1 : mv);
                out->tcell = (int8_t)tc;
                out->dir = (int8_t)(tc >= 0 ? (int)dir : -1);
            } else if (cu->head != mv) {
                out->type = BC_MOVE;
                out->cell = (int8_t)mv;
            }
        }
    }
    return BATTLE_OK;
}
