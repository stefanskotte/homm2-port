/* Combat spells, ported from fheroes2 (GPL-2.0-or-later): spell/spell.cpp (the spell table
 * and its classifications), spell/spell_info.cpp (damage, resurrection, summoning points),
 * monster/monster_info.cpp (getSpellResistance), battle/battle_troop.cpp (Unit::ApplySpell,
 * GetMagicResist, AllowApplySpell, CalculateSpellDamage), battle/battle_action.cpp
 * (Arena::GetTargetsForSpell, chain lightning, summoning) and battle_arena.cpp
 * (isDisableCastSpell, the graveyard).
 *
 * Earthquake (sieges only) is in battle_siege.c. TODO: spells from spell scrolls. */
#include "battle_int.h"

#include <string.h>

#include "rnd.h"

#define C SPF_COMBAT
#define D SPF_DAMAGE
#define FR SPF_FRIENDS
#define EN SPF_ENEMIES
#define MA (SPF_MASS | SPF_NOFOCUS)
#define SI SPF_SINGLE
#define NF SPF_NOFOCUS
#define MI SPF_MIND
#define EL SPF_ELEMENTAL

const SpellInfo spell_table[SPELL_COUNT] = {
    { "Unknown", 0, 0, 0, 0, 0 },
    { "Fireball", 9, 10, 3, 8, C | D | EL | SPF_FIRE },
    { "Fireblast", 15, 10, 4, 9, C | D | EL | SPF_FIRE },
    { "Lightning Bolt", 7, 25, 2, 4, C | D | SI | EN | EL },
    { "Chain Lightning", 15, 40, 4, 5, C | D | EN | EL },
    { "Teleport", 9, 0, 3, 10, C | SI | FR },
    { "Cure", 6, 5, 1, 6, C | SI | FR | SPF_RESTORE },
    { "Mass Cure", 15, 5, 4, 60, C | MA | FR | SPF_RESTORE },
    { "Resurrect", 12, 50, 4, 13, C | SI | FR | SPF_ALIVE | SPF_RESURRECT },
    { "Resurrect True", 15, 50, 5, 12, C | SI | FR | SPF_ALIVE | SPF_RESURRECT },
    { "Haste", 3, 2, 1, 14, C | SI | FR },
    { "Mass Haste", 10, 2, 3, 61, C | MA | FR },
    { "Slow", 3, 0, 1, 1, C | SI | EN },
    { "Mass Slow", 15, 0, 4, 62, C | MA | EN },
    { "Blind", 6, 50, 2, 21, C | SI | EN | MI },
    { "Bless", 3, 0, 1, 7, C | SI | FR | SPF_ALIVE },
    { "Mass Bless", 12, 0, 3, 63, C | MA | FR | SPF_ALIVE },
    { "Stoneskin", 3, 3, 1, 31, C | SI | FR },
    { "Steelskin", 6, 5, 2, 30, C | SI | FR },
    { "Curse", 3, 0, 1, 3, C | SI | EN | SPF_ALIVE },
    { "Mass Curse", 12, 0, 3, 64, C | MA | EN | SPF_ALIVE },
    { "Holy Word", 9, 10, 3, 22, C | D | NF | SPF_UNDEAD },
    { "Holy Shout", 12, 20, 4, 23, C | D | NF | SPF_UNDEAD },
    { "Anti-Magic", 7, 0, 3, 17, C | SI | FR },
    { "Dispel Magic", 5, 0, 1, 18, C | SI },
    { "Mass Dispel", 12, 0, 3, 73, C | MA },
    { "Magic Arrow", 3, 10, 1, 38, C | D | SI | EN },
    { "Berserker", 12, 0, 4, 19, C | SI | EN | MI },
    { "Armageddon", 20, 50, 5, 16, C | D | NF },
    { "Elemental Storm", 15, 25, 4, 11, C | D | NF | EL },
    { "Meteor Shower", 15, 25, 4, 24, C | D },
    { "Paralyze", 9, 0, 3, 20, C | SI | EN | MI },
    { "Hypnotize", 15, 25, 5, 37, C | SI | EN | MI },
    { "Cold Ray", 6, 20, 2, 36, C | D | SI | EN | EL | SPF_COLD },
    { "Cold Ring", 9, 10, 3, 35, C | D | EL | SPF_COLD },
    { "Disrupting Ray", 7, 3, 2, 34, C | SI | EN },
    { "Death Ripple", 6, 5, 2, 29, C | D | NF | SPF_ALIVE },
    { "Death Wave", 10, 10, 3, 28, C | D | NF | SPF_ALIVE },
    { "Dragon Slayer", 6, 5, 2, 32, C | SI | FR },
    { "Blood Lust", 3, 3, 1, 27, C | SI | FR },
    { "Animate Dead", 10, 50, 3, 25, C | SI | FR | SPF_UNDEAD | SPF_RESURRECT },
    { "Mirror Image", 25, 0, 5, 26, C | SI | FR },
    { "Shield", 3, 2, 1, 15, C | SI | FR },
    { "Mass Shield", 7, 0, 4, 65, C | MA | FR },
    { "Summon Earth Elemental", 30, 3, 5, 56, C | NF | SPF_SUMMON },
    { "Summon Air Elemental", 30, 3, 5, 57, C | NF | SPF_SUMMON },
    { "Summon Fire Elemental", 30, 3, 5, 58, C | NF | SPF_SUMMON },
    { "Summon Water Elemental", 30, 3, 5, 59, C | NF | SPF_SUMMON },
    { "Earthquake", 15, 0, 3, 33, C | NF },
    { "View Mines", 1, 0, 1, 39, 0 },
    { "View Resources", 1, 0, 1, 40, 0 },
    { "View Artifacts", 2, 0, 2, 41, 0 },
    { "View Towns", 2, 0, 3, 42, 0 },
    { "View Heroes", 2, 0, 3, 43, 0 },
    { "View All", 3, 0, 4, 44, 0 },
    { "Identify Hero", 3, 0, 3, 45, 0 },
    { "Summon Boat", 5, 0, 2, 46, 0 },
    { "Dimension Door", 10, 0, 5, 47, 0 },
    { "Town Gate", 10, 0, 4, 48, 0 },
    { "Town Portal", 20, 0, 5, 49, 0 },
    { "Visions", 6, 3, 2, 50, 0 },
    { "Haunt", 8, 4, 2, 51, 0 },
    { "Set Earth Guardian", 15, 4, 4, 52, 0 },
    { "Set Air Guardian", 15, 4, 4, 53, 0 },
    { "Set Fire Guardian", 15, 4, 4, 54, 0 },
    { "Set Water Guardian", 15, 4, 4, 55, 0 },
    { "Random Spell", 0, 0, 0, 67, 0 },
    { "Random 1st Level Spell", 0, 0, 0, 68, 0 },
    { "Random 2nd Level Spell", 0, 0, 0, 69, 0 },
    { "Random 3rd Level Spell", 0, 0, 0, 70, 0 },
    { "Random 4th Level Spell", 0, 0, 0, 71, 0 },
    { "Random 5th Level Spell", 0, 0, 0, 72, 0 },
    { "Petrification", 0, 0, 0, 66, C },
};

