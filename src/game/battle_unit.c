/* Battle units, ported from fheroes2 (GPL-2.0-or-later) battle/battle_troop.cpp
 * (Battle::Unit: speed, attack/defense, morale/luck, damage, retaliation, threat evaluation)
 * and army/army_troop.cpp.
 *
 * The damage formula (Unit::CalculateDamageUnit) is computed in double precision by fheroes2
 * and truncated. With exact rational arithmetic about 1.7% of the results come out one point
 * higher (e.g. 20 damage at attack - defense = -16: 20 * 0.19999999999999996 = 3.999...
 * gives 3, not 4), so the formula is evaluated here with an integer emulation of IEEE 754
 * double rounding (SDbl) and gives fheroes2's numbers bit for bit. The AI's heuristics
 * (u_threat, u_strength) use fixed point instead (FP: they can differ from fheroes2 in the
 * last digits, which only matters when two choices are within 0.001 of each other). */
#include "battle_int.h"

#include "rnd.h"

/* --- soft double --- */

#define SD_HIDDEN (1ull << 52)

typedef struct {
    uint64_t hi, lo;
} U128;

static U128 mul64(uint64_t a, uint64_t b)
{
    uint64_t a0 = a & 0xFFFFFFFFu, a1 = a >> 32, b0 = b & 0xFFFFFFFFu, b1 = b >> 32;
    uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
    uint64_t mid = (p00 >> 32) + (p01 & 0xFFFFFFFFu) + (p10 & 0xFFFFFFFFu);
    U128 r;

    r.lo = (p00 & 0xFFFFFFFFu) | (mid << 32);
    r.hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    return r;
}

static int bitlen32(uint32_t v)
{
    int n = 0;

    while (v) {
        n++;
        v >>= 1;
    }
    return n;
}

/* Not a loop over the uint64_t: bebbo's m68k gcc 6.5 miscompiles that at -O1 and above (it
 * returned 1 for 0x2d000000000). */
static int bitlen64(uint64_t v)
{
    uint32_t h = (uint32_t)(v >> 32);

    return h ? 32 + bitlen32(h) : bitlen32((uint32_t)v);
}

/* Round the 128-bit integer v times 2^e to 53 significant bits, nearest even. */
static SDbl sd_round(U128 v, int e)
{
    SDbl r;
    int len = v.hi ? 64 + bitlen64(v.hi) : bitlen64(v.lo), s, hb;
    uint64_t m, bit, below;

    if (len == 0) {
        r.m = 0;
        r.e = 0;
        return r;
    }
    if (len <= 53) {
        r.m = v.lo << (53 - len);
        r.e = e - (53 - len);
        return r;
    }
    s = len - 53;
    /* m = v >> s; compare the s discarded bits with half */
    if (s >= 64) {
        m = v.hi >> (s - 64);
    } else {
        m = (v.lo >> s) | (s ? v.hi << (64 - s) : 0);
    }
    /* the discarded bits against half: the bit below m (hb) and whether anything is below it */
    hb = s - 1;
    if (hb >= 64) {
        bit = (v.hi >> (hb - 64)) & 1;
        below = v.lo != 0 || (hb > 64 && (v.hi & ((1ull << (hb - 64)) - 1)) != 0);
    } else {
        bit = (v.lo >> hb) & 1;
        below = hb > 0 && (v.lo & ((1ull << hb) - 1)) != 0;
    }
    if (bit && (below || (m & 1))) /* above half, or exactly half and odd */
        m++;
    if (m >> 53) {
        m >>= 1;
        s++;
    }
    r.m = m;
    r.e = e + s;
    return r;
}

SDbl sd_from_u(uint64_t v)
{
    U128 x;

    x.hi = 0;
    x.lo = v;
    return sd_round(x, 0);
}

SDbl sd_from_bits(uint64_t bits)
{
    SDbl r;

    r.m = (bits & (SD_HIDDEN - 1)) | SD_HIDDEN;
    r.e = (int)((bits >> 52) & 0x7FF) - 1075;
    return r;
}