#undef C
#undef D
#undef FR
#undef EN
#undef MA
#undef SI
#undef NF
#undef MI
#undef EL

unsigned sp_damage(unsigned spell)
{
    return sp_has(spell, SPF_DAMAGE) ? spell_table[spell].extra : 0;
}

unsigned sp_restore(unsigned spell)
{
    return sp_has(spell, SPF_RESTORE) ? spell_table[spell].extra : 0;
}

unsigned sp_resurrect(unsigned spell)
{
    return sp_has(spell, SPF_RESURRECT) ? spell_table[spell].extra : 0;
}

/* --- artifacts --- */

/* Each artifact type counts once (BagArtifacts: getTotalArtifactMultipliedPercent). */
static int has_art(const HeroStats *h, unsigned art)
{
    return h && herostats_has_artifact(h, art);
}

/* dmg * (100 + pct) / 100 or (100 - pct) / 100 for each listed artifact present, in bag order */
static uint32_t apply_percent(const HeroStats *h, uint32_t v, const uint8_t *arts, int n, int up, int pct)
{
    int i, j, k;

    if (!h)
        return v;
    for (i = 0; i < HERO_ARTIFACTS; i++) {
        unsigned a = h->artifacts[i];
        for (j = 0; j < i && h->artifacts[j] != a; j++)
            ;
        if (j < i)
            continue; /* a second copy */
        for (k = 0; k < n; k++)
            if (arts[k] == a)
                v = up ? v * (uint32_t)(100 + pct) / 100u : v * (uint32_t)(100 - pct) / 100u;
    }
    return v;
}

unsigned spell_cost(unsigned spell, const HeroStats *hero)
{
    uint32_t cost = spell_info(spell)->cost;
    uint8_t art = ART_UNKNOWN;

    if (!hero)
        return cost;
    switch (spell) {
    case SPELL_BLESS: case SPELL_MASSBLESS: art = ART_SNAKE_RING; break;
    case SPELL_SUMMONEELEMENT: case SPELL_SUMMONAELEMENT: case SPELL_SUMMONFELEMENT:
    case SPELL_SUMMONWELEMENT: art = ART_ELEMENTAL_RING; break;
    case SPELL_CURSE: case SPELL_MASSCURSE: art = ART_EVIL_EYE; break;
    default:
        if (sp_has(spell, SPF_MIND))
            art = ART_SKULLCAP;
        break;
    }
    if (art == ART_UNKNOWN)
        return cost;
    cost = apply_percent(hero, cost, &art, 1, 0, 50);
    return cost < 1 ? 1 : cost;
}

unsigned hero_spell_power(const Battle *b, int side)
{
    return b->f[side].power ? b->f[side].power : 1;
}

unsigned hero_spell_duration_bonus(const HeroStats *h)
{
    return (has_art(h, ART_ENCHANTED_HOURGLASS) ? 2u : 0u) + (has_art(h, ART_WIZARD_HAT) ? 10u : 0u);
}