SDbl sd_mul(SDbl a, SDbl b)
{
    if (a.m == 0 || b.m == 0) {
        SDbl z = { 0, 0 };
        return z;
    }
    return sd_round(mul64(a.m, b.m), a.e + b.e);
}

SDbl sd_mul_u(SDbl a, uint32_t v)
{
    return sd_mul(a, sd_from_u(v));
}

SDbl sd_div_u(SDbl a, uint32_t v)
{
    /* v <= 255: (m << 11) / v keeps at least 56 bits, the remainder is the sticky bit */
    uint64_t n = a.m << 11, q, rem;
    U128 x;

    if (a.m == 0 || v == 0)
        return a;
    q = n / v;
    rem = n % v;
    x.hi = q >> 63;
    x.lo = (q << 1) | (rem != 0);
    return sd_round(x, a.e - 12);
}

SDbl sd_add(SDbl a, SDbl b)
{
    U128 x;
    int d;

    if (a.m == 0)
        return b;
    if (b.m == 0)
        return a;
    if (a.e < b.e) {
        SDbl t = a;
        a = b;
        b = t;
    }
    d = a.e - b.e;
    if (d >= 56)
        return a; /* b is below half an ulp of a */
    /* a.m << d is below 2^109 */
    if (d >= 64) {
        x.hi = a.m << (d - 64);
        x.lo = 0;
    } else {
        x.lo = a.m << d;
        x.hi = d ? a.m >> (64 - d) : 0;
    }
    x.lo += b.m;
    if (x.lo < b.m)
        x.hi++;
    return sd_round(x, b.e);
}

SDbl sd_scale2(SDbl a, int k)
{
    if (a.m)
        a.e += k;
    return a;
}

uint32_t sd_trunc_u32(SDbl a)
{
    uint64_t v;

    if (a.m == 0 || a.e <= -64)
        return 0;
    if (a.e >= 0)
        return a.e > 11 ? UINT32_MAX : (a.m << a.e) > UINT32_MAX ? UINT32_MAX : (uint32_t)(a.m << a.e);
    v = a.m >> -a.e;
    return v > UINT32_MAX ? UINT32_MAX : (uint32_t)v;
}

/* 1 + (0 < r ? 0.1 * min(r, 20) : 0.05 * max(r, -16)) as doubles, r = -16..20 */
static const uint64_t attack_factor[37] = {
    0x3fc9999999999998ull, 0x3fd0000000000000ull, 0x3fd3333333333332ull,
    0x3fd6666666666666ull, 0x3fd9999999999998ull, 0x3fdcccccccccccccull,
    0x3fe0000000000000ull, 0x3fe199999999999aull, 0x3fe3333333333333ull,
    0x3fe4ccccccccccccull, 0x3fe6666666666666ull, 0x3fe8000000000000ull,
    0x3fe999999999999aull, 0x3feb333333333333ull, 0x3feccccccccccccdull,
    0x3fee666666666666ull, 0x3ff0000000000000ull, 0x3ff199999999999aull,
    0x3ff3333333333333ull, 0x3ff4cccccccccccdull, 0x3ff6666666666666ull,
    0x3ff8000000000000ull, 0x3ff999999999999aull, 0x3ffb333333333334ull,
    0x3ffccccccccccccdull, 0x3ffe666666666666ull, 0x4000000000000000ull,
    0x4000cccccccccccdull, 0x400199999999999aull, 0x4002666666666666ull,
    0x4003333333333334ull, 0x4004000000000000ull, 0x4004cccccccccccdull,
    0x400599999999999aull, 0x4006666666666666ull, 0x4007333333333334ull,
    0x4008000000000000ull,
};

/* --- unit properties --- */

const HeroStats *u_commander(const Battle *b, const BattleUnit *u)
{
    return b->f[u->side].has_hero ? &b->f[u->side].hero : NULL;
}