static const HeroStats *side_hero(const Battle *b, int side)
{
    return side >= 0 && side < 2 && b->f[side].has_hero ? &b->f[side].hero : NULL;
}

uint32_t spell_damage_hero(const Battle *b, unsigned spell, int side)
{
    const HeroStats *h = side_hero(b, side);
    uint32_t d = sp_damage(spell) * hero_spell_power(b, side);
    uint8_t art;

    switch (spell) {
    case SPELL_COLDRAY: case SPELL_COLDRING: art = ART_EVERCOLD_ICICLE; break;
    case SPELL_FIREBALL: case SPELL_FIREBLAST: art = ART_EVERHOT_LAVA_ROCK; break;
    case SPELL_LIGHTNINGBOLT: case SPELL_CHAINLIGHTNING: art = ART_LIGHTNING_ROD; break;
    default: return d;
    }
    return apply_percent(h, d, &art, 1, 1, 50);
}

uint32_t spell_resurrect_points(const Battle *b, unsigned spell, int side)
{
    static const uint8_t ankh = ART_ANKH;

    return apply_percent(side_hero(b, side), sp_resurrect(spell) * hero_spell_power(b, side), &ankh, 1, 1, 100);
}

uint32_t spell_summon_count(const Battle *b, unsigned spell, int side)
{
    static const uint8_t book = ART_BOOK_ELEMENTS;

    return apply_percent(side_hero(b, side), spell_info(spell)->extra * hero_spell_power(b, side), &book, 1, 1, 100);
}

static uint32_t hypnotize_hp(const Battle *b, int side)
{
    static const uint8_t watch = ART_GOLD_WATCH;

    return apply_percent(side_hero(b, side), spell_info(SPELL_HYPNOTIZE)->extra * hero_spell_power(b, side), &watch, 1, 1, 100);
}

/* --- resistance --- */

static uint32_t monster_spell_resistance(unsigned monster, unsigned spell)
{
    const MonsterInfo *m = monster_info(monster);
    uint32_t f = m->flags, r = 0;

    if (sp_has(spell, SPF_MIND) && (f & (MF_MIND_SPELL_IMMUNITY | MF_UNDEAD | MF_ELEMENTAL)))
        return 100;
    if (sp_has(spell, SPF_ALIVE) && (f & MF_UNDEAD))
        return 100;
    if (sp_has(spell, SPF_UNDEAD) && !(f & MF_UNDEAD))
        return 100;
    if (sp_has(spell, SPF_COLD) && (f & MF_COLD_SPELL_IMMUNITY))
        return 100;
    if (sp_has(spell, SPF_FIRE) && (f & MF_FIRE_SPELL_IMMUNITY))
        return 100;
    if (sp_has(spell, SPF_ELEMENTAL) && (f & MF_ELEMENTAL_SPELL_IMMUNITY))
        return 100;
    if (f & MF_MAGIC_RESISTANCE) {
        if (m->magic_resist == 100)
            return 100;
        if (sp_has(spell, SPF_DAMAGE | SPF_ENEMIES))
            r = m->magic_resist;
    }
    if (f & MF_IMMUNE_TO_CERTAIN_SPELL) {
        int imm = 0;
        switch (monster) {
        case MON_CRUSADER: imm = spell == SPELL_CURSE || spell == SPELL_MASSCURSE; break;
        case MON_AIR_ELEMENT: imm = spell == SPELL_METEORSHOWER; break;
        case MON_EARTH_ELEMENT:
            imm = spell == SPELL_CHAINLIGHTNING || spell == SPELL_ELEMENTALSTORM || spell == SPELL_LIGHTNINGBOLT;
            break;
        default: break;
        }
        if (imm)
            r = 100;
    }
    return r;
}

static unsigned immunity_artifact(unsigned spell)
{
    switch (spell) {
    case SPELL_CURSE: case SPELL_MASSCURSE: return ART_HOLY_PENDANT;
    case SPELL_HYPNOTIZE: return ART_PENDANT_FREE_WILL;
    case SPELL_DEATHRIPPLE: case SPELL_DEATHWAVE: return ART_PENDANT_LIFE;
    case SPELL_BERSERKER: return ART_SERENITY_PENDANT;
    case SPELL_BLIND: return ART_SEEING_EYE_PENDANT;
    case SPELL_PARALYZE: return ART_KINETIC_PENDANT;
    case SPELL_HOLYWORD: case SPELL_HOLYSHOUT: return ART_PENDANT_DEATH;
    case SPELL_DISPEL: case SPELL_MASSDISPEL: return ART_WAND_NEGATION;
    default: return ART_UNKNOWN;
    }
}

uint32_t u_magic_resist(const Battle *b, const BattleUnit *u, unsigned spell, int hero_side)
{
    unsigned art;

    if (u->modes & BU_ANTIMAGIC)
        return 100;
    switch (spell) {
    case SPELL_CURE: case SPELL_MASSCURE:
        if (!u_have_damage(u) && !(u->modes & BU_BAD_MAGIC))
            return 100;
        break;
    case SPELL_RESURRECT: case SPELL_RESURRECTTRUE: case SPELL_ANIMATEDEAD:
        if (u->count == u->max_count)
            return 100;
        break;
    case SPELL_DISPEL: case SPELL_MASSDISPEL:
        if (!(u->modes & BU_MAGIC))
            return 100;
        break;
    case SPELL_HYPNOTIZE:
        if (hero_side >= 0 && hypnotize_hp(b, hero_side) < u->hp)
            return 100;
        break;
    default:
        break;
    }
    art = immunity_artifact(spell);
    if (art != ART_UNKNOWN && has_art(u_commander(b, u), art))
        return 100;
    return monster_spell_resistance(u->monster, spell);
}