int u_cur_side(const BattleUnit *u)
{
    if (u->modes & BU_BERSERKER)
        return SIDE_NONE;
    if (u->modes & BU_HYPNOTIZE)
        return !u->side;
    return u->side;
}

int u_cur_or_army_side(const BattleUnit *u)
{
    int s = u_cur_side(u);

    return s == SIDE_NONE ? u->side : s;
}

int u_flying(const BattleUnit *u)
{
    return (u_has(u, MF_FLYING) && !(u->modes & BU_SLOW)) || (u->modes & BU_TELEPORT);
}

static unsigned slower_speed(unsigned s) /* Speed::getSlowerSpeed */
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

unsigned u_speed2(const BattleUnit *u, int skip_standing, int skip_moved)
{
    unsigned s;

    if (!skip_standing) {
        uint32_t m = BU_BLIND | BU_PARALYZE_MAGIC | (skip_moved ? 0 : BU_MOVED);
        if (u->count == 0 || (u->modes & m))
            return SPD_STANDING;
    }
    s = um(u)->speed;
    if (u->modes & BU_HASTE)
        return s + 2; /* Haste extraValue */
    if (u->modes & BU_SLOW)
        return slower_speed(s); /* Slow extraValue 0 */
    return s;
}

unsigned u_attack(const Battle *b, const BattleUnit *u)
{
    unsigned r = um(u)->attack + (b->f[u->side].has_hero ? b->f[u->side].attack : 0);

    if (u->modes & BU_BLOODLUST)
        r += spell_info(SPELL_BLOODLUST)->extra;
    if (u_tower(u)) /* Tower::GetAttack: + mage guild level */
        r += b->siege.tower_bonus;
    return r;
}

unsigned u_defense(const Battle *b, const BattleUnit *u)
{
    unsigned r = um(u)->defense + (b->f[u->side].has_hero ? b->f[u->side].defense : 0);

    if (u->modes & BU_STONESKIN)
        r += spell_info(SPELL_STONESKIN)->extra;
    else if (u->modes & BU_STEELSKIN)
        r += spell_info(SPELL_STEELSKIN)->extra;
    if (u->disrupt) {
        unsigned step = u->disrupt * (unsigned)spell_info(SPELL_DISRUPTINGRAY)->extra;
        r = step >= r ? 1 : r - step;
    }
    if (siege_moat(b, u->head, u) || siege_moat(b, u->tail, u)) { /* GetBattleMoatReduceDefense */
        r = 3 >= r ? 1 : r - 3;
    }
    return r;
}

int u_morale(const Battle *b, const BattleUnit *u)
{
    int m;

    if (!u_affected_by_morale(u))
        return 0; /* Troop::GetMorale: Morale::NORMAL */
    m = b->f[u->side].morale;
    if (force_has_monster(b, !u->side, MON_BONE_DRAGON) && m > -3)
        m--;
    return m;
}

int u_luck(const Battle *b, const BattleUnit *u)
{
    return b->f[u->side].luck;
}

int u_hand_fighting(const Battle *b, const BattleUnit *u)
{
    int8_t around[8];
    int i, n = u_tower(u) ? 0 : pos_around(u->head, u->tail, around); /* towers never fight in melee */
    int cs = u_cur_side(u);

    for (i = 0; i < n; i++) {
        int o = b->at[(int)around[i]];
        if (o >= 0 && b->u[o].side != cs)
            return 1;
    }
    return 0;
}

int u_hand_fighting2(const BattleUnit *a, const BattleUnit *d)
{
    if (u_tower(a) || u_tower(d))
        return 0;
    return pos_distance(a->head, a->tail, d->head, d->tail) == 1;
}

int u_double_attack(const Battle *b, const BattleUnit *u)
{
    if (!u_archer(u) || u_hand_fighting(b, u))
        return u_has(u, MF_DOUBLE_MELEE_ATTACK);
    if (u_has(u, MF_DOUBLE_SHOOTING))
        return u->shots > 1;
    return 0;
}