int u_allow_spell(const Battle *b, const BattleUnit *u, unsigned spell, int hero_side, int force_ally)
{
    if ((u->modes & BU_MIRROR_IMAGE) && (spell == SPELL_ANTIMAGIC || spell == SPELL_MIRRORIMAGE))
        return 0;
    if ((u->modes & BU_MIRROR_OWNER) && spell == SPELL_MIRRORIMAGE)
        return 0;
    if (hero_side >= 0 && sp_has(spell, SPF_FRIENDS) && u->side != hero_side)
        return 0;
    if (hero_side >= 0 && sp_has(spell, SPF_ENEMIES) && u->side == hero_side && !force_ally)
        return 0;
    return u_magic_resist(b, u, spell, hero_side) < 100;
}

uint32_t u_spell_damage(const Battle *b, const BattleUnit *u, unsigned spell, uint32_t power, int hero_side,
                        uint32_t chain_step)
{
    const MonsterInfo *m = um(u);
    uint32_t dmg = sp_damage(spell) * power;

    if ((m->flags & MF_CERTAIN_SPELL_DAMAGE_REDUCTION) && spell == SPELL_ARMAGEDDON) /* golems */
        dmg = dmg * 50 / 100;
    else if ((m->flags & MF_ELEMENTAL_SPELL_DAMAGE_REDUCTION) && sp_has(spell, SPF_ELEMENTAL))
        dmg = dmg * 50 / 100;
    else if ((m->weak & MW_EXTRA_DAMAGE_FROM_CERTAIN_SPELL)
             && ((u->monster == MON_AIR_ELEMENT && (spell == SPELL_CHAINLIGHTNING || spell == SPELL_ELEMENTALSTORM
                                                    || spell == SPELL_LIGHTNINGBOLT))
                 || (u->monster == MON_EARTH_ELEMENT && spell == SPELL_METEORSHOWER)))
        dmg = dmg * 200 / 100;
    else if (((m->weak & MW_DOUBLE_DAMAGE_FROM_FIRE_SPELLS) && sp_has(spell, SPF_FIRE))
             || ((m->weak & MW_DOUBLE_DAMAGE_FROM_COLD_SPELLS) && sp_has(spell, SPF_COLD)))
        dmg *= 2;

    if (hero_side >= 0) {
        const HeroStats *h = side_hero(b, hero_side), *dh = u_commander(b, u);
        uint8_t up, down[2];
        switch (spell) {
        case SPELL_COLDRAY: case SPELL_COLDRING:
            up = ART_EVERCOLD_ICICLE;
            dmg = apply_percent(h, dmg, &up, 1, 1, 50);
            down[0] = ART_ICE_CLOAK;
            down[1] = ART_HEART_ICE;
            dmg = apply_percent(dh, dmg, down, 2, 0, 50);
            up = ART_HEART_FIRE; /* curse: cold spells do double damage */
            dmg = apply_percent(dh, dmg, &up, 1, 1, 100);
            break;
        case SPELL_FIREBALL: case SPELL_FIREBLAST:
            up = ART_EVERHOT_LAVA_ROCK;
            dmg = apply_percent(h, dmg, &up, 1, 1, 50);
            down[0] = ART_FIRE_CLOAK;
            down[1] = ART_HEART_FIRE;
            dmg = apply_percent(dh, dmg, down, 2, 0, 50);
            up = ART_HEART_ICE;
            dmg = apply_percent(dh, dmg, &up, 1, 1, 100);
            break;
        case SPELL_LIGHTNINGBOLT: case SPELL_CHAINLIGHTNING:
            up = ART_LIGHTNING_ROD;
            dmg = apply_percent(h, dmg, &up, 1, 1, 50);
            down[0] = ART_LIGHTNING_HELM;
            dmg = apply_percent(dh, dmg, down, 1, 0, 50);
            if (spell == SPELL_CHAINLIGHTNING && chain_step >= 1 && chain_step <= 3)
                dmg >>= chain_step; /* half, quarter, eighth */
            break;
        case SPELL_ELEMENTALSTORM: case SPELL_ARMAGEDDON:
            down[0] = ART_BROACH_SHIELDING;
            dmg = apply_percent(dh, dmg, down, 1, 0, 50);
            break;
        default:
            break;
        }
    }
    return dmg;
}

/* --- hero --- */

int hero_knows_spell(const Battle *b, int side, unsigned spell)
{
    const HeroStats *h = side_hero(b, side);

    return h && spell < 96 && herostats_has_spell_book(h) && (h->spells[spell / 32] >> (spell % 32) & 1);
}