int u_retaliation_allowed(const BattleUnit *u)
{
    if (u->modes & BU_HYPNOTIZE)
        return 0;
    if ((u->modes & BU_BLIND) && !u->blind_ret)
        return 0;
    if (u->modes & BU_PARALYZE_MAGIC)
        return 0;
    return !(u->modes & BU_RETALIATED);
}

unsigned u_monster_hp(const BattleUnit *u)
{
    return um(u)->hp;
}

int u_have_damage(const BattleUnit *u)
{
    return u->hp < (uint32_t)u->max_count * u_monster_hp(u);
}

uint32_t u_missing_hp(const BattleUnit *u)
{
    uint32_t total = (uint32_t)u->max_count * u_monster_hp(u);

    return total > u->hp ? total - u->hp : 0;
}

uint32_t u_count_from_hp(const BattleUnit *u, uint32_t hp)
{
    uint32_t one = u_monster_hp(u);

    if (hp == 0 || one == 0)
        return 0;
    return hp / one + (hp % one != 0);
}

/* --- damage --- */

uint32_t u_calc_damage(const Battle *b, const BattleUnit *a, const BattleUnit *e, uint32_t base)
{
    SDbl dmg = sd_from_u(base);
    int r;
    uint32_t res;

    if (u_archer(a)) {
        if (!u_hand_fighting(b, a) && !u_hand_fighting2(a, e)) {
            const HeroStats *h = u_commander(b, a);
            if (h) /* dmg += dmg * archery / 100 */
                dmg = sd_add(dmg, sd_div_u(sd_mul_u(dmg, herostats_skill_value(h, SK_ARCHERY)), 100));
            if (siege_shooting_penalty(b, a, e)) /* dmg *= 1 - 50 / 100.0: castle walls */
                dmg = sd_scale2(dmg, -1);
            if (!u_tower(a) && (e->modes & BU_SHIELD)) /* Shield does not stop the towers */
                dmg = sd_div_u(dmg, spell_info(SPELL_SHIELD)->extra);
        } else if (!u_has(a, MF_NO_MELEE_PENALTY)) {
            dmg = sd_scale2(dmg, -1);
        }
    }
    if (a->blind_ret) /* dmg = dmg * ( 100 - Blind extraValue ) / 100 */
        dmg = sd_div_u(sd_mul_u(dmg, 100u - spell_info(SPELL_BLIND)->extra), 100);
    if (e->modes & BU_STONE)
        dmg = sd_scale2(dmg, -1);
    if ((u_has(a, MF_DOUBLE_DAMAGE_TO_UNDEAD) && u_has(e, MF_UNDEAD))
        || (u_has(a, MF_EARTH_CREATURE) && (um(e)->weak & MW_DOUBLE_DAMAGE_FROM_EARTH_CREATURES))
        || (u_has(a, MF_AIR_CREATURE) && (um(e)->weak & MW_DOUBLE_DAMAGE_FROM_AIR_CREATURES))
        || (u_has(a, MF_FIRE_CREATURE) && (um(e)->weak & MW_DOUBLE_DAMAGE_FROM_FIRE_CREATURES))
        || (u_has(a, MF_WATER_CREATURE) && (um(e)->weak & MW_DOUBLE_DAMAGE_FROM_WATER_CREATURES)))
        dmg = sd_scale2(dmg, 1);
    r = (int)u_attack(b, a) - (int)u_defense(b, e);
    if (u_has(e, MF_DRAGON) && (a->modes & BU_DRAGONSLAYER))
        r += spell_info(SPELL_DRAGONSLAYER)->extra;
    if (r > 20)
        r = 20;
    if (r < -16)
        r = -16;
    dmg = sd_mul(dmg, sd_from_bits(attack_factor[r + 16]));
    res = sd_trunc_u32(dmg);
    return res ? res : 1;
}