int spellcast_disabled(const Battle *b)
{
    return has_art(side_hero(b, 0), ART_SPHERE_NEGATION) || has_art(side_hero(b, 1), ART_SPHERE_NEGATION);
}

int free_position_near_hero(const Battle *b, int side)
{
    static const int8_t cells[2][3] = { { 11, 22, 33 }, { 21, 32, 43 } };
    int i;

    for (i = 0; i < 3; i++) {
        int c = cells[side][i];
        if (b->obj[c] == 0 && b->at[c] < 0)
            return c;
    }
    return -1;
}

static unsigned summon_monster(unsigned spell)
{
    switch (spell) {
    case SPELL_SUMMONEELEMENT: return MON_EARTH_ELEMENT;
    case SPELL_SUMMONAELEMENT: return MON_AIR_ELEMENT;
    case SPELL_SUMMONFELEMENT: return MON_FIRE_ELEMENT;
    case SPELL_SUMMONWELEMENT: return MON_WATER_ELEMENT;
    default: return MON_UNKNOWN;
    }
}

/* --- graveyard --- */

int grave_last_resurrectable(const Battle *b, int cell, unsigned spell, int side)
{
    int i, best = -1;

    if (!sp_has(spell, SPF_RESURRECT) || side_hero(b, side) == NULL)
        return -1;
    for (i = 0; i < b->nunits; i++) {
        const BattleUnit *u = &b->u[i];
        if (u->count || !u->grave || (u->head != cell && u->tail != cell))
            continue;
        if (u->side != side || !u_allow_spell(b, u, spell, side, 0))
            continue;
        if (best < 0 || u->grave > b->u[best].grave)
            best = i;
    }
    return best;
}

int grave_can_resurrect(const Battle *b, int cell, unsigned spell, int side)
{
    int i = grave_last_resurrectable(b, cell, spell, side);

    if (i < 0)
        return 0;
    if (b->at[b->u[i].head] >= 0)
        return 0;
    return b->u[i].tail < 0 || b->at[b->u[i].tail] < 0;
}

/* Arena::isDisableCastSpell: 1 if side's hero cannot cast spell now. */
int spell_disabled(const Battle *b, int side, unsigned spell)
{
    int c;

    if (spellcast_disabled(b) || side_hero(b, side) == NULL || b->f[side].cast_this_round)
        return 1;
    if (spell == SPELL_NONE)
        return 0;
    if (spell == SPELL_EARTHQUAKE)
        return !b->siege.active; /* "That spell will have no effect!" outside a siege */
    if (sp_has(spell, SPF_SUMMON) || spell == SPELL_MIRRORIMAGE) {
        if (b->nunits >= BATTLE_MAX_UNITS)
            return 1; /* SIMPLIFIED: fheroes2 has no limit */
    }
    if (sp_has(spell, SPF_SUMMON)) {
        unsigned mon = summon_monster(spell);
        int i;
        for (i = 0; i < b->nunits; i++)
            if (b->u[i].side == side && (b->u[i].modes & BU_SUMMONED) && b->u[i].monster != mon)
                return 1; /* one type of elemental per combat */
        return free_position_near_hero(b, side) < 0;
    }
    {
        /* grave_can_resurrect is 0 for the spells that do not resurrect */
        int res = sp_has(spell, SPF_RESURRECT);
        for (c = 0; c < BATTLE_CELLS; c++) {
            if (b->at[c] >= 0) {
                if (u_allow_spell(b, &b->u[b->at[c]], spell, side, 0))
                    return 0;
                continue;
            }
            if (res && grave_can_resurrect(b, c, spell, side))
                return 0;
        }
    }
    return 1;
}

/* --- targets --- */

/* Board::GetNearestTroops: unit heads in board order, stable-sorted by distance. */
static int nearest_troops(const Battle *b, int from, const uint8_t *black, int8_t *out)
{
    uint8_t dist[BATTLE_MAX_UNITS];
    int c, n = 0, i, j;

    for (c = 0; c < BATTLE_CELLS; c++) {
        int o = b->at[c];
        if (o < 0 || o == from || b->u[o].head != c || black[o])
            continue;
        out[n] = (int8_t)o;
        dist[n] = (uint8_t)pos_distance(b->u[from].head, b->u[from].tail, b->u[o].head, b->u[o].tail);
        n++;
    }
    for (i = 1; i < n; i++) /* insertion sort: stable */
        for (j = i; j > 0 && dist[j - 1] > dist[j]; j--) {
            uint8_t d = dist[j];
            int8_t o = out[j];
            dist[j] = dist[j - 1];
            out[j] = out[j - 1];
            dist[j - 1] = d;
            out[j - 1] = o;
        }
    return n;
}

static int chain_targets(Battle *b, int side, int dst, int roll, SpellTarget *out)
{
    uint8_t black[BATTLE_MAX_UNITS];
    int8_t res[4], found[BATTLE_MAX_UNITS];
    int first = b->at[dst], nres = 0, nfound, i;
    uint32_t r;

    if (first < 0)
        return 0;
    r = u_magic_resist(b, &b->u[first], SPELL_CHAINLIGHTNING, side);
    if (r >= 100 || (roll && r >= rnd_range(&b->rng, 1, 100))) {
        out[0].unit = (int8_t)first;
        out[0].resist = 1;
        out[0].damage = out[0].killed = 0;
        return 1;
    }
    memset(black, 0, sizeof black);
    res[nres++] = (int8_t)first;
    black[first] = 1;
    nfound = nearest_troops(b, first, black, found);
    for (i = 0; i < nfound;) {
        if (u_magic_resist(b, &b->u[(int)found[i]], SPELL_CHAINLIGHTNING, side) >= 100) {
            black[(int)found[i]] = 1;
            memmove(found + i, found + i + 1, (size_t)(nfound - i - 1));
            nfound--;
        } else {
            i++;
        }
    }
    while (nres != 4 && nfound > 0) {
        int got = 0;
        for (i = 0; i < nfound; i++) {
            uint32_t rr = u_magic_resist(b, &b->u[(int)found[i]], SPELL_CHAINLIGHTNING, side);
            if (!roll || rr < rnd_range(&b->rng, 1, 100)) {
                black[(int)found[i]] = 1;
                res[nres++] = found[i];
                memmove(found + i, found + i + 1, (size_t)(nfound - i - 1));
                nfound--;
                got = 1;
                break;
            }
        }
        if (!got) {
            black[(int)found[0]] = 1;
            res[nres++] = found[0];
            memmove(found, found + 1, (size_t)(nfound - 1));
            nfound--;
        }
        if (nres != 4)
            nfound = nearest_troops(b, res[nres - 1], black, found);
    }
    for (i = 0; i < nres; i++) {
        out[i].unit = res[i];
        out[i].resist = 0;
        out[i].damage = (uint32_t)i; /* the chain step */
        out[i].killed = 0;
    }
    return nres;
}

/* Arena::GetTargetsForSpell. out has room for BATTLE_MAX_UNITS. */
int spell_targets(Battle *b, int side, unsigned spell, int dst, int roll, SpellTarget *out)
{
    uint8_t seen[BATTLE_MAX_UNITS];
    int n = 0, target = bd_valid(dst) ? b->at[dst] : -1, i;

#define ADD(ui)                                         \
    do {                                                \
        if (!seen[ui]) {                                \
            seen[ui] = 1;                               \
            out[n].unit = (int8_t)(ui);                 \
            out[n].resist = 0;                          \
            out[n].damage = out[n].killed = 0;          \
            n++;                                        \
        }                                               \
    } while (0)
    memset(seen, 0, sizeof seen);
    if (spell == SPELL_CHAINLIGHTNING || spell == SPELL_COLDRING)
        target = -1;
    if (target >= 0 && u_allow_spell(b, &b->u[target], spell, side, 0))
        ADD(target);
    if (target < 0 && bd_valid(dst) && grave_can_resurrect(b, dst, spell, side)) {
        int g = grave_last_resurrectable(b, dst, spell, side);
        ADD(g);
    } else {
        switch (spell) {
        case SPELL_CHAINLIGHTNING:
            if (bd_valid(dst)) {
                SpellTarget ct[4];
                int k, m = chain_targets(b, side, dst, roll, ct);
                for (k = 0; k < m; k++) {
                    if (seen[(int)ct[k].unit])
                        continue;
                    seen[(int)ct[k].unit] = 1;
                    out[n++] = ct[k];
                }
            }
            roll = 0;
            break;
        case SPELL_FIREBALL: case SPELL_METEORSHOWER: case SPELL_COLDRING: case SPELL_FIREBLAST: {
            int8_t idx[24];
            int k, m = bd_distance_indexes(dst, spell == SPELL_FIREBLAST ? 2 : 1, idx);
            for (k = 0; k < m; k++) {
                int o = b->at[(int)idx[k]];
                if (o >= 0 && u_allow_spell(b, &b->u[o], spell, side, 0))
                    ADD(o);
            }
            break;
        }
        case SPELL_DEATHRIPPLE: case SPELL_DEATHWAVE: case SPELL_ELEMENTALSTORM: case SPELL_HOLYWORD:
        case SPELL_HOLYSHOUT: case SPELL_ARMAGEDDON: case SPELL_MASSBLESS: case SPELL_MASSCURE:
        case SPELL_MASSCURSE: case SPELL_MASSDISPEL: case SPELL_MASSHASTE: case SPELL_MASSSHIELD:
        case SPELL_MASSSLOW: {
            int c;
            for (c = 0; c < BATTLE_CELLS; c++) {
                int o = b->at[c];
                if (o >= 0 && u_allow_spell(b, &b->u[o], spell, side, 0))
                    ADD(o);
            }
            break;
        }
        default:
            break;
        }
    }
#undef ADD
    for (i = 0; i < n; i++) {
        uint32_t r = u_magic_resist(b, &b->u[(int)out[i].unit], spell, side);
        if (roll && r >= rnd_range(&b->rng, 1, 100))
            out[i].resist = 1;
    }
    return n;
}

/* --- applying --- */