uint32_t u_min_damage(const Battle *b, const BattleUnit *a, const BattleUnit *e)
{
    return u_calc_damage(b, a, e, (uint32_t)um(a)->dmg_min * a->count);
}

uint32_t u_max_damage(const Battle *b, const BattleUnit *a, const BattleUnit *e)
{
    return u_calc_damage(b, a, e, (uint32_t)um(a)->dmg_max * a->count);
}

uint32_t u_potential_damage(const Battle *b, const BattleUnit *a, const BattleUnit *e)
{
    if (a->modes & BU_CURSE)
        return u_min_damage(b, a, e);
    if (a->modes & BU_BLESS)
        return u_max_damage(b, a, e);
    return (u_min_damage(b, a, e) + u_max_damage(b, a, e)) / 2;
}

uint32_t u_get_damage(Battle *b, const BattleUnit *a, const BattleUnit *e)
{
    uint32_t r;

    if (a->modes & BU_BLESS)
        r = u_max_damage(b, a, e);
    else if (a->modes & BU_CURSE)
        r = u_min_damage(b, a, e);
    else
        r = rnd_range(&b->rng, u_min_damage(b, a, e), u_max_damage(b, a, e));
    if (a->modes & BU_LUCK_GOOD)
        r = r > UINT32_MAX / 2 ? UINT32_MAX : r * 2;
    else if (a->modes & BU_LUCK_BAD)
        r /= 2;
    return r ? r : 1;
}

uint32_t u_how_many_killed(const BattleUnit *u, uint32_t dmg)
{
    if (u->modes & BU_MIRROR_IMAGE)
        return u->count;
    return dmg >= u->hp ? u->count : u->count - u_count_from_hp(u, u->hp - dmg);
}

uint32_t u_estimate_retaliation(const BattleUnit *u, uint32_t taken)
{
    uint32_t left, per, r;

    if (taken >= u->hp)
        return 0;
    if (u->modes & (BU_RETALIATED | BU_MIRROR_IMAGE | BU_HYPNOTIZE))
        return 0;
    if ((u->modes & BU_PARALYZE_MAGIC) && !u_has(u, MF_UNLIMITED_RETALIATION))
        return 0;
    left = u_count_from_hp(u, u->hp - taken);
    if (u->modes & BU_CURSE)
        per = um(u)->dmg_min;
    else if (u->modes & BU_BLESS)
        per = um(u)->dmg_max;
    else
        per = (um(u)->dmg_min + um(u)->dmg_max) / 2u;
    r = left * per;
    if (u->modes & BU_BLIND)
        r = r * (100u - spell_info(SPELL_BLIND)->extra) / 100u;
    return r;
}

int u_spell_caster(const BattleUnit *u, unsigned *spell, unsigned *percent)
{
    const MonsterInfo *m = um(u);

    if (!(m->flags & MF_SPELL_CASTER))
        return 0;
    /* monster.c lists the Medusa's spell as 73; fheroes2 Spell::PETRIFY is 72 */
    *spell = u->monster == MON_MEDUSA ? SPELL_PETRIFY : m->spell;
    *percent = m->spell_chance;
    return 1;
}

/* --- strength and threat (AI) --- */

bval u_monster_strength(const Battle *b, const BattleUnit *u)
{
    /* base * (1 + attack * 0.1 + defense * 0.05) with base = strength100 / 100, in milli */
    return (bval)um(u)->strength100 * (20 + 2 * (bval)u_attack(b, u) + u_defense(b, u)) / 2;
}

bval u_strength(const Battle *b, const BattleUnit *u)
{
    return (bval)um(u)->strength100 * (20 + 2 * (bval)u_attack(b, u) + u_defense(b, u)) * u->count / 2;
}