static void spell_modes(Battle *b, BattleUnit *u, unsigned spell, unsigned duration, int hero_side)
{
    if (hero_side >= 0)
        duration += hero_spell_duration_bonus(side_hero(b, hero_side));
    switch (spell) {
    case SPELL_BLESS: case SPELL_MASSBLESS: u_replace_affection(u, BU_CURSE, BU_BLESS, duration); break;
    case SPELL_BLOODLUST: u_add_affection(u, BU_BLOODLUST, 3); break;
    case SPELL_CURSE: case SPELL_MASSCURSE: u_replace_affection(u, BU_BLESS, BU_CURSE, duration); break;
    case SPELL_HASTE: case SPELL_MASSHASTE: u_replace_affection(u, BU_SLOW, BU_HASTE, duration); break;
    case SPELL_DISPEL: case SPELL_MASSDISPEL: u_remove_affection(u, BU_MAGIC); break;
    case SPELL_SHIELD: case SPELL_MASSSHIELD: u_add_affection(u, BU_SHIELD, duration); break;
    case SPELL_SLOW: case SPELL_MASSSLOW: u_replace_affection(u, BU_HASTE, BU_SLOW, duration); break;
    case SPELL_STONESKIN: u_replace_affection(u, BU_STEELSKIN, BU_STONESKIN, duration); break;
    case SPELL_BLIND:
        u_add_affection(u, BU_BLIND, duration);
        u->blind_ret = 0;
        break;
    case SPELL_DRAGONSLAYER: u_add_affection(u, BU_DRAGONSLAYER, duration); break;
    case SPELL_STEELSKIN: u_replace_affection(u, BU_STONESKIN, BU_STEELSKIN, duration); break;
    case SPELL_ANTIMAGIC: u_replace_affection(u, BU_MAGIC, BU_ANTIMAGIC, duration); break;
    case SPELL_PARALYZE: u_add_affection(u, BU_PARALYZE, duration); break;
    case SPELL_BERSERKER: u_replace_affection(u, BU_HYPNOTIZE, BU_BERSERKER, duration); break;
    case SPELL_HYPNOTIZE: u_replace_affection(u, BU_BERSERKER, BU_HYPNOTIZE, duration); break;
    case SPELL_PETRIFY: u_add_affection(u, BU_STONE, duration); break;
    case SPELL_DISRUPTINGRAY:
        if (u->disrupt < 255)
            u->disrupt++;
        break;
    case SPELL_MIRRORIMAGE: /* the image comes with spell_mirror */
        u_add_affection(u, BU_MIRROR_OWNER, duration);
        break;
    default: break;
    }
}

/* Unit::ApplySpell. t->damage holds the chain lightning step on input. */
void spell_apply_unit(Battle *b, int ui, unsigned spell, int hero_side, SpellTarget *t, BattleEvents *ev)
{
    BattleUnit *u = &b->u[ui];
    uint32_t power = hero_side >= 0 ? hero_spell_power(b, hero_side) : 3; /* spellPowerForBuiltinMonsterSpells */
    BattleEvent *e;

    if (!u_allow_spell(b, u, spell, hero_side, spell == SPELL_CHAINLIGHTNING)) {
        t->damage = 0;
        return;
    }
    if (sp_has(spell, SPF_DAMAGE)) {
        uint32_t dmg = u_spell_damage(b, u, spell, power, hero_side, t->damage);
        t->damage = 0;
        if (dmg) {
            int alive = u->count > 0;
            t->damage = dmg;
            t->killed = u_apply_damage_raw(b, ui, dmg);
            e = ev_add(ev, BE_DAMAGE, ui);
            if (e) {
                e->target = -1;
                e->a = (int16_t)spell;
                e->value = dmg;
                e->value2 = t->killed;
                if (alive && u->count == 0)
                    e->flags |= BEF_DIED;
            }
        }
        return;
    }
    e = ev_add(ev, BE_SPELL_APPLY, ui);
    if (e)
        e->a = (int16_t)spell;
    if (sp_has(spell, SPF_RESTORE)) { /* Cure, Mass Cure */
        uint32_t before = u->hp, full = (uint32_t)u_monster_hp(u) * u->count;
        u_remove_affection(u, BU_BAD_MAGIC);
        u->hp += sp_restore(spell) * power;
        if (u->hp > full)
            u->hp = full;
        if (e)
            e->value = u->hp - before;
    } else if (sp_has(spell, SPF_RESURRECT)) {
        uint32_t raised;
        if (!u_valid(u))
            u->grave = 0;
        raised = u_resurrect(u, spell_resurrect_points(b, spell, hero_side), 0, spell == SPELL_RESURRECT);
        unit_put(b, ui);
        if (e)
            e->value2 = raised;
    } else {
        spell_modes(b, u, spell, power, hero_side);
        if (e)
            e->value = u->modes;
    }
}

void spell_apply(Battle *b, int side, unsigned spell, int dst, SpellTarget *t, int n, BattleEvents *ev)
{
    int i;

    (void)dst;
    for (i = 0; i < n; i++) {
        if (t[i].resist) {
            BattleEvent *e = ev_add(ev, BE_RESIST, t[i].unit);
            if (e)
                e->a = (int16_t)spell;
            continue;
        }
        spell_apply_unit(b, t[i].unit, spell, side, &t[i], ev);
    }
}