/* Unit::evaluateThreatForUnit: how dangerous attacker is to defender (milli damage). */
bval u_threat(const Battle *b, const BattleUnit *a, const BattleUnit *d)
{
    uint32_t dmg = u_potential_damage(b, a, d);
    bval t = (bval)dmg * BV_ONE;
    unsigned spell, pct;

    if (!u_tower(d) && !u_flying(a) && !u_archer(a)) {
        unsigned speed = u_speed2(a, 1, 0);
        unsigned dist = pos_distance(a->head, a->tail, d->head, d->tail);
        if (speed > 0 && dist > speed + 1) /* t /= 1.5 * dist / speed */
            t = t * 2 * speed / (3 * (bval)dist);
    }
    if (u_double_attack(b, a)) {
        uint32_t ret = 0;
        if (!u_tower(d) && !u_has(a, MF_NO_ENEMY_RETALIATION) && !(u_archer(a) && !u_hand_fighting(b, a)))
            ret = u_estimate_retaliation(d, dmg);
        if (ret > 0) {
            if (ret < a->hp) /* t += t * (1 - min(ret / hp, 1)) */
                t += t * (bval)(a->hp - ret) / a->hp;
        } else {
            t *= 2;
        }
    }
    if (u_has(a, MF_ENEMY_HALVING))
        t *= 2;
    if (u_has(a, MF_SOUL_EATER))
        t *= 3;
    if (u_has(a, MF_HP_DRAIN))
        t = t * 13 / 10;
    if (u_spell_caster(a, &spell, &pct)) {
        uint32_t ddmg;
        if (d->modes & BU_CURSE)
            ddmg = (uint32_t)um(d)->dmg_min * d->count;
        else if (d->modes & BU_BLESS)
            ddmg = (uint32_t)um(d)->dmg_max * d->count;
        else
            ddmg = ((uint32_t)um(d)->dmg_min * d->count + (uint32_t)um(d)->dmg_max * d->count) / 2;
        switch (spell) {
        case SPELL_BLIND: case SPELL_PARALYZE: case SPELL_PETRIFY:
            if (u_allow_spell(b, d, spell, -1, 0))
                t += (bval)ddmg * BV_ONE * pct / 100;
            break;
        case SPELL_CURSE:
            if (u_allow_spell(b, d, spell, -1, 0))
                t += (bval)ddmg * BV_ONE * pct / 1000;
            break;
        default:
            break;
        }
    }
    if (a->modes & BU_MIRROR_IMAGE)
        t *= 10;
    if (a->side == u_cur_side(d))
        t *= -2;
    else if (a->side != u_cur_side(a))
        t = -t;
    else if (u_immovable(a))
        t = 0;
    else if (a->modes & BU_MOVED)
        t = t * 4 / 5;
    return t;
}

/* --- modes --- */

static int mode_bit(uint32_t mode)
{
    int i = 0;

    while (i < 31 && !(mode & (1u << i)))
        i++;
    return i;
}

void u_add_affection(BattleUnit *u, uint32_t mode, unsigned duration)
{
    u->modes |= mode;
    u->aff |= mode;
    u->dur[mode_bit(mode)] = (uint8_t)(duration > 255 ? 255 : duration);
}

void u_remove_affection(BattleUnit *u, uint32_t mode)
{
    u->modes &= ~mode;
    u->aff &= ~mode;
}

void u_replace_affection(BattleUnit *u, uint32_t old_mode, uint32_t mode, unsigned duration)
{
    u_remove_affection(u, old_mode);
    u_add_affection(u, mode, duration);
}

/* --- hit points --- */

uint32_t u_apply_damage_raw(Battle *b, int ui, uint32_t dmg)
{
    BattleUnit *u = &b->u[ui];
    uint32_t killed;

    if (dmg == 0 || u->count == 0)
        return 0;
    killed = u_how_many_killed(u, dmg);
    if (u->modes & BU_PARALYZE_MAGIC) {
        if (!u_has(u, MF_UNLIMITED_RETALIATION))
            u->modes |= BU_RETALIATED;
        u->modes |= BU_MOVED;
        u_remove_affection(u, BU_PARALYZE_MAGIC);
    }
    if (u->modes & BU_BLIND) {
        u->modes |= BU_MOVED;
        u_remove_affection(u, BU_BLIND);
    }
    if (killed >= u->count) {
        u->dead = (uint16_t)(u->dead + u->count > 0xFFFF ? 0xFFFF : u->dead + u->count);
        u->count = 0;
    } else {
        u->dead = (uint16_t)(u->dead + killed > 0xFFFF ? 0xFFFF : u->dead + killed);
        u->count = (uint16_t)(u->count - killed);
    }
    if (u->modes & BU_MIRROR_IMAGE)
        u->hp = 0;
    else
        u->hp -= dmg < u->hp ? dmg : u->hp;
    if ((u->modes & BU_MIRROR_OWNER) && u->count == 0 && u->mirror >= 0 && b->u[(int)u->mirror].count)
        u_apply_damage_raw(b, u->mirror, 1); /* the image goes with its owner */
    return killed;
}

uint32_t u_resurrect(BattleUnit *u, uint32_t points, int allow_exceed, int temporary)
{
    uint32_t newcount = u_count_from_hp(u, u->hp + points), res;

    if (newcount > 0xFFFF)
        newcount = 0xFFFF;
    res = newcount > u->count ? newcount - u->count : 0;
    u->count = (uint16_t)newcount;
    u->hp += points;
    if (allow_exceed) {
        if (u->count > u->max_count)
            u->max_count = u->count;
    } else if (u->count > u->max_count) {
        res -= u->count - u->max_count;
        u->count = u->max_count;
        u->hp = (uint32_t)u_monster_hp(u) * u->count;
    }
    if (!temporary)
        u->dead = (uint16_t)(u->dead - (res < u->dead ? res : u->dead));
    return res;
}

/* --- morale and luck --- */

void u_set_random_morale(Battle *b, BattleUnit *u)
{
    int m = u_morale(b, u);

    if (m > 0 && (int)rnd_range(&b->rng, 1, 24) <= m) {
        u->modes |= BU_MORALE_GOOD;
    } else if (m < 0 && (int)rnd_range(&b->rng, 1, 12) <= -m) {
        /* AI troops suffer bad morale only 3 times out of 4 */
        if (b->f[u->side].human || rnd_range(&b->rng, 1, 4) != 1)
            u->modes |= BU_MORALE_BAD;
    }
}

void u_set_random_luck(Battle *b, BattleUnit *u)
{
    int l = u_luck(b, u), chance = (int)rnd_range(&b->rng, 1, 24);

    if (l > 0 && chance <= l)
        u->modes |= BU_LUCK_GOOD;
    else if (l < 0 && chance <= -l)
        u->modes |= BU_LUCK_BAD;
}

/* --- public queries --- */

int battle_unit_valid(const BattleUnit *u) { return u_valid(u); }
unsigned battle_unit_speed(const Battle *b, int unit) { return u_speed2(&b->u[unit], 1, 0); }
unsigned battle_unit_attack(const Battle *b, int unit) { return u_attack(b, &b->u[unit]); }
unsigned battle_unit_defense(const Battle *b, int unit) { return u_defense(b, &b->u[unit]); }
int battle_unit_flying(const Battle *b, int unit) { return u_flying(&b->u[unit]); }
int battle_unit_morale(const Battle *b, int unit) { return u_morale(b, &b->u[unit]); }
int battle_unit_luck(const Battle *b, int unit) { return u_luck(b, &b->u[unit]); }

unsigned battle_unit_top_hp(const Battle *b, int unit)
{
    const BattleUnit *u = &b->u[unit];

    return u->count ? u->hp - (uint32_t)(u->count - 1) * u_monster_hp(u) : 0;
}

int battle_unit_can_shoot(const Battle *b, int unit)
{
    const BattleUnit *u = &b->u[unit];

    return u_valid(u) && u_archer(u) && !u_hand_fighting(b, u);
}

int battle_unit_at(const Battle *b, int cell)
{
    return bd_valid(cell) ? b->at[cell] : -1;
}