int spell_summon(Battle *b, int side, unsigned spell, BattleEvents *ev)
{
    int cell = free_position_near_hero(b, side), ui;
    BattleUnit *u;
    uint32_t count = spell_summon_count(b, spell, side);

    if (cell < 0 || b->nunits >= BATTLE_MAX_UNITS || count == 0)
        return BATTLE_ERR_INVALID;
    ui = b->nunits++;
    u = &b->u[ui];
    memset(u, 0, sizeof *u);
    u->monster = (uint8_t)summon_monster(spell);
    u->side = (uint8_t)side;
    u->slot = NO_SLOT;
    u->reflect = (uint8_t)(side == 1);
    u->count = u->initial = u->max_count = (uint16_t)(count > 0xFFFF ? 0xFFFF : count);
    u->hp = (uint32_t)u_monster_hp(u) * u->count;
    u->shots = um(u)->shots;
    u->mirror = -1;
    u->modes = BU_SUMMONED;
    u->head = (int8_t)cell;
    u->tail = -1;
    unit_put(b, ui);
    ev_add(ev, BE_SUMMON, ui);
    return BATTLE_OK;
}

/* Board::isValidMirrorImageIndex: where unit ui's image could stand with its head on c */
static int mirror_pos(const Battle *b, int ui, int c, int *head, int *tail)
{
    const BattleUnit *u = &b->u[ui];

    if (!pos_get(b, ui, c, head, tail))
        return 0;
    if (*head == u->head || *head == u->tail)
        return 0;
    return *tail < 0 || (*tail != u->head && *tail != u->tail);
}

/* Arena::_applyActionSpellMirrorImage and CreateMirrorImage: the image of the unit on cell
 * stands on the nearest place within 4 cells (in GetDistanceIndexes order among equals); it
 * is a new unit of the same stack (count, full health, shots), without its spells. No place:
 * the spell fails (still cast). */
int spell_mirror(Battle *b, int side, int cell, BattleEvents *ev)
{
    int8_t idx[64];
    uint8_t dist[64];
    int ui = b->at[cell], n, i, j, k, h = -1, t = -1, mi;
    BattleUnit *u, *m;

    if (ui < 0 || b->nunits >= BATTLE_MAX_UNITS)
        return BATTLE_ERR_INVALID;
    u = &b->u[ui];
    n = bd_distance_indexes(u->head, 4, idx);
    for (i = 0; i < n; i++)
        dist[i] = (uint8_t)bd_distance(u->head, idx[i]);
    for (i = 1; i < n; i++) /* std::sort by distance: insertion sort keeps equals in order */
        for (j = i; j > 0 && dist[j - 1] > dist[j]; j--) {
            uint8_t d = dist[j];
            int8_t c = idx[j];
            dist[j] = dist[j - 1];
            idx[j] = idx[j - 1];
            dist[j - 1] = d;
            idx[j - 1] = c;
        }
    for (k = 0; k < n && !mirror_pos(b, ui, idx[k], &h, &t); k++)
        ;
    if (k == n)
        return BATTLE_OK; /* "Spell failed!": no BE_SUMMON follows */
    {
        SpellTarget st;
        st.unit = (int8_t)ui;
        st.resist = 0;
        st.damage = st.killed = 0;
        spell_apply_unit(b, ui, SPELL_MIRRORIMAGE, side, &st, ev); /* TargetsApplySpell */
    }
    mi = b->nunits++;
    m = &b->u[mi];
    memset(m, 0, sizeof *m);
    m->monster = u->monster;
    m->side = u->side;
    m->slot = NO_SLOT;
    m->reflect = u->reflect;
    m->count = m->initial = m->max_count = u->count;
    m->hp = (uint32_t)u_monster_hp(m) * m->count;
    m->shots = um(m)->shots;
    m->modes = BU_MIRROR_IMAGE;
    m->mirror = (int8_t)ui;
    u->mirror = (int8_t)mi;
    m->head = (int8_t)h;
    m->tail = (int8_t)t;
    unit_put(b, mi);
    {
        BattleEvent *e = ev_add(ev, BE_SUMMON, mi);
        if (e)
            e->target = (int8_t)ui;
    }
    return BATTLE_OK;
}

/* Unit::PostKilledAction for a mirror image (or its owner's CAP_MIRROROWNER running out):
 * it leaves the board without a grave, and its owner can have an image again. */
void mirror_destroy(Battle *b, int image, BattleEvents *ev)
{
    BattleUnit *m = &b->u[image];

    if (m->mirror >= 0 && b->u[(int)m->mirror].mirror == image) {
        BattleUnit *o = &b->u[(int)m->mirror];
        o->mirror = -1;
        u_remove_affection(o, BU_MIRROR_OWNER);
    }
    m->mirror = -1;
    m->count = 0;
    m->hp = 0;
    m->aff = 0;
    m->modes &= ~BU_MAGIC;
    if (m->head >= 0 && b->at[m->head] == image) {
        unit_lift(b, image);
        ev_add(ev, BE_DIED, image);
    }
}
