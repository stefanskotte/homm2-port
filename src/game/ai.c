/* Computer players: see ai.h. Function names in comments are fheroes2's (ai/ai_planner*.cpp,
 * ai/ai_common.cpp, ai/ai_hero_action.cpp unless noted).
 *
 * FP: fheroes2 values objects with doubles; here every value is an int32_t in the same units
 * (truncated), factors are integer ratios, log10 is a Q16 table approximation.
 *
 * SIMPLIFIED (relative to fheroes2's Normal AI):
 *  - world regions do not exist: a castle's region safety is estimated from enemy castles /
 *    threats / own heroes within AI_REGION_TILES (approximate distance); no island / peninsula
 *    shipyard rule, and a boat is bought as for a castle that is not on an island or peninsula
 *    (the kingdom must have 4 boats' worth of funds, fheroes2 2 on islands / peninsulas);
 *  - the threat of enemy heroes to a hero's destination uses the rough distance estimate only
 *    (fheroes2 switches to an exact pathfinder run when the heroes are close);
 *  - the COURIER role is not ported (fheroes2 falls back to HUNTER when a courier has no main
 *    target, here it always does); the SCOUT role has no special Witch's Hut multipliers;
 *  - no future object prediction (weekly dwellings / mills valid next week), no mage guild
 *    training / spell book purchase, no ultimate artifact digging, no patrol limits;
 *  - the adventure spells: the heroes cast them as fheroes2's do, with these differences: the
 *    heroes are taken in index order for View All (fheroes2: the kingdom's order); Town Gate /
 *    Town Portal train the hero in the town's mage guild (advspell.c, the player's spell; the
 *    AI's AITownPortal does not); no fading animations (the screen just moves the hero); the
 *    Summon Boat cast waits until the hero has the points for the step onto the boat (fheroes2
 *    casts first); the Set Guardian spells are tried in an order shuffled with World.seed;
 *  - a hero going ashore is attacked by the monsters next to its new tile (ActionNewPosition) as
 *    after a step;
 *  - artifact values come from the artifact level (treasure / minor / major / ultimate) instead
 *    of fheroes2's per-bonus formula; spell values from the spell level;
 *  - hero morale / luck = visited objects + Leadership / Luck skill (no artifacts, no army mix);
 *  - castle garrison strength = garrison + guest hero army, times 1.15 / 1.2 (castle / moat),
 *    without the towers; a castle's garrison falls with a defeated guest hero;
 *  - hero meetings: the taker gets the strongest troops and every artifact it has room for;
 *  - speed (the 68030 target), where fheroes2 simply recomputes everything:
 *    - a hero's target is re-evaluated only when the hero moved, its target or a tile on its
 *      cached route changed, new objects came into view near it, or a battle with a castle or
 *      hero happened (fheroes2 re-evaluates every hero after every move); the route found by the
 *      evaluation is the one walked (no second search);
 *    - the search covers the rest of today and hooks->search_days - 1 more days of the hero's
 *      movement (default 2 days), the whole map only if nothing was found within that, and only
 *      once a turn per hero;
 *    - a moving hero stops for a newly revealed object only if it could reach it today;
 *    - a hero with nothing to do steps aside (isHeroPossiblyBlockingWay) once a turn;
 *    - the castles in danger are found once at the start of the turn (and again at its end if
 *      castles changed hands), not after every hero hired. */
#include "ai.h"

#include "campaign.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "advmap.h"
#include "advspell.h"
#include "aipath.h"
#include "battle.h"
#include "castle.h"
#include "ground.h"
#include "herodata.h"
#include "heroinfo.h"
#include "kingdom.h"
#include "monster.h"
#include "objinfo.h"
#include "pass.h"
#include "randtab.h"
#include "rnd.h"
#include "tilestate.h"
#include "townrules.h"
#include "turn.h"

#define KINGDOM_MAX_HEROES 8      /* GameStatic::GetKingdomMaxHeroes */
#define RECRUIT_HERO_GOLD 2500    /* PaymentConditions::RecruitHero */
#define DANGER_PENALTY 50000      /* dangerousTaskPenalty */
#define FOG_BASE_VALUE (-10000)   /* fogDiscoveryBaseValue */
#define THREAT_DISTANCE 3000      /* updateIndividualPriorityForCastle: threatDistanceLimit */
#define FASTEST_PENALTY 75        /* Maps::Ground::fastestMovePenalty */
#define SLOWEST_PENALTY 200       /* Maps::Ground::slowestMovePenalty */
#define AI_REGION_TILES 20        /* SIMPLIFIED: "same region" radius */
#define MAX_OBJECTS 4096
#define MAX_ENEMIES 64
#define MAX_TASKS 48
#define TRIED_PER_TURN 24

enum { ROLE_SCOUT, ROLE_COURIER, ROLE_HUNTER, ROLE_FIGHTER, ROLE_CHAMPION }; /* Heroes::Role order */
enum { TASK_ATTACK, TASK_DEFEND, TASK_REINFORCE };                             /* PriorityTaskType */

typedef struct {
    int32_t tile;
    uint16_t type; /* 0 = removed */
} AiObj;

typedef struct {
    int32_t tile;
    int16_t hero;       /* enemy hero index, -1 for a castle */
    uint32_t strength;  /* army.h units */
    uint32_t mp;        /* its move points per day */
} AiEnemy;

typedef struct {
    int32_t tile;
    uint8_t type, nsec;
    int32_t sec[8];
} AiTask;

typedef struct {
    World *w;
    const AiHooks *hk;
    unsigned progress;     /* the turn's progress shown (StatusPanel::drawAITurnProgress) */
    uint8_t color;
    Kingdom *k;
    AiPath *pf;
    int pf_hero;           /* hero whose search pf holds, -1 */
    unsigned pf_version, version;
    uint8_t pf_adv;
    uint32_t pf_cap;
    AiObj *obj;
    int nobj;
    int32_t *obj_at;       /* per tile: object index + 1 */
    int32_t *vcache;       /* per object: value at distance 0 for the hero being evaluated */
    int8_t *valid;         /* per object: -1 unknown, 0, 1 */
    AiEnemy en[MAX_ENEMIES];
    int nen;
    AiTask task[MAX_TASKS];
    int ntask;
    uint8_t budget_prio[RS_COUNT], budget_rec[RS_COUNT];
    int16_t safety[72];
    uint8_t danger[72];
    uint8_t role[MAX_HEROES], sleeper[MAX_HEROES], done[MAX_HEROES], dirty[MAX_HEROES], cadv[MAX_HEROES];
    int32_t ctarget[MAX_HEROES], cvalue[MAX_HEROES];
    uint32_t ccap[MAX_HEROES];
    Path *cpath;           /* per hero: the whole route to ctarget, from cstart */
    int32_t cstart[MAX_HEROES];
    uint8_t cpath_ok[MAX_HEROES];
    uint8_t idle[MAX_HEROES]; /* a whole-map search found nothing for it this turn */
    uint32_t reach[MAX_HEROES]; /* tiles a hero covers in two days (touched()) */
    uint32_t cur_hs;       /* army strength of cur_hero */
    unsigned lighthouses[6];
    int32_t *wv;           /* per tile: value of the objects on the route up to it (memo) */
    uint16_t *wvgen, wvg;
    int32_t tried[MAX_HEROES][TRIED_PER_TURN];
    uint8_t ntried[MAX_HEROES];
    uint8_t met[MAX_HEROES][MAX_HEROES];
    uint32_t cap;          /* search cap in days of movement */
    int cur_hero;          /* hero the caches (vcache / valid) are for */
    int moved_stop;        /* a reveal stopped the current move */
    int stopped;           /* hooks->stop asked to end the turn (the game is over) */
    uint8_t view_all;      /* a hero cast View All this turn: the objects in the fog count */
    uint8_t dd_uses[MAX_HEROES]; /* Dimension Door casts today (Heroes::getDimensionDoorUses) */
    AiTurnStats st;
    char line[200];
} AiCtx;

/* ---------------------------------------------------------------- small helpers */

static void logf_(AiCtx *c, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;
static void logf_(AiCtx *c, const char *fmt, ...)
{
    va_list ap;
    if (!c->hk || !c->hk->log)
        return;
    va_start(ap, fmt);
    vsnprintf(c->line, sizeof c->line, fmt, ap);
    va_end(ap);
    c->hk->log(c->line, c->hk->user);
}

static int32_t tile_of(const World *w, const Hero *h) { return world_index(w, h->x, h->y); }

static uint32_t hero_strength(const Hero *h)
{
    return army_strength_bonus(&h->st.army, (unsigned)herostats_attack(&h->st), (unsigned)herostats_defense(&h->st));
}

static uint32_t troop_str(unsigned mon, uint32_t count)
{
    const MonsterInfo *mi = monster_info(mon);
    if (!monster_is_valid(mon) || !count)
        return 0;
    return count * (monster_strength100(mon, mi->attack, mi->defense) / 10); /* FP: rounded down first, no 64-bit product */
}

static void monster_cost1(unsigned mon, int32_t f[RS_COUNT])
{
    const MonsterInfo *mi = monster_info(mon);
    static const int8_t res_rs[7] = { -1, RS_WOOD, RS_MERCURY, RS_ORE, RS_SULFUR, RS_CRYSTAL, RS_GEMS };
    memset(f, 0, sizeof(int32_t) * RS_COUNT);
    f[RS_GOLD] = mi->gold;
    if (mi->res && mi->res < 7 && res_rs[mi->res] >= 0)
        f[res_rs[mi->res]] = mi->res_amount;
}

static int army_has(const Army *a, unsigned mon)
{
    int i;
    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&a->t[i]) && a->t[i].monster == mon)
            return 1;
    return 0;
}

static int army_all_undead(const Army *a)
{
    int i, any = 0;
    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&a->t[i])) {
            any = 1;
            if (!monster_has(a->t[i].monster, MF_UNDEAD))
                return 0;
        }
    return any;
}

static uint32_t army_hp(const Army *a)
{
    uint32_t s = 0;
    int i;
    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&a->t[i]))
            s += (uint32_t)a->t[i].count * monster_info(a->t[i].monster)->hp;
    return s;
}

/* Troops::MergeSameMonsterTroops */
static void army_merge(Army *a)
{
    int i, j;
    for (i = 0; i < ARMY_SLOTS; i++) {
        if (!troop_is_valid(&a->t[i]))
            continue;
        for (j = i + 1; j < ARMY_SLOTS; j++)
            if (troop_is_valid(&a->t[j]) && a->t[j].monster == a->t[i].monster) {
                uint32_t n = (uint32_t)a->t[i].count + a->t[j].count;
                a->t[i].count = (uint16_t)(n > 65535 ? 65535 : n);
                a->t[j].count = 0;
                a->t[j].monster = MON_UNKNOWN;
            }
    }
}

/* Army::ArrangeForWhirlpool: unless the army fills every slot with different troops, the troops
 * are merged and packed (GetOptimized) and one unit of the weakest kind gets a slot of its own:
 * a whirlpool takes from the weakest troop. */
static void arrange_for_whirlpool(Army *a)
{
    Army o;
    int i, n = 0, weak = -1;
    o = *a;
    army_merge(&o);
    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&o.t[i]))
            n++;
    if (!n || n == ARMY_SLOTS)
        return;
    army_clear(a);
    for (i = n = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&o.t[i]))
            a->t[n++] = o.t[i];
    for (i = 0; i < n; i++)
        if (weak < 0 || monster_info(a->t[weak].monster)->strength100 > monster_info(a->t[i].monster)->strength100)
            weak = i;
    if (a->t[weak].count == 1)
        return;
    a->t[weak].count--;
    a->t[n].monster = a->t[weak].monster;
    a->t[n].count = 1;
}

static int is_friend_color(const AiCtx *c, uint8_t color) { return world_friends(c->w, c->color, color); }

static int castle_index_at(const World *w, int32_t tile)
{
    return castle_find_entrance(w->castles, w->ncastles, OBJ_CASTLE, tile % w->map.w, tile / w->map.w);
}

/* Castle::GetHero: the hero standing in the castle (on its entrance), -1. */
static int castle_guest(const World *w, const Castle *cs)
{
    return w->hero_at[world_index(w, cs->x, cs->y)] - 1;
}

/* Heroes::inCastle: the castle index the hero stands in, -1. */
static int hero_castle(const World *w, int hero)
{
    const Hero *h = &w->heroes[hero];
    if (h->under != OBJ_CASTLE)
        return -1;
    return castle_index_at(w, tile_of(w, h));
}

static unsigned object_type_at(const World *w, int32_t tile) { return w->types[tile]; }

static int count_castles(const World *w, uint8_t color)
{
    int k, n = 0;
    for (k = 0; k < w->ncastles; k++)
        if (w->castles[k].color == color)
            n++;
    return n;
}

static int is_losing(const AiCtx *c) { return count_castles(c->w, c->color) == 0; } /* Heroes::isLosingGame */

/* Kingdom visits (Visit::GLOBAL) without a hero. */
static int kvisited_tile(const AiCtx *c, int32_t tile, unsigned type)
{
    const TileState *ts = tilestate_of(c->w);
    const VisitList *l;
    int i;
    if (!ts)
        return 0;
    l = &ts->kingdom_visits[c->color];
    for (i = 0; i < l->n; i++)
        if (l->v[i].tile == tile && l->v[i].type == type)
            return 1;
    return 0;
}

/* Kingdom::isVisited( type ): any object of the type. */
static int kvisited_type(const AiCtx *c, unsigned type)
{
    const TileState *ts = tilestate_of(c->w);
    const VisitList *l;
    int i;
    if (!ts)
        return 0;
    l = &ts->kingdom_visits[c->color];
    for (i = 0; i < l->n; i++)
        if (l->v[i].type == type)
            return 1;
    return 0;
}

static int hero_morale(const AiCtx *c, int hero) /* SIMPLIFIED Heroes::GetMorale */
{
    int m = action_morale_bonus(c->w, hero) + (int)herostats_skill_level(&c->w->heroes[hero].st, SK_LEADERSHIP);
    return m < -3 ? -3 : m > 3 ? 3 : m;
}

static int hero_luck(const AiCtx *c, int hero) /* SIMPLIFIED Heroes::GetLuck */
{
    int m = action_luck_bonus(c->w, hero) + (int)herostats_skill_level(&c->w->heroes[hero].st, SK_LUCK);
    return m < -3 ? -3 : m > 3 ? 3 : m;
}

static int bag_full(const Hero *h)
{
    int i;
    for (i = 0; i < HERO_ARTIFACTS; i++)
        if (h->st.artifacts[i] == ART_UNKNOWN)
            return 0;
    return 1;
}

static int has_spell(const HeroStats *s, unsigned sp)
{
    return sp < 32u * HERO_SPELL_WORDS && (s->spells[sp / 32] >> (sp % 32)) & 1u;
}

static unsigned stats_value(const HeroStats *s) /* Heroes::getStatsValue */
{
    unsigned v = (unsigned)s->attack + s->defense + s->power + s->knowledge, i;
    for (i = 0; i < HERO_SEC_SKILLS; i++)
        if (s->sec_skill[i] != SK_NONE)
            v += s->sec_level[i];
    return v;
}

/* SIMPLIFIED Artifact::getArtifactValue * 10, by the artifact's level. */
static int32_t art_value10(const World *w, unsigned art)
{
    const TileState *ts = tilestate_of(w);
    unsigned l = randtab_artifact_level(art, ts ? ts->pol : 0);
    if (art == ART_MAGIC_BOOK)
        return 30;
    if (l & RT_ART_ULTIMATE)
        return 120;
    if (l & RT_ART_MAJOR)
        return 45;
    if (l & RT_ART_MINOR)
        return 25;
    if (l & RT_ART_TREASURE)
        return 15;
    return 20;
}

static int32_t bag_value10(const World *w, const HeroStats *s, int skip_book)
{
    int32_t v = 0;
    int i;
    for (i = 0; i < HERO_ARTIFACTS; i++)
        if (artifact_is_valid(s->artifacts[i]) && !(skip_book && s->artifacts[i] == ART_MAGIC_BOOK))
            v += art_value10(w, s->artifacts[i]);
    return v;
}

/* Q16 log2(1 + i / 16) */
static const uint32_t log2_tab[17] = { 0, 5732, 11136, 16248, 21098, 25711, 30109, 34312, 38336, 42196, 45904, 49472, 52911, 56229, 59434, 62534, 65536 };

/* d * log10(d), FP: Q16 log2 table, Q10 log10 (error < 0.2 %), d clamped to 500000. */
static int32_t nlog10n(uint32_t d)
{
    uint32_t x = d, m, i, f, l2;
    int e = 0;
    if (d <= 1)
        return 0;
    while (x >= 2)
        x >>= 1, e++;
    m = e >= 16 ? d >> (e - 16) : d << (16 - e); /* Q16 in [1, 2) */
    m -= 65536;
    i = m >> 12;
    f = m & 4095;
    l2 = (uint32_t)e * 65536u + log2_tab[i] + (((log2_tab[i + 1] - log2_tab[i]) * f) >> 12);
    l2 = (l2 >> 4) * 19728u >> 18; /* log10(d) in Q10 */
    if (d > 500000)
        d = 500000;
    return (int32_t)(d * l2 >> 10);
}

/* ---------------------------------------------------------------- resources */

/* getResourcePriorityModifier * 10 */
static int32_t res_prio10(const AiCtx *c, int rs, int mine)
{
    int32_t p;
    if (mine)
        p = (int32_t)(10 * 2 * mine_income(RS_GOLD) / mine_income(rs));
    else
        p = rs == RS_GOLD ? 10 : (rs == RS_WOOD || rs == RS_ORE) ? 1250 : 2500;
    if (c->budget_rec[rs])
        p = p * 3 / 2;
    if (c->budget_prio[rs])
        p *= 2;
    return p;
}

/* getFundsValueBasedOnPriority */
static int32_t funds_value(const AiCtx *c, const int32_t f[RS_COUNT])
{
    int32_t v = 0;
    int r;
    for (r = 0; r < RS_COUNT; r++)
        if (f[r] > 0)
            v += f[r] * res_prio10(c, r, 0) / 10;
    return v;
}

static int32_t funds1(const AiCtx *c, int rs, int32_t amount)
{
    int32_t f[RS_COUNT] = { 0 };
    f[rs] = amount;
    return funds_value(c, f);
}

/* ---------------------------------------------------------------- marketplace */

static unsigned marketplaces(const AiCtx *c)
{
    unsigned n = 0;
    int k;
    for (k = 0; k < c->w->ncastles; k++)
        if (c->w->castles[k].color == c->color && (c->w->castles[k].buildings & BUILD_MARKETPLACE))
            n++;
    return n;
}

static int is_common(int r) { return r == RS_WOOD || r == RS_ORE; }

/* fheroes2::getTradeCost: townrules.h trade_cost */

/* calculateMarketplaceTransaction: the funds to give away (negative = obtained) so that the
 * kingdom can pay `want`. 0 if impossible. */
static int market_transaction(const AiCtx *c, const int32_t want[RS_COUNT], int32_t tx[RS_COUNT])
{
    unsigned m = marketplaces(c);
    int32_t bal[RS_COUNT];
    int r, guard = 0;
    if (!m)
        return 0;
    for (r = 0; r < RS_COUNT; r++)
        bal[r] = c->k->res[r] - want[r], tx[r] = 0;
    for (r = 0; r < RS_COUNT; r++) {
        while (bal[r] < 0) {
            int s, best = -1;
            int32_t best_rev = 0;
            if (++guard > 64)
                return 0;
            for (s = 0; s < RS_COUNT; s++) {
                uint32_t tc;
                int32_t rev;
                if (s == r || bal[s] <= 0)
                    continue;
                tc = trade_cost(m, s, r);
                rev = r == RS_GOLD ? bal[s] * (int32_t)tc : bal[s] / (int32_t)tc;
                if (best_rev < rev)
                    best = s, best_rev = rev;
            }
            if (best < 0)
                return 0;
            {
                /* FP: fheroes2 trades one unit at a time, re-choosing the source each time; here
                 * the best source trades in one go until it runs out or the need is covered. */
                int32_t tc = (int32_t)trade_cost(m, best, r), units;
                if (r == RS_GOLD) {
                    units = (-bal[r] + tc - 1) / tc;
                    if (units > bal[best])
                        units = bal[best];
                    bal[best] -= units, bal[r] += units * tc;
                    tx[best] += units, tx[r] -= units * tc;
                } else {
                    units = -bal[r];
                    if (units > bal[best] / tc)
                        units = bal[best] / tc;
                    if (units < 1)
                        units = 1; /* best_rev > 0 guarantees one */
                    bal[best] -= units * tc, bal[r] += units;
                    tx[best] += units * tc, tx[r] -= units;
                }
            }
        }
    }
    return 1;
}

/* tradeAtMarketplace */
static int market_trade(AiCtx *c, const int32_t want[RS_COUNT])
{
    int32_t tx[RS_COUNT];
    int r;
    if (!market_transaction(c, want, tx))
        return 0;
    for (r = 0; r < RS_COUNT; r++)
        c->k->res[r] -= tx[r];
    logf_(c, "  trades at the marketplace");
    return 1;
}

/* ---------------------------------------------------------------- objects */

static int tile_has_items(const World *w, int32_t tile, unsigned type)
{
    const TileMeta *t = tilestate_get(w, tile);
    if (!t)
        return 0;
    switch (type) {
    case OBJ_WINDMILL:
    case OBJ_WATER_WHEEL:
    case OBJ_MAGIC_GARDEN:
    case OBJ_LEAN_TO:
        return t->m1 > 0;
    default:
        return t->m0 || t->m1 || t->m2;
    }
}

static int is_ingame_action(unsigned t) { return obj_is_ingame_action(t, 0) || obj_is_ingame_action(t, 1); }

/* isValuableAdventureMapObject */
static int valuable(const AiCtx *c, int32_t tile, unsigned type)
{
    const World *w = c->w;
    if (type < OBJ_ACTION_OBJECT_TYPE || !is_ingame_action(type))
        return 0;
    switch (type) {
    case OBJ_CASTLE:
        return castle_index_at(w, tile) >= 0;
    case OBJ_HERO:
        return w->hero_at[tile] > 0;
    case OBJ_ALCHEMIST_LAB:
    case OBJ_LIGHTHOUSE:
    case OBJ_MINE:
    case OBJ_SAWMILL:
        return !is_friend_color(c, action_owner(w, tile));
    case OBJ_LEAN_TO:
    case OBJ_SKELETON:
    case OBJ_WAGON:
        return tile_has_items(w, tile, type);
    case OBJ_OBSERVATION_TOWER:
        return aipath_fog_count(c->pf, tile, FOG_DIST_OBS_TOWER, 1) > 0;
    case OBJ_OBELISK:
        return !kvisited_tile(c, tile, type);
    case OBJ_DERELICT_SHIP:
    case OBJ_GRAVEYARD:
    case OBJ_PYRAMID:
    case OBJ_SHIPWRECK:
        return !kvisited_tile(c, tile, type) && tile_has_items(w, tile, type);
    case OBJ_DAEMON_CAVE:
        return tile_has_items(w, tile, type);
    case OBJ_MAGELLANS_MAPS:
        return !kvisited_type(c, type);
    case OBJ_TRAVELLER_TENT: {
        const TileMeta *t = tilestate_get(w, tile);
        return t && !(c->k->visited_tents & 1u << t->m0);
    }
    case OBJ_HUT_OF_MAGI: {
        int32_t eye[1];
        return !kvisited_type(c, type) && advmap_eyes_of_magi(w, eye, 1) > 0;
    }
    /* Not valuable for fheroes2's AI: */
    case OBJ_BOAT:
    case OBJ_EYE_OF_MAGI:
    case OBJ_ORACLE:
    case OBJ_SIGN:
    case OBJ_STONE_LITHS:
    case OBJ_WHIRLPOOL:
    /* (valid_object refuses the Sirens and the Sphinx) */
    case OBJ_TRADING_POST:
    case OBJ_BLACK_CAT:
    case OBJ_BARREL:
        return type == OBJ_BARREL ? 1 : 0;
    default:
        break;
    }
    return 1;
}

/* updateMapActionObjectCache */
static void obj_update(AiCtx *c, int32_t tile)
{
    unsigned type;
    int32_t k;
    if (tile < 0 || tile >= c->w->map.w * c->w->map.h)
        return;
    type = object_type_at(c->w, tile);
    k = c->obj_at[tile] - 1;
    if (c->hk->fog && !c->view_all && fog_is(c->hk->fog, tile, c->color))
        type = OBJ_NONE;
    if (!valuable(c, tile, type)) {
        if (k >= 0)
            c->obj[k].type = 0;
        return;
    }
    if (k >= 0) {
        c->obj[k].type = (uint16_t)type;
        return;
    }
    if (c->nobj >= MAX_OBJECTS)
        return;
    c->obj[c->nobj].tile = tile;
    c->obj[c->nobj].type = (uint16_t)type;
    c->nobj++;
    c->obj_at[tile] = c->nobj;
}

/* ---------------------------------------------------------------- strengths */

/* Army(tile).GetStrength() for the guards of an object (getTileArmyStrength). */
static uint32_t tile_army_strength(AiCtx *c, int32_t tile, unsigned type)
{
    const World *w = c->w;
    const TileMeta *t = tilestate_get(w, tile);
    Army a;
    army_clear(&a);
    switch (type) {
    case OBJ_MONSTER:
        return aipath_monster_strength(c->pf, w, tile);
    case OBJ_ABANDONED_MINE:
        army_add(&a, MON_GHOST, t ? t->m0 : 0);
        break;
    case OBJ_ARTIFACT: {
        static const uint8_t mon[] = { MON_ROGUE, MON_GENIE, MON_PALADIN, MON_CYCLOPS, MON_PHOENIX, MON_GREEN_DRAGON, MON_TITAN, MON_BONE_DRAGON };
        if (t && t->m2 >= ACC_FIGHT_50_ROGUES && t->m2 <= ACC_FIGHT_1_BONE_DRAGON)
            army_add(&a, mon[t->m2 - ACC_FIGHT_50_ROGUES], t->m2 == ACC_FIGHT_50_ROGUES ? 50 : 1);
        break;
    }
    case OBJ_CITY_OF_DEAD:
        army_add(&a, MON_ZOMBIE, 40), army_add(&a, MON_VAMPIRE_LORD, 10), army_add(&a, MON_POWER_LICH, 5);
        break;
    case OBJ_TROLL_BRIDGE:
        army_add(&a, MON_TROLL, 12), army_add(&a, MON_WAR_TROLL, 8);
        break;
    case OBJ_DRAGON_CITY:
        army_add(&a, MON_GREEN_DRAGON, 3), army_add(&a, MON_RED_DRAGON, 1), army_add(&a, MON_BLACK_DRAGON, 1);
        break;
    case OBJ_GRAVEYARD:
        army_add(&a, MON_MUTANT_ZOMBIE, 100);
        break;
    case OBJ_SHIPWRECK: {
        static const uint8_t counts[5] = { 0, 10, 15, 25, 50 };
        if (t && t->m2 >= 1 && t->m2 <= 4)
            army_add(&a, MON_GHOST, counts[t->m2]);
        break;
    }
    case OBJ_DERELICT_SHIP:
        army_add(&a, MON_SKELETON, 200);
        break;
    case OBJ_PYRAMID:
        army_add(&a, MON_VAMPIRE_LORD, 20), army_add(&a, MON_ROYAL_MUMMY, 30);
        break;
    case OBJ_DAEMON_CAVE: /* Army( tile ): 4 x 2 Earth Elementals */
        army_add(&a, MON_EARTH_ELEMENT, 8);
        break;
    default:
        return 0;
    }
    return army_strength(&a);
}

/* a * ma > b * mb in 32 bits (FP: both halved while large); ma, mb <= 30 */
static int gt_scaled(uint32_t a, unsigned ma, uint32_t b, unsigned mb)
{
    while (a > 0x07FFFFFFu || b > 0x07FFFFFFu)
        a >>= 1, b >>= 1;
    return a * ma > b * mb;
}

static int stronger_than(AiCtx *c, uint32_t ours, int32_t tile, unsigned type, unsigned mult10)
{
    return gt_scaled(ours, 10, tile_army_strength(c, tile, type), mult10);
}

/* Castle::GetGarrisonStrength, SIMPLIFIED */
static uint32_t garrison_strength(const World *w, const Castle *cs)
{
    int g = castle_guest(w, cs);
    uint32_t s = army_strength(&cs->army);
    if (g >= 0) {
        uint32_t h = hero_strength(&w->heroes[g]);
        s = s + h < s ? UINT32_MAX : s + h;
    }
    if (castle_is_castle(cs) && s > 0 && s < UINT32_MAX / 2)
        s = s / 100 * (castle_is_built(cs, BUILD_MOAT) ? 120 : 115) + s % 100;
    return s;
}

/* ---------------------------------------------------------------- castle helpers */

/* Castle::getBuildingValue */
static int castle_building_value(const Castle *cs)
{
    uint32_t b = cs->buildings & (BUILD_THIEVESGUILD | BUILD_TAVERN | BUILD_SHRINE | BUILD_SHIPYARD | BUILD_WELL | BUILD_STATUE | BUILD_LEFTTURRET |
                                  BUILD_RIGHTTURRET | BUILD_MARKETPLACE | BUILD_WEL2 | BUILD_MOAT | BUILD_SPEC | BUILD_CAPTAIN | BUILD_CASTLE |
                                  BUILD_MAGEGUILD1 | DWELLING_MONSTERS);
    int v = 0, inc = 1;
    uint32_t u;
    while (b)
        v += (int)(b & 1u), b >>= 1;
    if (cs->buildings & BUILD_CASTLE)
        v += 5;
    if (cs->buildings & DWELLING_MONSTER6)
        v += 6;
    if (cs->race == R_WARLOCK && (cs->buildings & DWELLING_UPGRADE7))
        v += 2;
    for (u = DWELLING_UPGRADE2; u <= DWELLING_UPGRADE6; u <<= 1)
        if (cs->buildings & u)
            v++;
    for (u = BUILD_MAGEGUILD2; u <= BUILD_MAGEGUILD5; u <<= 1, inc++)
        if (cs->buildings & u)
            v += inc;
    return v;
}

/* Castle::getAvailableArmy: the garrison plus what the funds buy in the dwellings (from the
 * best), into list[] (returns the count, at most 11); funds are spent in the copy. */
static int castle_available(const Castle *cs, int32_t funds[RS_COUNT], Troop list[11])
{
    int n = 0, i, lvl;
    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&cs->army.t[i]))
            list[n++] = cs->army.t[i];
    for (lvl = CASTLE_DWELLINGS - 1; lvl >= 0; lvl--) {
        unsigned mon = castle_level_monster(cs, (unsigned)lvl);
        int32_t one[RS_COUNT], q;
        uint32_t can;
        int r;
        if (!monster_is_valid(mon) || !cs->dwelling[lvl])
            continue;
        monster_cost1(mon, one);
        q = funds_quotient(funds, one);
        if (q <= 0)
            continue;
        can = (uint32_t)q < cs->dwelling[lvl] ? (uint32_t)q : cs->dwelling[lvl];
        for (r = 0; r < RS_COUNT; r++)
            funds[r] -= one[r] * (int32_t)can;
        list[n].monster = (uint8_t)mon;
        list[n].count = (uint16_t)(can > 65535 ? 65535 : can);
        n++;
    }
    return n;
}

/* Troops::getReinforcementValue: strength gained if the army took the best of add[] (army.h units). */
static uint32_t reinforcement_value(const Army *base, const Troop *add, int nadd)
{
    Troop all[ARMY_SLOTS + 16];
    uint32_t str[ARMY_SLOTS + 16], before = 0, after = 0;
    int n = 0, i, j;
    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&base->t[i])) {
            all[n++] = base->t[i];
            before += troop_str(base->t[i].monster, base->t[i].count);
        }
    for (i = 0; i < nadd && n < ARMY_SLOTS + 16; i++) {
        if (!troop_is_valid(&add[i]))
            continue;
        for (j = 0; j < n; j++)
            if (all[j].monster == add[i].monster) {
                uint32_t s = (uint32_t)all[j].count + add[i].count;
                all[j].count = (uint16_t)(s > 65535 ? 65535 : s);
                break;
            }
        if (j == n)
            all[n++] = add[i];
    }
    for (i = 0; i < n; i++)
        str[i] = troop_str(all[i].monster, all[i].count);
    for (i = 0; i < ARMY_SLOTS && i < n; i++) { /* the five strongest */
        int b = i;
        for (j = i + 1; j < n; j++)
            if (str[j] > str[b])
                b = j;
        after += str[b];
        str[b] = str[i];
        all[b] = all[i];
    }
    return after > before ? after - before : 0;
}

/* Castle::getArmyRecruitmentValue (army.h units) */
static uint32_t castle_recruit_value(const AiCtx *c, const Castle *cs)
{
    int32_t funds[RS_COUNT];
    Troop list[11];
    int n, i;
    uint32_t s = 0;
    memcpy(funds, c->k->res, sizeof funds);
    n = castle_available(cs, funds, list);
    for (i = 0; i < n; i++)
        s += troop_str(list[i].monster, list[i].count);
    return s;
}

/* The upgrade of mon in castle cs, MON_UNKNOWN if the castle cannot upgrade it. */
static unsigned castle_upgrade_of(const Castle *cs, unsigned mon)
{
    const MonsterInfo *mi = monster_info(mon);
    unsigned up = mi->upgrade;
    if (!monster_is_valid(mon) || up == mon || mi->race != cs->race || mi->level < 1 || mi->level > CASTLE_DWELLINGS)
        return MON_UNKNOWN;
    if (castle_level_monster(cs, (unsigned)mi->level - 1) == up)
        return up;
    if (castle_level_monster(cs, (unsigned)mi->level - 1) == MON_BLACK_DRAGON && up == MON_RED_DRAGON)
        return up;
    return MON_UNKNOWN;
}

static void upgrade_cost(unsigned mon, unsigned up, uint32_t count, int32_t f[RS_COUNT])
{
    int32_t a[RS_COUNT], b[RS_COUNT];
    int r;
    monster_cost1(mon, a);
    monster_cost1(up, b);
    for (r = 0; r < RS_COUNT; r++)
        f[r] = (b[r] - a[r]) * (int32_t)count, f[r] = f[r] < 0 ? 0 : f[r];
}

/* Castle::getVisitValue (fheroes2 units). SIMPLIFIED: no mage guild spells. */
static int32_t castle_visit_value(const AiCtx *c, int hero, const Castle *cs)
{
    const Hero *h = &c->w->heroes[hero];
    Army fut = h->st.army;
    uint32_t before = army_strength(&fut), up_str;
    int32_t funds[RS_COUNT];
    Troop list[11];
    int i, n;
    memcpy(funds, c->k->res, sizeof funds);
    for (i = 0; i < ARMY_SLOTS; i++) {
        Troop *t = &fut.t[i];
        unsigned up;
        int32_t f[RS_COUNT];
        int r, ok = 1;
        if (!troop_is_valid(t) || (up = castle_upgrade_of(cs, t->monster)) == MON_UNKNOWN)
            continue;
        upgrade_cost(t->monster, up, t->count, f);
        for (r = 0; r < RS_COUNT; r++)
            if (funds[r] < f[r])
                ok = 0;
        if (!ok)
            continue;
        for (r = 0; r < RS_COUNT; r++)
            funds[r] -= f[r];
        t->monster = (uint8_t)up;
    }
    up_str = army_strength(&fut);
    up_str = up_str > before ? up_str - before : 0;
    n = castle_available(cs, funds, list);
    return (int32_t)((up_str + reinforcement_value(&fut, list, n)) / 10);
}

/* ---------------------------------------------------------------- tasks */

static AiTask *task_find(AiCtx *c, int32_t tile)
{
    int i;
    for (i = 0; i < c->ntask; i++)
        if (c->task[i].tile == tile)
            return &c->task[i];
    return NULL;
}

static int is_priority_task(AiCtx *c, int32_t tile) { return task_find(c, tile) != NULL; }

static int is_critical_task(AiCtx *c, int32_t tile)
{
    const AiTask *t = task_find(c, tile);
    return t && (t->type == TASK_ATTACK || t->type == TASK_DEFEND);
}

static void task_add(AiCtx *c, int32_t tile, unsigned type, int32_t sec)
{
    AiTask *t = task_find(c, tile);
    int i;
    if (!t) {
        if (c->ntask >= MAX_TASKS)
            return;
        t = &c->task[c->ntask++];
        memset(t, 0, sizeof *t);
        t->tile = tile;
        t->type = (uint8_t)type;
    }
    if (sec < 0)
        return;
    for (i = 0; i < t->nsec; i++)
        if (t->sec[i] == sec)
            return;
    if (t->nsec < 8)
        t->sec[t->nsec++] = sec;
}

static void task_remove(AiCtx *c, int32_t tile)
{
    int i;
    for (i = 0; i < c->ntask; i++)
        if (c->task[i].tile == tile) {
            c->task[i] = c->task[--c->ntask];
            return;
        }
}

/* removePriorityAttackTarget */
static void task_remove_attack(AiCtx *c, int32_t tile)
{
    AiTask *t = task_find(c, tile);
    int i, j;
    if (!t || t->type != TASK_ATTACK)
        return;
    for (i = 0; i < t->nsec; i++) {
        AiTask *d = task_find(c, t->sec[i]);
        if (!d || d->type != TASK_DEFEND)
            continue;
        for (j = 0; j < d->nsec; j++)
            if (d->sec[j] == tile) {
                d->sec[j] = d->sec[--d->nsec];
                break;
            }
        if (!d->nsec)
            task_remove(c, d->tile);
    }
    task_remove(c, tile);
}

/* ---------------------------------------------------------------- enemies */

static uint32_t hero_max_mp(const AiCtx *c, int hero);

/* getEnemyArmyOnTile */
static int enemy_on_tile(const AiCtx *c, int32_t tile, AiEnemy *e)
{
    const World *w = c->w;
    unsigned type = w->types[tile];
    if (type == OBJ_HERO) {
        const Hero *h = &w->heroes[w->hero_at[tile] - 1];
        int cs;
        if (is_friend_color(c, h->color) || ((h->st.modes & HM_PATROL) && !h->st.patrol_radius))
            return 0;
        e->tile = tile;
        e->hero = (int16_t)(w->hero_at[tile] - 1);
        e->strength = hero_strength(h);
        cs = hero_castle(w, e->hero);
        if (cs >= 0)
            e->strength += army_strength(&w->castles[cs].army);
        e->mp = hero_max_mp(c, e->hero);
        if (!e->mp)
            e->mp = 1000;
        return 1;
    }
    if (type == OBJ_CASTLE) {
        int k = castle_index_at(w, tile);
        const Castle *cs;
        if (k < 0)
            return 0;
        cs = &w->castles[k];
        if (cs->color == C_NONE || is_friend_color(c, cs->color))
            return 0;
        if (!castle_is_castle(cs) && !castle_may_build_castle(cs))
            return 0;
        e->tile = tile;
        e->hero = -1;
        e->strength = army_strength(&cs->army);
        e->mp = 1500;
        return 1;
    }
    return 0;
}

/* Our heroes are taken off the map while estimating enemy reach (TemporaryHeroEraser). */
static void erase_own_heroes(AiCtx *c, int erase)
{
    World *w = c->w;
    int i;
    for (i = 0; i < w->nheroes; i++) {
        Hero *h = &w->heroes[i];
        int32_t t = tile_of(w, h);
        if (h->color != c->color)
            continue;
        if (erase) {
            w->types[t] = h->under;
            w->hero_at[t] = 0;
        } else {
            w->types[t] = OBJ_HERO;
            w->hero_at[t] = (int16_t)(i + 1);
        }
        aipath_hero_moved(c->pf, w, t);
    }
    c->pf_hero = -1;
}

/* updateIndividualPriorityForCastle; the pathfinder holds the enemy army's search. */
static int castle_threatened_by(AiCtx *c, int k, const AiEnemy *e)
{
    const World *w = c->w;
    const Castle *cs = &w->castles[k];
    int32_t ct = world_index(w, cs->x, cs->y);
    uint32_t dist = aipath_cost(c->pf, ct), days, enemy;
    int g;
    if (dist == 0 || dist >= THREAT_DISTANCE)
        return 0;
    days = (dist + e->mp - 1) / e->mp;
    if (days > 3)
        return 0;
    enemy = e->strength;
    while (--days > 0)
        enemy /= 2;
    task_add(c, e->tile, TASK_ATTACK, ct);
    task_add(c, ct, TASK_DEFEND, e->tile);
    if (garrison_strength(w, cs) < enemy)
        return 1;
    g = castle_guest(w, cs);
    if (g >= 0 && !gt_scaled(hero_strength(&w->heroes[g]), 10, enemy, AI_ADV_SMALL))
        return 1;
    return 0;
}

/* findCastlesInDanger (also refreshes the ATTACK / DEFEND tasks). */
static void find_castles_in_danger(AiCtx *c)
{
    World *w = c->w;
    int i, k;
    memset(c->danger, 0, sizeof c->danger);
    erase_own_heroes(c, 1);
    for (i = 0; i < c->nen; i++) {
        const AiEnemy *e = &c->en[i];
        int near = 0;
        for (k = 0; k < w->ncastles; k++)
            if (w->castles[k].color == c->color &&
                (uint32_t)aipath_approx_dist(w, e->tile, world_index(w, w->castles[k].x, w->castles[k].y)) * FASTEST_PENALTY <= THREAT_DISTANCE)
                near = 1;
        if (!near)
            continue;
        {
            unsigned long before = c->pf->expanded;
            aipath_search_army(c->pf, w, e->tile, e->strength, AI_ADV_DESPERATE, THREAT_DISTANCE);
            c->st.danger_searches++;
            c->st.danger_tiles += c->pf->expanded - before;
        }
        for (k = 0; k < w->ncastles; k++)
            if (w->castles[k].color == c->color && castle_threatened_by(c, k, e))
                c->danger[k] = 1;
    }
    erase_own_heroes(c, 0);
}

/* SIMPLIFIED evaluateRegionSafety: per castle, from what is within AI_REGION_TILES. */
static void castle_safety(AiCtx *c)
{
    World *w = c->w;
    int k, j, i;
    for (k = 0; k < w->ncastles; k++) {
        const Castle *cs = &w->castles[k];
        int32_t ct = world_index(w, cs->x, cs->y);
        int enemy_castles = 0, threat = 0;
        if (cs->color != c->color)
            continue;
        for (j = 0; j < w->ncastles; j++)
            if (w->castles[j].color != C_NONE && !is_friend_color(c, w->castles[j].color) &&
                aipath_approx_dist(w, ct, world_index(w, w->castles[j].x, w->castles[j].y)) <= AI_REGION_TILES)
                enemy_castles++;
        for (i = 0; i < c->nen; i++)
            if (c->en[i].hero >= 0 && aipath_approx_dist(w, ct, c->en[i].tile) <= AI_REGION_TILES)
                threat = 1;
        c->safety[k] = (int16_t)(enemy_castles ? -50 : threat ? -50 : 100);
    }
}

static int heroes_near(const AiCtx *c, int32_t tile)
{
    int i, n = 0;
    for (i = 0; i < c->w->nheroes; i++) {
        const Hero *h = &c->w->heroes[i];
        if (h->color == c->color && !(h->st.modes & HM_PATROL) && aipath_approx_dist(c->w, tile, tile_of(c->w, h)) <= AI_REGION_TILES)
            n++;
    }
    return n;
}

/* ---------------------------------------------------------------- budget */

/* Castle build orders (ai_planner_castle.cpp). */
typedef struct {
    uint32_t b;
    uint8_t prio;
} BuildOrder;

static const BuildOrder bo_generic[] = {
    { BUILD_CASTLE, 2 }, { BUILD_STATUE, 1 }, { BUILD_MARKETPLACE, 1 }, { DWELLING_UPGRADE7, 1 }, { DWELLING_UPGRADE6, 1 }, { DWELLING_MONSTER6, 1 },
    { DWELLING_UPGRADE5, 1 }, { DWELLING_MONSTER5, 1 }, { DWELLING_UPGRADE4, 1 }, { DWELLING_MONSTER4, 1 }, { DWELLING_UPGRADE3, 2 },
    { DWELLING_MONSTER3, 2 }, { DWELLING_UPGRADE2, 3 }, { DWELLING_MONSTER2, 3 }, { DWELLING_MONSTER1, 4 }, { BUILD_MAGEGUILD1, 2 },
    { BUILD_WEL2, 10 }, { BUILD_TAVERN, 5 }, { BUILD_THIEVESGUILD, 10 }, { BUILD_MAGEGUILD2, 3 }, { BUILD_MAGEGUILD3, 4 },
    { BUILD_MAGEGUILD4, 5 }, { BUILD_MAGEGUILD5, 5 }, { BUILD_SHIPYARD, 4 }, { 0, 0 }
};
static const BuildOrder bo_barbarian[] = {
    { BUILD_CASTLE, 2 }, { BUILD_STATUE, 1 }, { BUILD_MARKETPLACE, 1 }, { DWELLING_MONSTER6, 1 }, { DWELLING_UPGRADE5, 1 }, { DWELLING_MONSTER5, 1 },
    { DWELLING_UPGRADE4, 1 }, { DWELLING_MONSTER4, 1 }, { DWELLING_MONSTER3, 1 }, { DWELLING_UPGRADE2, 2 }, { DWELLING_MONSTER2, 2 },
    { DWELLING_MONSTER1, 4 }, { BUILD_MAGEGUILD1, 3 }, { BUILD_WEL2, 10 }, { BUILD_TAVERN, 5 }, { BUILD_THIEVESGUILD, 10 },
    { BUILD_MAGEGUILD2, 4 }, { BUILD_MAGEGUILD3, 5 }, { BUILD_MAGEGUILD4, 6 }, { BUILD_MAGEGUILD5, 7 }, { BUILD_SHIPYARD, 4 }, { 0, 0 }
};
static const BuildOrder bo_sorceress[] = {
    { BUILD_CASTLE, 2 }, { BUILD_STATUE, 1 }, { BUILD_MARKETPLACE, 1 }, { DWELLING_MONSTER6, 1 }, { DWELLING_MONSTER5, 1 }, { DWELLING_MONSTER4, 1 },
    { BUILD_MAGEGUILD1, 1 }, { DWELLING_MONSTER3, 1 }, { DWELLING_UPGRADE4, 1 }, { DWELLING_UPGRADE3, 2 }, { DWELLING_UPGRADE2, 5 },
    { DWELLING_MONSTER2, 2 }, { BUILD_TAVERN, 2 }, { DWELLING_MONSTER1, 4 }, { BUILD_WEL2, 10 }, { BUILD_THIEVESGUILD, 10 },
    { BUILD_MAGEGUILD2, 3 }, { BUILD_MAGEGUILD3, 4 }, { BUILD_MAGEGUILD4, 5 }, { BUILD_MAGEGUILD5, 5 }, { BUILD_SHIPYARD, 4 }, { 0, 0 }
};
static const BuildOrder bo_knight[] = {
    { BUILD_CASTLE, 2 }, { BUILD_STATUE, 1 }, { BUILD_MARKETPLACE, 1 }, { DWELLING_UPGRADE6, 2 }, { DWELLING_MONSTER6, 1 }, { DWELLING_UPGRADE5, 2 },
    { DWELLING_MONSTER5, 2 }, { DWELLING_UPGRADE4, 2 }, { DWELLING_MONSTER4, 1 }, { DWELLING_UPGRADE3, 2 }, { DWELLING_MONSTER3, 1 },
    { DWELLING_UPGRADE2, 1 }, { DWELLING_MONSTER2, 3 }, { DWELLING_MONSTER1, 4 }, { BUILD_WELL, 1 }, { BUILD_TAVERN, 1 },
    { BUILD_MAGEGUILD1, 2 }, { BUILD_MAGEGUILD2, 3 }, { BUILD_MAGEGUILD3, 5 }, { BUILD_MAGEGUILD4, 5 }, { BUILD_MAGEGUILD5, 5 },
    { BUILD_SPEC, 5 }, { BUILD_THIEVESGUILD, 10 }, { BUILD_WEL2, 20 }, { BUILD_SHIPYARD, 4 }, { 0, 0 }
};
static const BuildOrder bo_necromancer[] = {
    { BUILD_CASTLE, 2 }, { BUILD_STATUE, 1 }, { BUILD_MARKETPLACE, 1 }, { DWELLING_UPGRADE6, 1 }, { DWELLING_MONSTER6, 1 }, { DWELLING_UPGRADE5, 2 },
    { DWELLING_MONSTER5, 1 }, { BUILD_MAGEGUILD1, 1 }, { DWELLING_UPGRADE4, 2 }, { DWELLING_MONSTER4, 1 }, { DWELLING_UPGRADE3, 3 },
    { DWELLING_MONSTER3, 3 }, { DWELLING_UPGRADE2, 4 }, { DWELLING_MONSTER2, 2 }, { DWELLING_MONSTER1, 3 }, { BUILD_MAGEGUILD2, 2 },
    { BUILD_THIEVESGUILD, 2 }, { BUILD_WEL2, 8 }, { BUILD_MAGEGUILD3, 4 }, { BUILD_MAGEGUILD4, 5 }, { BUILD_MAGEGUILD5, 5 },
    { BUILD_SHRINE, 10 }, { BUILD_SHIPYARD, 4 }, { 0, 0 }
};
static const BuildOrder bo_wizard[] = {
    { BUILD_CASTLE, 2 }, { BUILD_STATUE, 1 }, { BUILD_MARKETPLACE, 1 }, { DWELLING_UPGRADE6, 1 }, { DWELLING_MONSTER6, 1 }, { DWELLING_UPGRADE5, 1 },
    { DWELLING_MONSTER5, 1 }, { DWELLING_MONSTER4, 1 }, { DWELLING_MONSTER3, 1 }, { DWELLING_MONSTER2, 1 }, { DWELLING_MONSTER1, 1 },
    { BUILD_MAGEGUILD1, 1 }, { DWELLING_UPGRADE3, 4 }, { BUILD_SPEC, 2 }, { BUILD_WEL2, 8 }, { BUILD_MAGEGUILD2, 3 },
    { BUILD_MAGEGUILD3, 4 }, { BUILD_MAGEGUILD4, 4 }, { BUILD_MAGEGUILD5, 4 }, { BUILD_TAVERN, 10 }, { BUILD_THIEVESGUILD, 10 },
    { BUILD_SHIPYARD, 4 }, { 0, 0 }
};
static const BuildOrder bo_income[] = { { BUILD_CASTLE, 1 }, { BUILD_STATUE, 1 }, { BUILD_MARKETPLACE, 1 }, { 0, 0 } };
static const BuildOrder bo_income_warlock[] = { { BUILD_CASTLE, 1 }, { BUILD_STATUE, 1 }, { BUILD_MARKETPLACE, 1 }, { BUILD_SPEC, 1 }, { 0, 0 } };
static const BuildOrder bo_defensive[] = { { BUILD_LEFTTURRET, 1 }, { BUILD_RIGHTTURRET, 1 }, { BUILD_MOAT, 1 }, { BUILD_CAPTAIN, 1 }, { 0, 0 } };
static const BuildOrder bo_support[] = { { BUILD_MAGEGUILD1, 1 }, { BUILD_SPEC, 2 }, { BUILD_TAVERN, 1 }, { 0, 0 } };
static const BuildOrder bo_guild[] = { { BUILD_MAGEGUILD2, 2 }, { BUILD_MAGEGUILD3, 2 }, { BUILD_MAGEGUILD4, 1 }, { BUILD_MAGEGUILD5, 1 }, { 0, 0 } };

static const BuildOrder *build_order(int race)
{
    switch (race) {
    case R_KNIGHT: return bo_knight;
    case R_NECROMANCER: return bo_necromancer;
    case R_WIZARD: return bo_wizard;
    case R_SORCERESS: return bo_sorceress;
    case R_BARBARIAN: return bo_barbarian;
    default: return bo_generic;
    }
}

/* updateKingdomBudget */
static void update_budget(AiCtx *c)
{
    World *w = c->w;
    int32_t req[RS_COUNT] = { 0 };
    int k, r;
    memset(c->budget_prio, 0, sizeof c->budget_prio);
    memset(c->budget_rec, 0, sizeof c->budget_rec);
    for (k = 0; k < w->ncastles; k++) {
        const Castle *cs = &w->castles[k];
        const BuildOrder *o;
        if (cs->color != c->color)
            continue;
        for (o = build_order(cs->race); o->b; o++)
            if (castle_check_build(cs, c->k->res, o->b) == BS_LACK_RESOURCES) {
                int32_t cost[RS_COUNT];
                building_cost(o->b, cs->race, cost);
                for (r = 0; r < RS_COUNT; r++)
                    if (cost[r] - c->k->res[r] > req[r])
                        req[r] = cost[r] - c->k->res[r];
            }
        if (cs->buildings & DWELLING_MONSTER6) {
            unsigned m = monster_info(dwelling_monster(cs->race, DWELLING_MONSTER6))->upgrade;
            int32_t f[RS_COUNT];
            monster_cost1(m, f);
            for (r = 0; r < RS_COUNT; r++)
                if (f[r] > 0)
                    c->budget_rec[r] = 1;
        }
    }
    for (r = 0; r < RS_COUNT; r++)
        c->budget_prio[r] = req[r] > 0;
}

/* ---------------------------------------------------------------- building (ai_planner_castle.cpp) */

static void touched(AiCtx *c, int32_t tile);

/* AI::BuildIfPossible */
static int build_if_possible(AiCtx *c, int k, uint32_t b)
{
    Castle *cs = &c->w->castles[k];
    int st = castle_can_build(cs, c->k, b);
    if (st == BS_LACK_RESOURCES) {
        int32_t cost[RS_COUNT];
        building_cost(b, cs->race, cost);
        if (!market_trade(c, cost))
            return 0;
    } else if (st != BS_ALLOW_BUILD) {
        return 0;
    }
    {
        /* Castle::BuyBuilding: the castle's map sprite, the guest hero's guild spells */
        int32_t changed[40];
        int n = 0;
        if (!world_castle_build(c->w, k, b, changed, 40, &n))
            return 0;
        for (st = 0; st < n; st++)
            touched(c, changed[st]);
        if (n && c->hk->map_changed)
            c->hk->map_changed(c->w, changed, n, c->hk->user);
    }
    c->st.built++;
    logf_(c, "  %s builds %08lx", cs->name, (unsigned long)b);
    return 1;
}

/* AI::BuildIfEnoughFunds */
static int build_if_enough(AiCtx *c, int k, uint32_t b, unsigned mult)
{
    int32_t cost[RS_COUNT], tx[RS_COUNT];
    int r;
    if (mult < 1 || mult > 99)
        return 0;
    building_cost(b, c->w->castles[k].race, cost);
    for (r = 0; r < RS_COUNT; r++)
        cost[r] *= (int32_t)mult;
    if (!kingdom_can_pay(c->k, cost) && !market_transaction(c, cost, tx))
        return 0;
    return build_if_possible(c, k, b);
}

/* Build (with Difficulty::allowAIToBuildCastleBuilding) */
static int build_list(AiCtx *c, int k, const BuildOrder *o, unsigned mult)
{
    for (; o->b; o++) {
        unsigned m = o->prio * mult;
        if (c->w->difficulty == DIFF_EASY && (o->b == DWELLING_MONSTER6 || o->b == BUILD_MAGEGUILD5))
            continue;
        if (m == 1 ? build_if_possible(c, k, o->b) : build_if_enough(c, k, o->b, m))
            return 1;
    }
    return 0;
}

/* CastleDevelopment's "is it worth buying a boat": Castle::AllowBuyBoat( false ), a hero to use
 * it, four boats' worth of funds (SIMPLIFIED: fheroes2 two on an island or peninsula) or what
 * the marketplace makes of them; then Castle::BuyBoat. */
static void buy_boat(AiCtx *c, int k)
{
    World *w = c->w;
    int32_t want[RS_COUNT], one[RS_COUNT], tx[RS_COUNT], changed[4];
    int i, n, heroes = 0, ok;
    if (!castle_is_built(&w->castles[k], BUILD_SHIPYARD) || castle_has_boat(w, k) || castle_boat_tile(w, k) < 0)
        return;
    for (i = 0; i < w->nheroes; i++)
        if (!w->heroes[i].gone && w->heroes[i].color == c->color)
            heroes++;
    if (!heroes)
        return;
    memset(one, 0, sizeof one);
    one[RS_GOLD] = BOAT_COST_GOLD;
    one[RS_WOOD] = BOAT_COST_WOOD;
    for (i = 0; i < RS_COUNT; i++)
        want[i] = one[i] * 4;
    ok = c->k->res[RS_GOLD] >= want[RS_GOLD] && c->k->res[RS_WOOD] >= want[RS_WOOD];
    if (!ok && market_transaction(c, want, tx))
        ok = (c->k->res[RS_GOLD] >= one[RS_GOLD] && c->k->res[RS_WOOD] >= one[RS_WOOD]) || market_trade(c, one);
    if (!ok)
        return;
    changed[0] = castle_boat_tile(w, k);
    n = castle_buy_boat(w, k, changed, 4);
    if (n <= 0)
        return;
    c->st.boats_bought++;
    logf_(c, "  %s buys a boat", w->castles[k].name);
    for (i = 0; i < n; i++)
        touched(c, changed[i]);
    if (c->hk->map_changed)
        c->hk->map_changed(w, changed, n, c->hk->user);
}

/* CastleDevelopment */
static int castle_development(AiCtx *c, int k, int safety, int spell_level)
{
    Castle *cs = &c->w->castles[k];
    if (c->w->difficulty == DIFF_EASY && c->w->day % 2 != 0)
        return 0; /* allowAIToDevelopCastlesOnDay */
    if (castle_is_castle(cs) && !castle_is_built(cs, BUILD_WELL) && c->w->day > 6)
        return build_if_possible(c, k, BUILD_WELL);
    if (build_list(c, k, cs->race == R_WARLOCK ? bo_income_warlock : bo_income, 1))
        return 1;
    /* SIMPLIFIED: no island / peninsula shipyard rule (no regions) */
    if (build_list(c, k, build_order(cs->race), 1))
        return 1;
    if (castle_mage_guild_level(cs) < spell_level && safety > 0 && build_list(c, k, bo_guild, 1))
        return 1;
    buy_boat(c, k);
    if (build_list(c, k, bo_defensive, 10))
        return 1;
    return build_list(c, k, bo_support, 10);
}

/* ---------------------------------------------------------------- armies */

/* Army::JoinStrongestFromArmy: taker takes the strongest troops of both; a hero giver keeps at
 * least one creature. */
static void join_strongest(Army *taker, Army *giver, int giver_is_hero)
{
    Troop all[2 * ARMY_SLOTS];
    uint32_t str[2 * ARMY_SLOTS];
    int n = 0, i, j;
    for (i = 0; i < ARMY_SLOTS; i++) {
        const Troop *src[2];
        int s;
        src[0] = &taker->t[i];
        src[1] = &giver->t[i];
        for (s = 0; s < 2; s++) {
            if (!troop_is_valid(src[s]))
                continue;
            for (j = 0; j < n; j++)
                if (all[j].monster == src[s]->monster) {
                    uint32_t t = (uint32_t)all[j].count + src[s]->count;
                    all[j].count = (uint16_t)(t > 65535 ? 65535 : t);
                    break;
                }
            if (j == n)
                all[n++] = *src[s];
        }
    }
    for (i = 0; i < n; i++)
        str[i] = troop_str(all[i].monster, all[i].count);
    for (i = 0; i < n; i++) { /* sort strongest first */
        int b = i;
        Troop tt;
        uint32_t ts;
        for (j = i + 1; j < n; j++)
            if (str[j] > str[b])
                b = j;
        tt = all[i], all[i] = all[b], all[b] = tt;
        ts = str[i], str[i] = str[b], str[b] = ts;
    }
    army_clear(taker);
    army_clear(giver);
    for (i = 0; i < n; i++)
        army_add(i < ARMY_SLOTS ? taker : giver, all[i].monster, all[i].count);
    if (giver_is_hero && army_is_empty(giver) && n > 0) {
        /* keep one creature of the weakest stack */
        int last = n < ARMY_SLOTS ? n - 1 : ARMY_SLOTS - 1, s;
        for (s = 0; s < ARMY_SLOTS; s++)
            if (troop_is_valid(&taker->t[s]) && taker->t[s].monster == all[last].monster) {
                if (taker->t[s].count > 1)
                    taker->t[s].count--;
                else
                    taker->t[s].count = 0, taker->t[s].monster = MON_UNKNOWN;
                army_add(giver, all[last].monster, 1);
                break;
            }
    }
}

static int weakest_slot(const Army *a)
{
    int i, b = -1;
    uint32_t bs = UINT32_MAX;
    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&a->t[i])) {
            uint32_t s = troop_str(a->t[i].monster, a->t[i].count);
            if (s < bs)
                bs = s, b = i;
        }
    return b;
}

/* Army::UpgradeTroops(castle) */
static void upgrade_troops(AiCtx *c, Castle *cs, Army *a)
{
    int i;
    for (i = 0; i < ARMY_SLOTS; i++) {
        Troop *t = &a->t[i];
        unsigned up;
        int32_t f[RS_COUNT];
        if (!troop_is_valid(t) || (up = castle_upgrade_of(cs, t->monster)) == MON_UNKNOWN)
            continue;
        upgrade_cost(t->monster, up, t->count, f);
        if (!kingdom_can_pay(c->k, f))
            continue;
        kingdom_pay(c->k, f);
        t->monster = (uint8_t)up;
    }
}

static unsigned role_of(const AiCtx *c, int hero) { return c->role[hero]; }

/* reinforceCastle */
static void reinforce_castle(AiCtx *c, int k)
{
    World *w = c->w;
    Castle *cs = &w->castles[k];
    Army *gar = &cs->army;
    int guest = castle_guest(w, cs), lvl;
    Army *ga = guest >= 0 && w->heroes[guest].color == c->color ? &w->heroes[guest].st.army : NULL;
    if (!ga)
        guest = -1;
    upgrade_troops(c, cs, gar);
    army_merge(gar);
    if (ga) {
        upgrade_troops(c, cs, ga);
        army_merge(ga);
    }
    for (lvl = CASTLE_DWELLINGS - 1; lvl >= 0; lvl--) {
        uint32_t cnt = castle_recruit_limit(cs, c->k, (unsigned)lvl), got;
        unsigned mon = castle_level_monster(cs, (unsigned)lvl);
        if (!cnt || !monster_is_valid(mon))
            continue;
        got = castle_recruit(cs, c->k, (unsigned)lvl, cnt, NULL);
        if (!got && ga)
            got = castle_recruit(cs, c->k, (unsigned)lvl, cnt, ga);
        if (!got && ga) {
            /* free a garrison slot by moving a troop to the guest hero */
            int s;
            for (s = 0; s < ARMY_SLOTS && !got; s++)
                if (troop_is_valid(&gar->t[s]) && army_add(ga, gar->t[s].monster, gar->t[s].count)) {
                    gar->t[s].count = 0, gar->t[s].monster = MON_UNKNOWN;
                    got = castle_recruit(cs, c->k, (unsigned)lvl, cnt, NULL);
                }
        }
        if (!got) {
            /* dismiss the weakest unit if it is weaker than the new one */
            Army *wa = gar;
            int s = weakest_slot(gar);
            if (ga) {
                int s2 = weakest_slot(ga);
                if (s2 >= 0 && (s < 0 || troop_str(ga->t[s2].monster, ga->t[s2].count) < troop_str(gar->t[s].monster, gar->t[s].count)))
                    wa = ga, s = s2;
            }
            if (s >= 0 && troop_str(wa->t[s].monster, wa->t[s].count) <= troop_str(mon, cnt)) {
                wa->t[s].count = 0, wa->t[s].monster = MON_UNKNOWN;
                got = castle_recruit(cs, c->k, (unsigned)lvl, cnt, wa == ga ? ga : NULL);
            }
        }
        if (got) {
            c->st.recruited += got;
            logf_(c, "  %s hires %lu %s", cs->name, (unsigned long)got, monster_info(mon)->plural);
        }
    }
    if (ga) {
        Hero *h = &w->heroes[guest];
        join_strongest(ga, gar, 0);
        if (castle_is_castle(cs) && c->safety[k] <= 100 && army_is_empty(gar) && army_troop_count(ga) > 1) {
            int fighter = role_of(c, guest) == ROLE_FIGHTER || role_of(c, guest) == ROLE_CHAMPION;
            uint32_t total = army_strength(ga), lim = total / (fighter ? 20 : 10);
            int s = army_slowest(ga), half = 0;
            if (s < 0 || troop_str(ga->t[s].monster, ga->t[s].count) > lim) {
                s = -1;
                if (!fighter) {
                    int ws = weakest_slot(ga);
                    if (ws >= 0 && troop_str(ga->t[ws].monster, ga->t[ws].count) <= lim)
                        s = ws, half = 1;
                }
            }
            if (s >= 0) {
                uint16_t n = half ? (uint16_t)(ga->t[s].count / 2) : ga->t[s].count;
                if (n && army_add(gar, ga->t[s].monster, n)) {
                    ga->t[s].count = (uint16_t)(ga->t[s].count - n);
                    if (!ga->t[s].count)
                        ga->t[s].monster = MON_UNKNOWN;
                }
            }
        }
        (void)h;
    }
}

/* transferSlowestTroopsToGarrison */
static void transfer_slowest(AiCtx *c, int hero, int k)
{
    Army *a = &c->w->heroes[hero].st.army, *g = &c->w->castles[k].army;
    int order[ARMY_SLOTS], n = 0, i, j;
    army_merge(g);
    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&a->t[i]))
            order[n++] = i;
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++)
            if (monster_info(a->t[order[j]].monster)->speed < monster_info(a->t[order[i]].monster)->speed) {
                int t = order[i];
                order[i] = order[j], order[j] = t;
            }
    for (i = 0; i < n - 1; i++) { /* the fastest stays */
        Troop *t = &a->t[order[i]];
        if (!army_add(g, t->monster, t->count))
            break;
        t->count = 0, t->monster = MON_UNKNOWN;
    }
}

/* ---------------------------------------------------------------- heroes: hire / remove */

int ai_hire_hero(World *w, int castle, unsigned id)
{
    Castle *cs;
    Kingdom *k;
    Hero *h;
    int32_t tile, cost[RS_COUNT] = { 0 };
    int i, mine = 0;
    if (castle < 0 || castle >= w->ncastles || id == HERO_UNKNOWN || id >= HERO_COUNT || (w->taken[id] & HP_TAKEN))
        return -1;
    cs = &w->castles[castle];
    if (cs->color >= 6 || !castle_is_castle(cs))
        return -1;
    tile = world_index(w, cs->x, cs->y);
    if (w->hero_at[tile])
        return -1;
    k = &w->kingdoms[cs->color];
    for (i = 0; i < w->nheroes; i++)
        if (w->heroes[i].color == cs->color)
            mine++;
    for (i = 0; i < w->nheroes && !w->heroes[i].gone; i++)
        ;
    cost[RS_GOLD] = RECRUIT_HERO_GOLD;
    if (mine >= KINGDOM_MAX_HEROES || !kingdom_can_pay(k, cost) || (i == w->nheroes && w->nheroes >= MAX_HEROES))
        return -1;
    kingdom_pay(k, cost);
    for (i = 0; i < w->nheroes; i++)
        if (w->heroes[i].gone)
            break; /* reuse the slot of a hero who left the map */
    h = &w->heroes[i];
    memset(h, 0, sizeof *h);
    herostats_new(&h->st, id, &w->seed);
    if (army_is_empty(&h->st.army))
        army_hero_minimal(&h->st.army, h->st.race);
    w->taken[id] |= HP_TAKEN;
    h->x = cs->x;
    h->y = cs->y;
    h->color = cs->color;
    h->race = h->st.race;
    h->portrait = h->st.portrait;
    h->dir = D_RIGHT;
    h->sprite = 18;
    h->path.dest = -1;
    memcpy(h->name, h->st.name, sizeof h->name);
    h->under = w->types[tile];
    w->types[tile] = OBJ_HERO;
    w->hero_at[tile] = (int16_t)(i + 1);
    if (i == w->nheroes)
        w->nheroes++;
    h->move_points = world_max_move_points(w, h);
    return i;
}

static void note_tile(AiCtx *c, int32_t tile);

/* The hero leaves the map (world_remove_hero: indices stay, the hero is marked gone). */
static void remove_hero(AiCtx *c, int hero)
{
    int32_t t = tile_of(c->w, &c->w->heroes[hero]);
    int i;
    if (c->w->heroes[hero].gone)
        return;
    logf_(c, "  %s (%s) is gone", c->w->heroes[hero].name, c->w->heroes[hero].color == c->color ? "ours" : "enemy");
    if (c->w->heroes[hero].color == c->color)
        c->st.lost++;
    world_remove_hero(c->w, hero);
    for (i = 0; i < c->nen; i++)
        if (c->en[i].hero == hero) {
            c->en[i] = c->en[--c->nen];
            i--;
        }
    c->pf_hero = -1;
    c->cur_hero = -1;
    if (c->hk->hero_removed)
        c->hk->hero_removed(c->w, hero, c->hk->user);
    aipath_hero_moved(c->pf, c->w, t);
    note_tile(c, t);
}

/* ---------------------------------------------------------------- validity (isValidObjectForHero) */

static uint32_t join_threshold(const AiCtx *c, int hero) /* getAIMinimumJoiningArmyStrength, army.h units */
{
    static const uint8_t permille[5] = { 10, 15, 20, 25, 30 }; /* scout, courier, hunter, fighter, champion */
    return army_strength(&c->w->heroes[hero].st.army) / 100 * permille[role_of(c, hero)] / 10;
}

static int valuable_to_obtain(uint32_t troop, uint32_t threshold, int has)
{
    if (has)
        threshold /= 2;
    return troop > threshold;
}

static int valuable_to_hire(AiCtx *c, int hero, int32_t tile, unsigned type)
{
    const Army *a = &c->w->heroes[hero].st.army;
    const TileMeta *t = tilestate_get(c->w, tile);
    unsigned mon = tilestate_monster(c->w, tile, type);
    int32_t one[RS_COUNT];
    int32_t q;
    uint32_t n;
    int has;
    if (!t || !t->m0 || !monster_is_valid(mon))
        return 0;
    has = army_has(a, mon);
    if (!has && army_troop_count(a) >= ARMY_SLOTS)
        return 0;
    monster_cost1(mon, one);
    q = funds_quotient(c->k->res, one);
    if (q <= 0)
        return 0;
    n = (uint32_t)q < t->m0 ? (uint32_t)q : t->m0;
    return valuable_to_obtain(troop_str(mon, n), join_threshold(c, hero), has);
}

static int ai_should_visit_castle(AiCtx *c, int hero, int32_t tile, uint32_t strength)
{
    const World *w = c->w;
    int k = castle_index_at(w, tile);
    const Castle *cs;
    if (k < 0)
        return 0;
    cs = &w->castles[k];
    if (cs->color == w->heroes[hero].color)
        return castle_guest(w, cs) < 0;
    if (world_friends(w, w->heroes[hero].color, cs->color))
        return 0; /* an ally's */
    return gt_scaled(strength, 10, garrison_strength(w, cs), is_losing(c) ? AI_ADV_DESPERATE : AI_ADV_MEDIUM);
}

static int shrine_level(unsigned type) { return type == OBJ_SHRINE_FIRST_CIRCLE ? 1 : type == OBJ_SHRINE_SECOND_CIRCLE ? 2 : 3; }

static int valid_object(AiCtx *c, int hero, int32_t tile, unsigned type)
{
    World *w = c->w;
    const Hero *h = &w->heroes[hero];
    const Army *a = &h->st.army;
    const TileMeta *t = tilestate_get(w, tile);
    uint32_t hs = hero == c->cur_hero ? c->cur_hs : hero_strength(h);
    int hi = hero;
    switch (type) {
    case OBJ_BARREL:
    case OBJ_BOTTLE:
    case OBJ_CAMPFIRE:
    case OBJ_FLOTSAM:
    case OBJ_RESOURCE:
    case OBJ_SEA_CHEST:
    case OBJ_SHIPWRECK_SURVIVOR:
    case OBJ_TREASURE_CHEST:
        return 1;
    case OBJ_BUOY:
    case OBJ_TEMPLE:
        return !visit_type(w, hi, type, 0) && hero_morale(c, hi) < 3 && !army_all_undead(a);
    case OBJ_ALCHEMIST_LAB:
    case OBJ_LIGHTHOUSE:
    case OBJ_MINE:
    case OBJ_SAWMILL:
        return !is_friend_color(c, action_owner(w, tile)); /* no guarded capture objects on MP2 maps */
    case OBJ_ABANDONED_MINE:
        return stronger_than(c, hs, tile, type, AI_ADV_LARGE);
    case OBJ_LEAN_TO:
    case OBJ_MAGIC_GARDEN:
    case OBJ_SKELETON:
    case OBJ_WAGON:
    case OBJ_WATER_WHEEL:
    case OBJ_WINDMILL:
        return tile_has_items(w, tile, type);
    case OBJ_ARTIFACT: {
        unsigned cond;
        if (bag_full(h) || !t || !artifact_is_valid(t->m0))
            return 0;
        if (t->m0 == ART_MAGIC_BOOK && herostats_has_spell_book(&h->st))
            return 0;
        cond = t->m2;
        if (cond >= ACC_PAY_2000_GOLD && cond <= ACC_PAY_3000_GOLD_AND_5_RESOURCES) {
            int32_t f[RS_COUNT] = { 0 };
            f[RS_GOLD] = cond == ACC_PAY_2000_GOLD ? 2000 : cond == ACC_PAY_2500_GOLD_AND_3_RESOURCES ? 2500 : 3000;
            if (cond != ACC_PAY_2000_GOLD && t->m1 >= 1 && t->m1 <= RS_COUNT)
                f[t->m1 - 1] += cond == ACC_PAY_2500_GOLD_AND_3_RESOURCES ? 3 : 5;
            return kingdom_can_pay(c->k, f);
        }
        if (cond == ACC_HAVE_WISDOM)
            return herostats_skill_level(&h->st, SK_WISDOM) != SKL_NONE;
        if (cond == ACC_HAVE_LEADERSHIP)
            return herostats_skill_level(&h->st, SK_LEADERSHIP) != SKL_NONE;
        if (cond >= ACC_FIGHT_50_ROGUES && cond <= ACC_FIGHT_1_BONE_DRAGON)
            return stronger_than(c, hs, tile, type, AI_ADV_LARGE);
        return 1;
    }
    case OBJ_OBSERVATION_TOWER:
        return aipath_fog_count(c->pf, tile, FOG_DIST_OBS_TOWER, 1) > 0;
    case OBJ_OBELISK:
        return !kvisited_tile(c, tile, type);
    case OBJ_SHRINE_FIRST_CIRCLE:
    case OBJ_SHRINE_SECOND_CIRCLE:
    case OBJ_SHRINE_THIRD_CIRCLE:
        if (!t || !herostats_has_spell_book(&h->st))
            return 0;
        if (shrine_level(type) == 3 && herostats_skill_level(&h->st, SK_WISDOM) == SKL_NONE)
            return 0;
        if (!kvisited_tile(c, tile, type))
            return 1;
        return !has_spell(&h->st, t->m0);
    case OBJ_ARENA:
        return !visit_type(w, hi, type, 0);
    case OBJ_FORT:
    case OBJ_GAZEBO:
    case OBJ_MERCENARY_CAMP:
    case OBJ_STANDING_STONES:
    case OBJ_WITCH_DOCTORS_HUT:
        return !visit_is(w, hi, tile, type, 0);
    case OBJ_WITCHS_HUT: {
        unsigned sk = t ? t->m0 : 0, i, full = 1;
        for (i = 0; i < HERO_SEC_SKILLS; i++)
            if (h->st.sec_skill[i] == SK_NONE || h->st.sec_level[i] == SKL_NONE)
                full = 0;
        if (full || !sk)
            return 0;
        if (!kvisited_tile(c, tile, type))
            return 1;
        if (herostats_skill_level(&h->st, sk) != SKL_NONE)
            return 0;
        if (sk == SK_LEADERSHIP && army_all_undead(a))
            return 0;
        if ((sk == SK_MYSTICISM || sk == SK_EAGLE_EYE) && !herostats_has_spell_book(&h->st))
            return 0;
        return 1; /* TODO: Navigation on maps without water */
    }
    case OBJ_TREE_OF_KNOWLEDGE: {
        int32_t f[RS_COUNT] = { 0 };
        if (visit_is(w, hi, tile, type, 0))
            return 0;
        if (!t || !t->m0 || t->m0 > RS_COUNT)
            return 1;
        f[t->m0 - 1] = (int32_t)t->m1 * 5;
        return kingdom_can_pay(c->k, f);
    }
    case OBJ_FAERIE_RING:
    case OBJ_FOUNTAIN:
    case OBJ_IDOL:
    case OBJ_MERMAID:
        return !visit_type(w, hi, type, 0) && hero_luck(c, hi) < 3;
    case OBJ_OASIS:
    case OBJ_WATERING_HOLE: {
        uint32_t d = aipath_cost(c->pf, tile);
        if (visit_type(w, hi, type, 0) || !d)
            return 0;
        return 2 * d < (type == OBJ_OASIS ? 800u : 400u) || hero_morale(c, hi) < 3;
    }
    case OBJ_MAGIC_WELL:
        return !visit_type(w, hi, type, 0) && herostats_has_spell_book(&h->st) && h->st.spell_points < herostats_max_spell_points(&h->st);
    case OBJ_ARTESIAN_SPRING:
        return !visit_any_kingdom(w, tile, type) && herostats_has_spell_book(&h->st) && h->st.spell_points < 2 * herostats_max_spell_points(&h->st);
    case OBJ_XANADU:
        return !visit_is(w, hi, tile, type, 0);
    case OBJ_ARCHER_HOUSE:
    case OBJ_CAVE:
    case OBJ_DWARF_COTTAGE:
    case OBJ_EXCAVATION:
    case OBJ_GOBLIN_HUT:
    case OBJ_HALFLING_HOLE:
    case OBJ_PEASANT_HUT:
    case OBJ_TREE_HOUSE:
    case OBJ_WATCH_TOWER: {
        unsigned mon = tilestate_monster(w, tile, type);
        int has;
        if (!t || !t->m0 || !monster_is_valid(mon))
            return 0;
        has = army_has(a, mon);
        if (!has && army_troop_count(a) >= ARMY_SLOTS)
            return 0;
        return valuable_to_obtain(troop_str(mon, t->m0), join_threshold(c, hi), has);
    }
    case OBJ_AIR_ALTAR:
    case OBJ_BARROW_MOUNDS:
    case OBJ_DESERT_TENT:
    case OBJ_EARTH_ALTAR:
    case OBJ_FIRE_ALTAR:
    case OBJ_GENIE_LAMP:
    case OBJ_RUINS:
    case OBJ_TREE_CITY:
    case OBJ_WAGON_CAMP:
    case OBJ_WATER_ALTAR:
        return valuable_to_hire(c, hi, tile, type);
    case OBJ_CITY_OF_DEAD:
    case OBJ_DRAGON_CITY:
    case OBJ_TROLL_BRIDGE:
        if (t && t->color == C_NONE)
            return stronger_than(c, hs, tile, type, AI_ADV_MEDIUM);
        return valuable_to_hire(c, hi, tile, type);
    case OBJ_FREEMANS_FOUNDRY:
        return army_has(a, MON_PIKEMAN) || army_has(a, MON_SWORDSMAN) || army_has(a, MON_IRON_GOLEM);
    case OBJ_HILL_FORT:
        return army_has(a, MON_DWARF) || army_has(a, MON_ORC) || army_has(a, MON_OGRE);
    case OBJ_STABLES: {
        uint32_t d = aipath_cost(c->pf, tile), days = 7 - date_day_of_week(w->day) + 1;
        if (army_has(a, MON_CAVALRY))
            return 1;
        if (visit_type(w, hi, type, 0) || !d)
            return 0;
        return days * 400 > 2 * d;
    }
    case OBJ_DERELICT_SHIP:
    case OBJ_GRAVEYARD:
    case OBJ_SHIPWRECK:
        return !kvisited_tile(c, tile, type) && tile_has_items(w, tile, type) && tile_army_strength(c, tile, type) > 0 &&
               stronger_than(c, hs, tile, type, 20);
    case OBJ_PYRAMID:
        return !kvisited_tile(c, tile, type) && tile_has_items(w, tile, type) && herostats_skill_level(&h->st, SK_WISDOM) == SKL_EXPERT &&
               stronger_than(c, hs, tile, type, AI_ADV_LARGE);
    case OBJ_MONSTER:
        return stronger_than(c, hs, tile, type, is_losing(c) ? 10 : AI_ADV_MEDIUM);
    case OBJ_HERO: {
        int o = w->hero_at[tile] - 1;
        const Hero *oh;
        int in_castle;
        if (o < 0 || o == hero)
            return 0;
        oh = &w->heroes[o];
        in_castle = oh->under == OBJ_CASTLE;
        if (oh->color == h->color)
            return !c->met[hero][o] && !in_castle;
        if (world_friends(w, h->color, oh->color))
            return 0; /* an ally */
        if (in_castle)
            return ai_should_visit_castle(c, hi, tile, hs);
        return gt_scaled(hs, 10, hero_strength(oh), is_losing(c) ? AI_ADV_DESPERATE : AI_ADV_SMALL);
    }
    case OBJ_CASTLE:
        return ai_should_visit_castle(c, hi, tile, hs);
    case OBJ_MAGELLANS_MAPS: {
        int32_t f[RS_COUNT] = { 0 };
        f[RS_GOLD] = MAGELLAN_GOLD;
        return !kvisited_type(c, type) && kingdom_can_pay(c->k, f);
    }
    case OBJ_BARRIER:
        return t && (c->k->visited_tents & 1u << t->m0) != 0;
    case OBJ_TRAVELLER_TENT:
        return t && !(c->k->visited_tents & 1u << t->m0);
    case OBJ_DAEMON_CAVE: /* the AI always fights the servants */
        return tile_has_items(w, tile, type) && stronger_than(c, hs, tile, type, AI_ADV_MEDIUM);
    case OBJ_JAIL:
        return kingdom_hero_count(w, c->color) < KINGDOM_HEROES_MAX;
    case OBJ_HUT_OF_MAGI: {
        int32_t eye[1];
        return !kvisited_type(c, type) && advmap_eyes_of_magi(w, eye, 1) > 0;
    }
    case OBJ_ALCHEMIST_TOWER: {
        int32_t f[RS_COUNT] = { 0 };
        f[RS_GOLD] = 750; /* PaymentConditions::ForAlchemist */
        return action_cursed_artifacts(&h->st) > 0 && kingdom_can_pay(c->k, f);
    }
    case OBJ_SIRENS: /* no brains for these yet (fheroes2 neither) */
    case OBJ_SPHINX:
    default:
        return 0; /* objects the AI does not use (see valuable()) */
    }
}

/* ---------------------------------------------------------------- values */

static int32_t castle_value(AiCtx *c, int hero, const Castle *cs, int fighter, int depth)
{
    int32_t v = castle_building_value(cs) * (fighter ? 500 : 150) + (fighter ? 15000 : 3000);
    if (is_losing(c))
        v += 15000;
    if (cs->color == c->w->heroes[hero].color) {
        v = fighter ? v * 3 / 2 : v * 5 / 4;
    } else {
        int32_t ct = world_index(c->w, cs->x, cs->y);
        if (depth == 0 && is_critical_task(c, ct)) {
            const AiTask *t = task_find(c, ct);
            int i;
            for (i = 0; t && i < t->nsec; i++) {
                int k = castle_index_at(c->w, t->sec[i]);
                if (k >= 0) {
                    int32_t v2 = castle_value(c, hero, &c->w->castles[k], fighter, 1) * 2;
                    if (v2 > v)
                        v = v2;
                }
            }
        }
        if (army_is_empty(&cs->army) && castle_guest(c->w, cs) < 0)
            v = fighter ? v * 3 / 2 : v * 5 / 4;
    }
    return v;
}

static int32_t meeting_value(const AiCtx *c, int giver, int taker) /* Heroes::getMeetingValue */
{
    const Hero *g = &c->w->heroes[giver], *t = &c->w->heroes[taker];
    int i, art = 0, fit = 0;
    int32_t av = bag_value10(c->w, &g->st, 1) * 5;
    for (i = 0; i < HERO_ARTIFACTS; i++) {
        if (artifact_is_valid(g->st.artifacts[i]) && g->st.artifacts[i] != ART_MAGIC_BOOK)
            art++;
        if (t->st.artifacts[i] == ART_UNKNOWN)
            fit++;
    }
    if (art > fit)
        av = art ? fit * av / art : 0;
    return (int32_t)(reinforcement_value(&t->st.army, g->st.army.t, ARMY_SLOTS) / 10) + av * 100 / 10;
}

static int32_t spell_value(const Hero *h, unsigned level) /* SIMPLIFIED Spell::getStrategicValue */
{
    unsigned cost = 5 * level, casts = cost ? h->st.spell_points / cost : 0;
    if (casts > 10)
        casts = 10;
    if (!casts)
        return 0;
    return (int32_t)(250 * level * (casts == 1 ? 10 : casts * 10 - casts * casts / 2) / 10);
}

static int32_t general_value(AiCtx *c, int hero, int32_t tile, unsigned type, uint32_t dist, int32_t ignore)
{
    World *w = c->w;
    const Hero *h = &w->heroes[hero];
    const TileMeta *t = tilestate_get(w, tile);
    switch (type) {
    case OBJ_CASTLE: {
        int k = castle_index_at(w, tile);
        int32_t v;
        if (k < 0)
            return ignore;
        if (w->castles[k].color == h->color) {
            if (is_critical_task(c, tile))
                return castle_value(c, hero, &w->castles[k], 0, 0);
            v = castle_visit_value(c, hero, &w->castles[k]);
            if (!is_priority_task(c, tile) && v < 500)
                return ignore;
            return v;
        }
        return castle_value(c, hero, &w->castles[k], 0, 0);
    }
    case OBJ_HERO: {
        int o = w->hero_at[tile] - 1;
        const Hero *oh;
        int32_t v;
        if (o < 0)
            return ignore;
        oh = &w->heroes[o];
        if (oh->color == h->color) {
            int diff = w->difficulty == DIFF_EASY ? 10 : 2;
            if (role_of(c, hero) > role_of(c, o))
                return ignore;
            if (role_of(c, hero) == role_of(c, o) && stats_value(&h->st) + (unsigned)diff > stats_value(&oh->st))
                return ignore;
            v = meeting_value(c, o, hero);
            return v < 250 ? ignore : v > 10000 ? 10000 : v;
        }
        v = 5000;
        if (is_critical_task(c, tile)) {
            const AiTask *tk = task_find(c, tile);
            int i;
            for (i = 0; tk && i < tk->nsec; i++) {
                int k = castle_index_at(w, tk->sec[i]);
                if (k >= 0) {
                    int32_t v2 = castle_value(c, hero, &w->castles[k], 0, 0) * 2;
                    if (v2 > v)
                        v = v2;
                }
            }
        } else if (oh->under == OBJ_CASTLE) {
            int k = castle_index_at(w, tile);
            if (k >= 0)
                v += castle_value(c, hero, &w->castles[k], 0, 0);
        } else if (w->kingdoms[oh->color].control == CONTROL_AI) {
            v = v * 4 / 5;
        }
        return v;
    }
    case OBJ_MONSTER: {
        unsigned mon = tilestate_monster(w, tile, OBJ_MONSTER);
        if (!t || !monster_is_valid(mon))
            return -DANGER_PENALTY;
        return 1000 + (int32_t)(t->m0 * monster_info(mon)->hp / 100);
    }
    case OBJ_ALCHEMIST_LAB:
    case OBJ_MINE:
    case OBJ_SAWMILL:
    case OBJ_ABANDONED_MINE: {
        int rs;
        int32_t amount;
        if (type == OBJ_ABANDONED_MINE) {
            rs = RS_GOLD;
            amount = mine_income(RS_GOLD);
        } else {
            if (action_owner(w, tile) == h->color)
                return ignore;
            if (!t || t->m0 < 1 || t->m0 > RS_COUNT)
                return ignore;
            rs = (int)t->m0 - 1;
            amount = (int32_t)t->m1;
        }
        return amount * res_prio10(c, rs, 1) / 10;
    }
    case OBJ_ARTIFACT:
    case OBJ_SHIPWRECK_SURVIVOR:
        if (!t || !artifact_is_valid(t->m0))
            return ignore;
        return 100 * art_value10(w, t->m0); /* 1000 * value */
    case OBJ_SEA_CHEST:
    case OBJ_TREASURE_CHEST:
        return funds1(c, RS_GOLD, 1500);
    case OBJ_GRAVEYARD:
    case OBJ_SHIPWRECK:
    case OBJ_SKELETON:
        if (!t || !artifact_is_valid(t->m0))
            return -DANGER_PENALTY;
        return 100 * art_value10(w, t->m0);
    case OBJ_WAGON: {
        int32_t f[RS_COUNT] = { 0 }, v;
        if (t && artifact_is_valid(t->m0))
            return 100 * art_value10(w, t->m0);
        if (t && t->m1 >= 1 && t->m1 <= RS_COUNT)
            f[t->m1 - 1] = t->m2;
        v = funds_value(c, f);
        return v < 1 ? ignore : v;
    }
    case OBJ_BOTTLE:
        return 0;
    case OBJ_BARREL:
    case OBJ_CAMPFIRE: {
        int32_t f[RS_COUNT] = { 1, 1, 1, 1, 1, 1, 400 };
        return funds_value(c, f);
    }
    case OBJ_MAGIC_GARDEN: {
        int32_t f[RS_COUNT] = { 0, 0, 0, 0, 0, 3, 250 };
        return funds_value(c, f);
    }
    case OBJ_RESOURCE: {
        int rs = t && t->m0 >= 1 && t->m0 <= RS_COUNT ? (int)t->m0 - 1 : RS_GOLD;
        return funds1(c, rs, rs == RS_GOLD ? 750 : is_common(rs) ? 7 : 4);
    }
    case OBJ_DERELICT_SHIP:
    case OBJ_LEAN_TO:
    case OBJ_WATER_WHEEL:
    case OBJ_WINDMILL: {
        int32_t f[RS_COUNT] = { 0 }, v;
        if (t && t->m0 >= 1 && t->m0 <= RS_COUNT)
            f[t->m0 - 1] = (int32_t)t->m1;
        v = funds_value(c, f);
        return v < 1 ? ignore : v;
    }
    case OBJ_FLOTSAM: {
        int32_t f[RS_COUNT] = { 0, 5, 0, 0, 0, 0, 175 }; /* fheroes2 uses Funds{0, 5, ...}: 5 mercury (sic) */
        return funds_value(c, f);
    }
    case OBJ_LIGHTHOUSE:
        return action_owner(w, tile) == h->color ? -DANGER_PENALTY : 500;
    case OBJ_XANADU:
        return 3000;
    case OBJ_SHRINE_FIRST_CIRCLE:
    case OBJ_SHRINE_SECOND_CIRCLE:
    case OBJ_SHRINE_THIRD_CIRCLE:
        return spell_value(h, (unsigned)shrine_level(type));
    case OBJ_ARENA:
    case OBJ_FORT:
    case OBJ_MERCENARY_CAMP:
    case OBJ_STANDING_STONES:
    case OBJ_TREE_OF_KNOWLEDGE:
    case OBJ_WITCH_DOCTORS_HUT:
    case OBJ_WITCHS_HUT:
        return 500;
    case OBJ_AIR_ALTAR:
    case OBJ_BARROW_MOUNDS:
    case OBJ_CITY_OF_DEAD:
    case OBJ_DESERT_TENT:
    case OBJ_DRAGON_CITY:
    case OBJ_EARTH_ALTAR:
    case OBJ_FIRE_ALTAR:
    case OBJ_GENIE_LAMP:
    case OBJ_RUINS:
    case OBJ_TREE_CITY:
    case OBJ_TROLL_BRIDGE:
    case OBJ_WAGON_CAMP:
    case OBJ_WATER_ALTAR: {
        unsigned mon = tilestate_monster(w, tile, type);
        int32_t one[RS_COUNT], q;
        uint32_t n;
        if (!t || !t->m0 || !monster_is_valid(mon))
            return -DANGER_PENALTY;
        monster_cost1(mon, one);
        q = funds_quotient(c->k->res, one);
        if (q <= 0)
            return -DANGER_PENALTY;
        n = (uint32_t)q < t->m0 ? (uint32_t)q : t->m0;
        return (int32_t)(troop_str(mon, n) / 10);
    }
    case OBJ_ARCHER_HOUSE:
    case OBJ_CAVE:
    case OBJ_DWARF_COTTAGE:
    case OBJ_EXCAVATION:
    case OBJ_GOBLIN_HUT:
    case OBJ_HALFLING_HOLE:
    case OBJ_PEASANT_HUT:
    case OBJ_TREE_HOUSE:
    case OBJ_WATCH_TOWER:
        return t ? (int32_t)(troop_str(tilestate_monster(w, tile, type), t->m0) / 10) : 0;
    case OBJ_OBSERVATION_TOWER: {
        int n = aipath_fog_count(c->pf, tile, FOG_DIST_OBS_TOWER, 0);
        return n ? n : -DANGER_PENALTY;
    }
    case OBJ_OBELISK:
        return 1000; /* TODO: 2500 with the "find the ultimate artifact" victory condition */
    case OBJ_ARTESIAN_SPRING:
    case OBJ_MAGIC_WELL:
        if (!herostats_has_spell_book(&h->st) || h->st.spell_points * (type == OBJ_ARTESIAN_SPRING ? 2u : 1u) >= herostats_max_spell_points(&h->st))
            return -DANGER_PENALTY;
        return herostats_power(&h->st) + herostats_knowledge(&h->st) > 8 ? 1500 : 0; /* SIMPLIFIED isPotentSpellcaster */
    case OBJ_BUOY:
    case OBJ_TEMPLE: {
        int m;
        if (army_all_undead(&h->st.army))
            return 0;
        m = hero_morale(c, hero);
        return m >= 3 ? -DANGER_PENALTY : m == 2 ? -4000 : m == 1 ? -2000 : m == 0 ? 50 : 100;
    }
    case OBJ_STABLES: {
        int32_t days = 7 - (int32_t)date_day_of_week(w->day) + 1, bonus = days * 400 - 2 * (int32_t)dist;
        int32_t up = 0;
        int i;
        for (i = 0; i < ARMY_SLOTS; i++)
            if (troop_is_valid(&h->st.army.t[i]) && h->st.army.t[i].monster == MON_CAVALRY)
                up += (int32_t)((troop_str(MON_CHAMPION, h->st.army.t[i].count) - troop_str(MON_CAVALRY, h->st.army.t[i].count)) / 10);
        if (up > 0)
            return (bonus > 0 ? bonus : 0) + 3 * up;
        return bonus < 0 ? -DANGER_PENALTY : bonus;
    }
    case OBJ_FREEMANS_FOUNDRY:
    case OBJ_HILL_FORT: {
        static const uint8_t foundry[3] = { MON_PIKEMAN, MON_SWORDSMAN, MON_IRON_GOLEM }, fort[3] = { MON_DWARF, MON_ORC, MON_OGRE };
        const uint8_t *m = type == OBJ_HILL_FORT ? fort : foundry;
        int32_t v = 0;
        int i, j;
        for (j = 0; j < 3; j++)
            for (i = 0; i < ARMY_SLOTS; i++)
                if (troop_is_valid(&h->st.army.t[i]) && h->st.army.t[i].monster == m[j]) {
                    unsigned up = monster_info(m[j])->upgrade;
                    v += (int32_t)((troop_str(up, h->st.army.t[i].count) - troop_str(m[j], h->st.army.t[i].count)) / 10);
                }
        return 3 * v;
    }
    case OBJ_OASIS:
    case OBJ_WATERING_HOLE: {
        int32_t b = (type == OBJ_OASIS ? 800 : 400) - 2 * (int32_t)dist;
        return b < 0 ? -DANGER_PENALTY : b;
    }
    case OBJ_GAZEBO: {
        uint32_t next = hero_exp_for_level(hero_level_for_exp(h->st.experience)), need = next > h->st.experience ? next - h->st.experience : 1;
        return need < 1000 ? 1000 : (int32_t)(1000000u / need);
    }
    case OBJ_PYRAMID:
        return 1500;
    case OBJ_FAERIE_RING:
    case OBJ_FOUNTAIN:
    case OBJ_IDOL:
    case OBJ_MERMAID: {
        int l = hero_luck(c, hero);
        return l >= 3 ? -DANGER_PENALTY : l == 2 ? -4000 : l == 1 ? -2000 : l == 0 ? 50 : 100;
    }
    case OBJ_DAEMON_CAVE: /* always 2500 gold after the battle */
        return tile_has_items(w, tile, type) ? funds1(c, RS_GOLD, 2500) : -DANGER_PENALTY;
    case OBJ_MAGELLANS_MAPS:
        return 5000;
    case OBJ_BARRIER:
    case OBJ_TRAVELLER_TENT:
        return 1000; /* most likely more land to explore */
    case OBJ_JAIL:
        return 3000;
    case OBJ_HUT_OF_MAGI: {
        int32_t eyes[64];
        int n = advmap_eyes_of_magi(w, eyes, 64), i, fog = 0;
        for (i = 0; i < n; i++)
            fog += aipath_fog_count(c->pf, eyes[i], FOG_DIST_MAGI_EYES, 1000);
        return fog;
    }
    case OBJ_ALCHEMIST_TOWER:
        return action_cursed_artifacts(&h->st) ? 0 : -DANGER_PENALTY;
    default:
        return is_ingame_action(type) ? -DANGER_PENALTY : 0;
    }
}

/* getFighterObjectValue */
static int32_t fighter_value(AiCtx *c, int hero, int32_t tile, unsigned type, uint32_t dist, int32_t ignore)
{
    World *w = c->w;
    const Hero *h = &w->heroes[hero];
    const TileMeta *t = tilestate_get(w, tile);
    int friends = heroes_near(c, tile) > 1; /* SIMPLIFIED: friendly heroes in the region */
    switch (type) {
    case OBJ_CASTLE: {
        int k = castle_index_at(w, tile);
        int32_t v;
        if (k < 0)
            return ignore;
        if (w->castles[k].color == h->color) {
            if (is_critical_task(c, tile))
                return castle_value(c, hero, &w->castles[k], 1, 0);
            v = castle_visit_value(c, hero, &w->castles[k]);
            if (!is_priority_task(c, tile) && v < 500)
                return ignore;
            return v / 2;
        }
        return castle_value(c, hero, &w->castles[k], 1, 0);
    }
    case OBJ_HERO: {
        int o = w->hero_at[tile] - 1;
        const Hero *oh;
        int32_t v;
        if (o < 0)
            return ignore;
        oh = &w->heroes[o];
        if (oh->color == h->color) {
            int diff = w->difficulty == DIFF_EASY ? 10 : 2;
            if (role_of(c, hero) > role_of(c, o))
                return ignore;
            if (role_of(c, hero) == role_of(c, o) && stats_value(&h->st) + (unsigned)diff + 1 > stats_value(&oh->st))
                return ignore;
            v = meeting_value(c, o, hero);
            return v < 250 ? ignore : v > 5000 ? 5000 : v;
        }
        v = 12000;
        if (is_critical_task(c, tile)) {
            const AiTask *tk = task_find(c, tile);
            int i;
            for (i = 0; tk && i < tk->nsec; i++) {
                int k = castle_index_at(w, tk->sec[i]);
                if (k >= 0) {
                    int32_t v2 = castle_value(c, hero, &w->castles[k], 1, 0) * 2;
                    if (v2 > v)
                        v = v2;
                }
            }
        } else if (oh->under == OBJ_CASTLE) {
            int k = castle_index_at(w, tile);
            if (k >= 0)
                v += castle_value(c, hero, &w->castles[k], 1, 0);
        } else if (w->kingdoms[oh->color].control == CONTROL_AI) {
            v = v * 4 / 5;
        }
        return v;
    }
    case OBJ_MONSTER: {
        unsigned mon = tilestate_monster(w, tile, OBJ_MONSTER);
        if (!t || !monster_is_valid(mon))
            return -DANGER_PENALTY;
        return (friends ? 4000 : 1000) + (int32_t)(t->m0 * monster_info(mon)->hp / 100);
    }
    case OBJ_ABANDONED_MINE:
        return 5000;
    case OBJ_ARTIFACT:
        if (!t || !artifact_is_valid(t->m0))
            return ignore;
        return 150 * art_value10(w, t->m0);
    case OBJ_BARREL:
    case OBJ_CAMPFIRE:
    case OBJ_FLOTSAM:
    case OBJ_LEAN_TO:
    case OBJ_MAGIC_GARDEN:
    case OBJ_RESOURCE:
    case OBJ_WATER_WHEEL:
    case OBJ_WINDMILL:
        if (friends)
            return 100;
        break;
    case OBJ_LIGHTHOUSE:
        return action_owner(w, tile) == h->color ? -DANGER_PENALTY : 250;
    case OBJ_XANADU:
        return 3500;
    case OBJ_SHRINE_FIRST_CIRCLE:
    case OBJ_SHRINE_SECOND_CIRCLE:
    case OBJ_SHRINE_THIRD_CIRCLE: {
        int32_t v = spell_value(h, (unsigned)shrine_level(type)) * 11 / 10;
        return v > 8500 ? 8500 : v;
    }
    case OBJ_ARENA:
    case OBJ_FORT:
    case OBJ_MERCENARY_CAMP:
    case OBJ_STANDING_STONES:
    case OBJ_TREE_OF_KNOWLEDGE:
    case OBJ_WITCH_DOCTORS_HUT:
    case OBJ_WITCHS_HUT:
        return 1250;
    case OBJ_OBSERVATION_TOWER:
        return general_value(c, hero, tile, type, dist, ignore) / 2;
    case OBJ_ARTESIAN_SPRING:
    case OBJ_MAGIC_WELL: {
        int32_t v = general_value(c, hero, tile, type, dist, ignore);
        return v == 1500 ? 2000 : v;
    }
    case OBJ_BUOY:
    case OBJ_TEMPLE: {
        int32_t v = general_value(c, hero, tile, type, dist, ignore);
        return v == 100 ? 200 : v;
    }
    case OBJ_PYRAMID:
        return 10000;
    case OBJ_HUT_OF_MAGI:
        return general_value(c, hero, tile, type, dist, ignore) / 2;
    default:
        break;
    }
    return general_value(c, hero, tile, type, dist, ignore);
}

/* getObjectValue */
static int32_t object_value(AiCtx *c, int hero, int32_t tile, unsigned type, uint32_t dist, int32_t ignore)
{
    switch (role_of(c, hero)) {
    case ROLE_FIGHTER:
    case ROLE_CHAMPION:
        return fighter_value(c, hero, tile, type, dist, ignore);
    default:
        return general_value(c, hero, tile, type, dist, ignore);
    }
}

/* getDistanceModifier * 100 */
static int32_t distance_mod100(unsigned type)
{
    if (!is_ingame_action(type))
        return 100;
    switch (type) {
    case OBJ_CASTLE: return 80;
    case OBJ_ALCHEMIST_LAB:
    case OBJ_ARTIFACT:
    case OBJ_HERO:
    case OBJ_MINE:
    case OBJ_SAWMILL: return 90;
    case OBJ_BARREL:
    case OBJ_CAMPFIRE:
    case OBJ_FLOTSAM:
    case OBJ_GENIE_LAMP:
    case OBJ_RESOURCE:
    case OBJ_SEA_CHEST:
    case OBJ_TREASURE_CHEST: return 95;
    case OBJ_BLACK_CAT:
    case OBJ_BUOY:
    case OBJ_FAERIE_RING:
    case OBJ_FOUNTAIN:
    case OBJ_IDOL:
    case OBJ_MERMAID:
    case OBJ_TEMPLE: return 110;
    default: return 100;
    }
}

/* scaleWithDistanceAndTime */
static int32_t scale_distance(const World *w, int32_t value, uint32_t dist, unsigned type)
{
    uint32_t d, day = w->day > 5000 ? 5000u : w->day;
    if (!dist)
        return value;
    if (dist > 4000000u)
        dist = 4000000u;
    d = dist * (uint32_t)distance_mod100(type) / 100u;
    d -= d / 10000u * day + d % 10000u * day / 10000u; /* * (1 - day * 0.0001) */
    return value - nlog10n(d);
}

/* The penalty for the danger from enemy heroes near tile (getPriorityTarget's
 * enemyThreatPenalties, SIMPLIFIED: the rough estimate only). */
static int32_t threat_penalty(AiCtx *c, int hero, int32_t tile)
{
    uint32_t hs = hero == c->cur_hero ? c->cur_hs : hero_strength(&c->w->heroes[hero]);
    int32_t pen = 0;
    int i;
    for (i = 0; i < c->nen; i++) {
        const AiEnemy *e = &c->en[i];
        uint32_t thr, d;
        if (e->hero < 0 || !gt_scaled(e->strength, 10, hs, AI_ADV_SMALL))
            continue;
        thr = e->mp + SLOWEST_PENALTY * 2;
        d = tile == e->tile ? 0 : (uint32_t)aipath_approx_dist(c->w, tile, e->tile) * FASTEST_PENALTY;
        if (tile != e->tile && d > thr)
            continue;
        pen += (int32_t)((uint32_t)DANGER_PENALTY / 50u * (2 * thr - d) / thr * 50u); /* FP: 50000 * (2 - d / thr) */
        if (pen > 0x3FFFFFFF)
            pen = 0x3FFFFFFF;
    }
    return pen;
}

/* ---------------------------------------------------------------- target selection */

static int is_tried(const AiCtx *c, int hero, int32_t tile)
{
    int i;
    for (i = 0; i < c->ntried[hero]; i++)
        if (c->tried[hero][i] == tile)
            return 1;
    return 0;
}

static void reset_caches(AiCtx *c, int hero)
{
    int i;
    c->cur_hero = hero;
    c->cur_hs = hero_strength(&c->w->heroes[hero]);
    if (++c->wvg == 0) {
        memset(c->wvgen, 0, (size_t)c->w->map.w * c->w->map.h * sizeof *c->wvgen);
        c->wvg = 1;
    }
    for (i = 0; i < c->nobj; i++)
        c->valid[i] = -1, c->vcache[i] = INT32_MIN;
}

static int obj_valid(AiCtx *c, int hero, int i)
{
    if (c->valid[i] < 0)
        c->valid[i] = (int8_t)(c->obj[i].type && !is_tried(c, hero, c->obj[i].tile) && valid_object(c, hero, c->obj[i].tile, c->obj[i].type));
    return c->valid[i];
}

static int32_t way_object(AiCtx *c, int hero, int32_t tile)
{
    int i = c->obj_at[tile] - 1;
    if (i < 0 || !c->obj[i].type || !obj_valid(c, hero, i))
        return 0;
    if (c->vcache[i] == INT32_MIN)
        c->vcache[i] = object_value(c, hero, tile, c->obj[i].type, 0, -200 * (int32_t)(c->w->map.w * c->w->map.h));
    return c->vcache[i] > 0 ? c->vcache[i] : 0;
}

/* getObjectsOnTheWay(target) summed: the valid objects with a positive value on the route to
 * target, target excluded. Memoised along the search tree, so all targets together cost one
 * walk over the tree instead of one per target. */
static int32_t way_value(AiCtx *c, int hero, int32_t target)
{
    int32_t stack[512], v = aipath_from(c->pf, target), acc = 0, start = c->pf->start;
    int n = 0;
    while (v >= 0 && v != start && c->wvgen[v] != c->wvg && n < 512) {
        stack[n++] = v;
        v = aipath_from(c->pf, v);
    }
    if (v >= 0 && v != start && c->wvgen[v] == c->wvg)
        acc = c->wv[v];
    while (n) {
        v = stack[--n];
        acc += way_object(c, hero, v);
        c->wv[v] = acc;
        c->wvgen[v] = c->wvg;
    }
    return acc;
}

/* getObjectValue lambda of getPriorityTarget: objects on the way, threats, distance. */
static int32_t finish_value(AiCtx *c, int hero, int32_t target, uint32_t dist, int32_t value, unsigned type, int dd)
{
    const Hero *h = &c->w->heroes[hero];
    uint32_t mp = h->move_points;
    if (!dd) /* a Dimension Door route has no objects on the way */
        value += way_value(c, hero, target);
    if (type == OBJ_CASTLE) {
        int k = castle_index_at(c->w, target);
        if (!(k >= 0 && c->w->castles[k].color == h->color && dist <= mp))
            value -= threat_penalty(c, hero, target);
    } else {
        value -= threat_penalty(c, hero, target);
    }
    if (dist > mp)
        dist = mp + (dist - mp) * 2;
    return scale_distance(c->w, value, dist, type);
}

static uint32_t hero_max_mp(const AiCtx *c, int hero) /* world_max_move_points with the turn's lighthouse counts */
{
    const World *w = c->w;
    const Hero *h = &w->heroes[hero];
    return herostats_max_move_points_ex(&h->st, (w->pass[tile_of(w, h)] & PF_WATER) != 0, h->color < 6 ? c->lighthouses[h->color] : 0);
}

/* ---------------------------------------------------------------- adventure spells */

/* HeroBase::HaveSpell: the spell book and the spell in it */
static int knows_spell(const Hero *h, unsigned sp) { return herostats_has_spell_book(&h->st) && has_spell(&h->st, sp); }

/* HeroBase::CanCastSpell */
static int can_cast(const AiCtx *c, int hero, unsigned sp)
{
    char why[4];
    return advspell_can_cast(c->w, c->hk->fog, hero, sp, why, (int)sizeof why);
}

/* The spell point reserve of a pathfinder configuration (setSpellPointsReserveRatio: 0.5, 0.25,
 * 0 with the advantages 1.8, 1.5, 1.3 / 0.8), in percent. */
static unsigned sp_reserve(unsigned adv) { return adv == AI_ADV_LARGE ? 50 : adv == AI_ADV_MEDIUM ? 25 : 0; }

/* hero.GetSpellPoints() >= spellPoints + GetMaxSpellPoints() * ratio */
static int sp_enough(const Hero *h, unsigned sp, unsigned reserve)
{
    return (uint32_t)h->st.spell_points * 100u >= (uint32_t)spell_cost(sp, &h->st) * 100u + herostats_max_spell_points(&h->st) * reserve;
}

/* AIWorldPathfinder::reEvaluateIfNeeded(hero): Summon Boat and the Town Gate / Town Portal
 * castles available to the search. */
static void search_spells(AiCtx *c, int hero, unsigned adv)
{
    World *w = c->w;
    const Hero *h = &w->heroes[hero];
    AiPath *p = c->pf;
    unsigned res = sp_reserve(adv);
    int gate = -1, k;
    p->summon = (uint8_t)(knows_spell(h, SPELL_SUMMONBOAT) && sp_enough(h, SPELL_SUMMONBOAT, res) && advspell_summonable_boat(w, hero) >= 0);
    p->ntown = 0;
    p->town_cost = advspell_move_cost(SPELL_TOWNGATE);
    if (!herostats_has_spell_book(&h->st))
        return;
    if (has_spell(&h->st, SPELL_TOWNGATE) && sp_enough(h, SPELL_TOWNGATE, res) && can_cast(c, hero, SPELL_TOWNGATE)) {
        gate = advspell_town_gate(w, hero);
        if (gate >= 0)
            p->town[p->ntown++] = world_index(w, w->castles[gate].x, w->castles[gate].y);
    }
    if (has_spell(&h->st, SPELL_TOWNPORTAL) && sp_enough(h, SPELL_TOWNPORTAL, res) && can_cast(c, hero, SPELL_TOWNPORTAL))
        for (k = 0; k < w->ncastles && p->ntown < 72; k++)
            if (k != gate && w->castles[k].color == h->color && castle_guest_hero(w, k) < 0)
                p->town[p->ntown++] = world_index(w, w->castles[k].x, w->castles[k].y);
}

/* Difficulty::GetDimensionDoorLimitForAI */
static unsigned dd_limit(const World *w)
{
    return w->difficulty == DIFF_EASY ? 1 : w->difficulty == DIFF_NORMAL ? 2 : w->difficulty == DIFF_HARD ? 3 : 0xFFFFu;
}

/* buildDimensionDoorPath(target) for the hero of the current search: the jumps, their number. */
static int dd_path(AiCtx *c, int hero, int32_t target, unsigned adv, int32_t *out, int max)
{
    const World *w = c->w;
    const Hero *h = &w->heroes[hero];
    unsigned lim = dd_limit(w), type, sp = h->st.spell_points, cost;
    if (!knows_spell(h, SPELL_DIMENSIONDOOR) || c->dd_uses[hero] >= lim)
        return 0;
    cost = spell_cost(SPELL_DIMENSIONDOOR, &h->st);
    type = w->types[target];
    if (type != OBJ_MAGIC_WELL && type != OBJ_ARTESIAN_SPRING) {
        /* the reserve, unless the target gives the spell points back */
        uint32_t keep = herostats_max_spell_points(&h->st) * sp_reserve(adv) / 100u;
        if (sp < keep)
            return 0;
        sp -= keep;
    }
    return aipath_dd_path(c->pf, w, target, sp, cost, lim - c->dd_uses[hero], h->move_points, advspell_move_cost(SPELL_DIMENSIONDOOR), out, max);
}

/* shouldUseDimensionDoor */
static int dd_better(uint32_t regular, uint32_t dd) { return dd && (!regular || dd < regular / 2); }

static void ensure_search(AiCtx *c, int hero, unsigned adv, uint32_t cap)
{
    const Hero *h;
    unsigned lh;
    if (c->pf_hero == hero && c->pf_version == c->version && c->pf_adv == adv && c->pf_cap == cap)
        return;
    h = &c->w->heroes[hero];
    lh = h->color < 6 ? c->lighthouses[h->color] : 0;
    search_spells(c, hero, adv);
    aipath_search_hero(c->pf, c->w, hero, adv, cap, herostats_max_move_points_ex(&h->st, 0, lh), herostats_max_move_points_ex(&h->st, 1, lh));
    c->pf_hero = hero;
    c->pf_version = c->version;
    c->pf_adv = (uint8_t)adv;
    c->pf_cap = cap;
}

/* getPriorityTarget */
/* The fog discovery value of getPriorityTarget before the distance. */
static int32_t fog_value(const AiCtx *c, int hero, int expansion)
{
    int32_t v = role_of(c, hero) == ROLE_SCOUT ? 0 : FOG_BASE_VALUE;
    uint32_t period = role_of(c, hero) == ROLE_SCOUT ? 30 : role_of(c, hero) == ROLE_HUNTER ? 90 : 60, day = c->w->day;
    if (expansion) {
        if (v < 0)
            v = day > period ? 0 : v / 2 * (int32_t)(period - day) / (int32_t)period;
        else
            v += (int32_t)(1000u * day / period > 1000u ? 1000u : 1000u * day / period);
    }
    return v;
}

/* getPriorityTarget. SIMPLIFIED search area (fheroes2 searches the whole map): what the hero can
 * walk in the rest of today and c->cap - 1 more days, the whole map only if nothing at all was
 * found within that. (Searching one
 * day first and widening only when something farther could still win was tried: it needed the
 * wider search in about 60 % of the evaluations and cost more than it saved.) */
static int32_t priority_target(AiCtx *c, int hero, unsigned adv, int32_t *out_value, uint32_t *out_cap)
{
    World *w = c->w;
    const Hero *h = &w->heroes[hero];
    int32_t lowest = -200 * (int32_t)(w->map.w * w->map.h), best = -1, maxp = lowest, here = tile_of(w, h);
    uint32_t caps[2];
    int pass, dd;
    caps[0] = h->move_points + (c->cap - 1) * hero_max_mp(c, hero); /* the rest of today + (cap - 1) days */
    caps[1] = 0;
    c->st.evaluations++;
    for (pass = 0; pass < 2; pass++) {
        uint32_t cap = caps[pass];
        int i;
        unsigned long before = c->pf->expanded;
        if (pass == 1 && c->idle[hero])
            break; /* the whole map had nothing for it earlier this turn */
        if (pass == 1)
            c->st.uncapped_searches++;
        ensure_search(c, hero, adv, cap);
        if (pass == 1)
            c->st.uncapped_tiles += c->pf->expanded - before;
        reset_caches(c, hero);
        best = -1, maxp = lowest;
        dd = knows_spell(h, SPELL_DIMENSIONDOOR) && c->dd_uses[hero] < dd_limit(w);
        for (i = 0; i < c->nobj; i++) {
            int32_t tile = c->obj[i].tile, v;
            uint32_t d;
            int use_dd = 0;
            if (!c->obj[i].type || tile == here)
                continue;
            d = aipath_cost(c->pf, tile);
            if (dd) { /* getDistanceToTile */
                int32_t jumps[16];
                uint32_t ddd = (uint32_t)dd_path(c, hero, tile, adv, jumps, 16) * advspell_move_cost(SPELL_DIMENSIONDOOR);
                if (dd_better(d, ddd))
                    d = ddd, use_dd = 1;
            }
            if (!d || !obj_valid(c, hero, i))
                continue;
            if (c->vcache[i] == INT32_MIN || use_dd || c->obj[i].type == OBJ_STABLES || c->obj[i].type == OBJ_OASIS ||
                c->obj[i].type == OBJ_WATERING_HOLE)
                c->vcache[i] = object_value(c, hero, tile, c->obj[i].type, d, lowest);
            v = finish_value(c, hero, tile, d, c->vcache[i], c->obj[i].type, use_dd);
            if (use_dd)
                c->vcache[i] = INT32_MIN; /* its value on foot is another */
            if (v > maxp)
                best = tile, maxp = v;
        }
        {
            int exp;
            int32_t ft = aipath_fog_tile(c->pf, w, fog_hero_scout_radius(&h->st), &exp);
            if (ft >= 0 && !is_tried(c, hero, ft)) {
                uint32_t d = aipath_cost(c->pf, ft);
                int use_dd = 0;
                int32_t v;
                if (dd) {
                    int32_t jumps[16];
                    uint32_t ddd = (uint32_t)dd_path(c, hero, ft, adv, jumps, 16) * advspell_move_cost(SPELL_DIMENSIONDOOR);
                    if (dd_better(d, ddd))
                        d = ddd, use_dd = 1;
                }
                v = finish_value(c, hero, ft, d, fog_value(c, hero, exp), OBJ_NONE, use_dd);
                if (best < 0 || v > maxp)
                    best = ft, maxp = v;
            }
        }
        *out_cap = cap;
        if (best >= 0)
            break;
        if (pass == 1)
            c->idle[hero] = 1;
    }
    *out_value = maxp;
    return best;
}

/* ---------------------------------------------------------------- roles */

/* setHeroRoles */
static void set_roles(AiCtx *c)
{
    World *w = c->w;
    int list[MAX_HEROES], n = 0, i, j;
    uint32_t str[MAX_HEROES];
    for (i = 0; i < w->nheroes; i++)
        if (w->heroes[i].color == c->color) {
            c->role[i] = ROLE_HUNTER;
            if (w->heroes[i].st.modes & HM_PATROL)
                c->role[i] = ROLE_FIGHTER;
            else
                list[n++] = i;
        }
    if (w->difficulty == DIFF_EASY || n <= 1)
        return;
    if (n > 3) {
        /* by stats: the best becomes the champion, the worst the courier (SIMPLIFIED: hunter),
         * then the next worst a scout */
        for (i = 0; i < n; i++)
            for (j = i + 1; j < n; j++)
                if (stats_value(&w->heroes[list[j]].st) > stats_value(&w->heroes[list[i]].st)) {
                    int t = list[i];
                    list[i] = list[j], list[j] = t;
                }
        c->role[list[0]] = ROLE_CHAMPION;
        memmove(list, list + 1, (size_t)(n - 1) * sizeof list[0]);
        n--;
        c->role[list[n - 1]] = ROLE_HUNTER; /* COURIER, SIMPLIFIED */
        n--;
        if (n > 2) {
            c->role[list[n - 1]] = ROLE_SCOUT;
            n--;
        }
    }
    for (i = 0; i < n; i++)
        str[i] = hero_strength(&w->heroes[list[i]]);
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++)
            if (str[j] > str[i]) {
                uint32_t t = str[i];
                int tl = list[i];
                str[i] = str[j], str[j] = t;
                list[i] = list[j], list[j] = tl;
            }
    for (i = 0; i < n; i++)
        c->role[list[i]] = gt_scaled(str[i], 1, str[n / 2], 3) ? ROLE_FIGHTER : ROLE_HUNTER;
}

/* ---------------------------------------------------------------- movement and visits */

static int hero_can_move(const AiCtx *c, int hero) /* Heroes::CanMove */
{
    const World *w = c->w;
    const Hero *h = &w->heroes[hero];
    int32_t t = tile_of(w, h);
    unsigned skill = herostats_skill_level(&h->st, SK_PATHFINDING);
    uint32_t pen = (w->pass[t] & PF_ROAD) ? GROUND_ROAD_PENALTY : ground_tile_penalty(&w->map, t, skill);
    return h->move_points >= pen;
}

/* The player's per-step cost (WorldPathfinder::getMovementPenalty with the "last move" rule). */
static uint32_t step_penalty(const World *w, const Hero *h, int32_t from, int32_t to, unsigned dir)
{
    unsigned skill = herostats_skill_level(&h->st, SK_PATHFINDING);
    uint32_t pen = ground_move_cost(&w->map, from, to, dir, skill);
    uint32_t straight = (w->pass[from] & PF_ROAD) ? GROUND_ROAD_PENALTY : ground_tile_penalty(&w->map, from, skill);
    if (h->move_points >= straight && h->move_points < pen)
        return h->move_points;
    return pen;
}

static void mark_tried(AiCtx *c, int hero, int32_t tile)
{
    if (c->ntried[hero] < TRIED_PER_TURN && !is_tried(c, hero, tile))
        c->tried[hero][c->ntried[hero]++] = tile;
}

/* Something changed around tile: refresh the pathfinder caches and the object list, and make
 * the heroes that could be affected re-plan. */
static int kof_dir(unsigned d)
{
    int k;
    for (k = 0; k < 8; k++)
        if (pass_dirs[k] == d)
            return k;
    return 0;
}

/* tile is on the cached route of hero (the start excluded). */
static int on_route(const AiCtx *c, int hero, int32_t tile)
{
    const Path *p = &c->cpath[hero];
    int32_t pos = c->cstart[hero];
    int s;
    for (s = 0; s < p->len; s++) {
        pos += c->pf->off[kof_dir(p->steps[s].dir)];
        if (pos == tile)
            return 1;
    }
    return 0;
}

/* Heroes within two days of tile re-plan (new objects in view, a battle...). */
static void dirty_near(AiCtx *c, int32_t tile)
{
    World *w = c->w;
    int i;
    for (i = 0; i < w->nheroes; i++)
        if (w->heroes[i].color == c->color && !c->dirty[i] && (uint32_t)aipath_approx_dist(w, tile, tile_of(w, &w->heroes[i])) <= c->reach[i])
            c->dirty[i] = 1;
}

/* Something changed on tile. SIMPLIFIED (fheroes2 re-evaluates every hero after every move): a
 * hero re-plans when the tile is its target or on its route - a change elsewhere can only make
 * other objects less valuable or less reachable, never more (new objects coming into view are
 * dirty_near()'s business). */
static void note_tile(AiCtx *c, int32_t tile)
{
    World *w = c->w;
    int i;
    obj_update(c, tile);
    c->version++;
    for (i = 0; i < w->nheroes; i++) {
        if (w->heroes[i].color != c->color || c->dirty[i])
            continue;
        if (c->ctarget[i] < 0) {
            /* Nothing to do anywhere (the whole map was searched): tile changes do not give it
             * work, new objects in view or battles do (dirty_near, battle()). */
            continue;
        } else if (c->ctarget[i] == tile || !c->cpath_ok[i] || on_route(c, i, tile)) {
            c->dirty[i] = 1;
        }
    }
}

static void touched(AiCtx *c, int32_t tile)
{
    aipath_refresh_tile(c->pf, c->w, tile);
    aipath_monster_changed(c->pf, tile);
    note_tile(c, tile);
}

/* Heroes::Scout / Maps::ClearFog for the AI colour, and AI::Planner::revealFog for what came into
 * view: new action objects join the object list, a new enemy army joins the threats, and the
 * moving hero re-plans (the path is truncated). */
static void reveal(AiCtx *c, int hero, int32_t tile, int radius)
{
    World *w = c->w;
    int x = tile % w->map.w, y = tile / w->map.w, xx, yy, n, nf = 0, i;
    int32_t fogged[512];
    uint8_t bit = FOG_BIT(c->color);
    if (!c->hk->fog)
        return;
    /* the action objects still in the fog there */
    for (yy = y - radius; yy <= y + radius; yy++) {
        if (yy < 0 || yy >= w->map.h)
            continue;
        for (xx = x - radius; xx <= x + radius; xx++) {
            int32_t t;
            if (xx < 0 || xx >= w->map.w)
                continue;
            t = yy * w->map.w + xx;
            if ((c->hk->fog->bits[t] & bit) && w->types[t] >= OBJ_ACTION_OBJECT_TYPE && nf < 512)
                fogged[nf++] = t;
        }
    }
    n = fog_clear_radius(c->hk->fog, x, y, radius, c->color);
    if (n <= 0)
        return;
    aipath_fog_changed(c->pf, x - radius, y - radius, x + radius, y + radius);
    c->version++; /* the fog is tested by the search itself: no step mask refresh */
    for (i = 0; i < nf; i++) {
        int32_t t = fogged[i];
        AiEnemy e;
        if (c->hk->fog->bits[t] & bit)
            continue; /* still fogged */
        obj_update(c, t);
        if (!c->obj_at[t])
            continue;
        dirty_near(c, t);
        /* SIMPLIFIED: fheroes2 stops the moving hero for any new object; here only for one it could
         * still reach today (the rest waits until the current leg is walked) */
        if (hero >= 0 && (uint32_t)aipath_approx_dist(w, t, tile) * FASTEST_PENALTY <= w->heroes[hero].move_points)
            c->moved_stop = 1;
        if (c->nen < MAX_ENEMIES && enemy_on_tile(c, t, &e))
            c->en[c->nen++] = e;
    }
}

static void hero_joined(AiCtx *c, int h);

static void apply_result(AiCtx *c, int hero, ActionResult *r)
{
    int i;
    if (c->hk->visit)
        c->hk->visit(c->w, hero, r->tile, r, c->hk->user);
    for (i = 0; i < r->nchanged; i++)
        touched(c, r->changed[i]);
    r->nchanged = 0;
    if (r->event == AE_PRISONER && r->event_arg >= 0 && r->event_arg < c->w->nheroes) { /* AIToJail */
        army_merge(&c->w->heroes[r->event_arg].st.army); /* OptimizeTroopsOrder */
        hero_joined(c, r->event_arg);
        logf_(c, "  %s is freed from the jail", c->w->heroes[r->event_arg].name);
    }
    if ((r->event == AE_BOARD_BOAT || r->event == AE_DISEMBARK || r->event == AE_TELEPORT) && hero >= 0) {
        /* AIToBoat / AIToCoast / AIToTeleports / AIToWhirlpools: the hero is on the new tile
         * (Move2Dest), Scout */
        const Hero *h = &c->w->heroes[hero];
        int32_t to = tile_of(c->w, h);
        if (r->event == AE_BOARD_BOAT)
            c->st.boarded++;
        else if (r->event == AE_DISEMBARK)
            c->st.disembarked++;
        aipath_hero_moved(c->pf, c->w, r->event_arg);
        aipath_hero_moved(c->pf, c->w, to);
        c->version++;
        note_tile(c, r->event_arg);
        reveal(c, hero, to, (int)fog_hero_scout_radius(&h->st));
    }
    if (r->event == AE_CLEAR_FOG)
        reveal(c, -1, r->event_arg, FOG_DIST_OBS_TOWER);
    if (r->event == AE_MAGI_EYES) { /* ActionToHutMagi */
        int32_t eyes[64];
        int n = advmap_eyes_of_magi(c->w, eyes, 64);
        for (i = 0; i < n; i++)
            reveal(c, -1, eyes[i], FOG_DIST_MAGI_EYES);
    }
    if (r->event == AE_MAGELLAN && c->hk->fog && fog_clear_water(c->hk->fog, &c->w->map, c->color) > 0) {
        /* SIMPLIFIED: revealFog's new objects join the lists on the next scan */
        aipath_fog_changed(c->pf, 0, 0, c->w->map.w - 1, c->w->map.h - 1);
        c->version++;
    }
}

/* AISelectSkillFromArena */
static int arena_skill(const Hero *h)
{
    int a = herostats_attack(&h->st), d = herostats_defense(&h->st), p = herostats_power(&h->st), k = herostats_knowledge(&h->st);
    switch (h->race) {
    case R_KNIGHT:
        if (d < 5) return PS_DEFENSE;
        if (a < 5) return PS_ATTACK;
        if (p < 3) return PS_POWER;
        break;
    case R_BARBARIAN:
        if (a < 5) return PS_ATTACK;
        if (d < 5) return PS_DEFENSE;
        if (p < 3) return PS_POWER;
        break;
    case R_SORCERESS:
    case R_WIZARD:
        if (p < 5) return PS_POWER;
        if (d < 3) return PS_DEFENSE;
        if (a < 3) return PS_ATTACK;
        break;
    default:
        if (p < 5) return PS_POWER;
        if (a < 3) return PS_ATTACK;
        if (d < 3) return PS_DEFENSE;
        break;
    }
    (void)k;
    /* the primary skill the hero has least of (attack, defense, power) */
    return a <= d && a <= p ? PS_ATTACK : d <= p ? PS_DEFENSE : PS_POWER;
}

/* The AI's answer to the question of r (ai_hero_action.cpp's choices). */
static int answer(AiCtx *c, int hero, const ActionResult *r)
{
    World *w = c->w;
    const Hero *h = &w->heroes[hero];
    unsigned type = r->q.msg.object, variant = r->q.msg.variant;
    switch (r->q.kind) {
    case AQ_GOLD_OR_EXP: { /* AIToTreasureChest */
        uint32_t exp = r->q.value_b, chance;
        int32_t gold = c->k->res[RS_GOLD];
        unsigned role = role_of(c, hero);
        if (role == ROLE_SCOUT || role == ROLE_COURIER)
            chance = gold > 10000 && exp >= 1500 ? 10 : 0;
        else if (role == ROLE_CHAMPION)
            chance = gold < 3000 ? (exp > 500 ? exp - 500 : 0) / 15 : 100;
        else if (gold < 3000)
            chance = role == ROLE_FIGHTER && exp >= 1500 ? 10 : 0;
        else
            chance = ((exp > 500 ? exp - 500 : 0) + (role == ROLE_FIGHTER ? 500 : 0)) / 15;
        return rnd_range(&w->seed, 1, 100) > chance ? 1 : 0;
    }
    case AQ_RECRUIT: {
        int32_t q = funds_quotient(c->k->res, r->q.cost);
        uint32_t n = q > 0 ? (uint32_t)q : 0;
        return (int)(n < r->q.max ? n : r->q.max);
    }
    case AQ_SKILL:
        return arena_skill(h);
    default:
        break;
    }
    switch (type) {
    case OBJ_MONSTER:
        return variant != 2; /* join (free or for money): yes; pursue fleeing monsters: no */
    case OBJ_ABANDONED_MINE:
    case OBJ_GRAVEYARD:
    case OBJ_SHIPWRECK:
    case OBJ_DERELICT_SHIP:
    case OBJ_PYRAMID:
        return valid_object(c, hero, r->tile, type); /* "just passing through: don't mess with it" */
    case OBJ_CITY_OF_DEAD:
    case OBJ_DRAGON_CITY:
    case OBJ_TROLL_BRIDGE:
        return variant == 2 ? valid_object(c, hero, r->tile, type) : 1;
    case OBJ_TREE_OF_KNOWLEDGE: {
        const TileMeta *t = tilestate_get(w, r->tile);
        int32_t f[RS_COUNT] = { 0 };
        if (t && t->m0 >= 1 && t->m0 <= RS_COUNT)
            f[t->m0 - 1] = (int32_t)t->m1;
        return kingdom_can_pay(c->k, f);
    }
    case OBJ_DAEMON_CAVE: /* AIToDaemonCave: in only if it is worth it, then always the servants */
        return variant == 0 ? valid_object(c, hero, r->tile, type) : 1;
    case OBJ_SPHINX: /* AI has no use for the Sphinx */
        return 0;
    default:
        return 1; /* artifacts (buy / fight), dwellings, genie lamps... */
    }
}

/* AIMeeting */
static void meeting(AiCtx *c, int a, int b)
{
    World *w = c->w;
    Hero *ha = &w->heroes[a], *hb = &w->heroes[b];
    int a_takes, i, j;
    Hero *taker, *giver;
    c->met[a][b] = c->met[b][a] = 1;
    if (role_of(c, a) != role_of(c, b))
        a_takes = role_of(c, a) > role_of(c, b);
    else
        a_takes = stats_value(&hb->st) < stats_value(&ha->st);
    taker = a_takes ? ha : hb;
    giver = a_takes ? hb : ha;
    join_strongest(&taker->st.army, &giver->st.army, 1);
    /* BagArtifacts::exchangeArtifacts, SIMPLIFIED: the taker gets every artifact it has room for */
    for (i = 0; i < HERO_ARTIFACTS; i++) {
        unsigned art = giver->st.artifacts[i];
        if (!artifact_is_valid(art) || art == ART_MAGIC_BOOK)
            continue;
        for (j = 0; j < HERO_ARTIFACTS; j++)
            if (taker->st.artifacts[j] == ART_UNKNOWN)
                break;
        if (j == HERO_ARTIFACTS)
            break;
        if (herostats_add_artifact(&taker->st, art))
            giver->st.artifacts[i] = ART_UNKNOWN;
    }
    c->dirty[a] = c->dirty[b] = 1;
    logf_(c, "  %s meets %s", ha->name, hb->name);
}

/* Battle of the visit: returns the attacker's index after it (-1 if it lost). */
static int battle(AiCtx *c, int hero, ActionResult *r)
{
    World *w = c->w;
    AiBattleOutcome o;
    ActBattle b = r->battle;
    int enemy = b.enemy_hero, i;
    memset(&o, 0, sizeof o);
    c->st.battles++;
    if (b.castle >= 0 || enemy >= 0)
        for (i = 0; i < w->nheroes; i++)
            c->dirty[i] = 1; /* castles, threats and tasks change */
    if (c->hk->battle)
        c->hk->battle(w, hero, &b, &o, c->hk->user);
    else
        ai_battle_standin(w, hero, &b, &o, NULL);
    logf_(c, "  battle at (%d,%d): %s", (int)(b.tile % w->map.w), (int)(b.tile / w->map.w), o.won ? "won" : "lost");
    /* the armies, experience and spell points */
    w->heroes[hero].st.army = o.attacker;
    if (o.won) {
        c->st.battles_won++;
        world_hero_add_experience(w, hero, o.attacker_exp);
        if (b.castle >= 0)
            army_clear(&w->castles[b.castle].army); /* SIMPLIFIED: a guest hero's garrison falls with him */
    } else if (enemy >= 0) {
        w->heroes[enemy].st.army = o.defender;
        world_hero_add_experience(w, enemy, o.defender_exp); /* the human's: the level-up dialog */
    } else if (b.castle >= 0) {
        w->castles[b.castle].army = o.defender;
    }
    if (o.sp_valid) {
        w->heroes[hero].st.spell_points = o.attacker_sp;
        if (enemy >= 0)
            w->heroes[enemy].st.spell_points = o.defender_sp;
    }
    if (o.attacker_gold) { /* surrender */
        uint8_t other = enemy >= 0 ? w->heroes[enemy].color : b.castle >= 0 ? w->castles[b.castle].color : (uint8_t)C_NONE;
        c->k->res[RS_GOLD] += o.attacker_gold;
        if (other < 6)
            w->kingdoms[other].res[RS_GOLD] -= o.attacker_gold;
    }
    /* the winning hero takes the loser's artifacts, unless the loser fled (Battle::Loader) */
    if (enemy >= 0) {
        if (o.won && !o.defender_fled)
            fight_transfer_artifacts(&w->heroes[hero].st, &w->heroes[enemy].st);
        else if (!o.won && !o.attacker_fled)
            fight_transfer_artifacts(&w->heroes[enemy].st, &w->heroes[hero].st);
    }
    /* the object's side of it, while both heroes are still on the map */
    action_battle_done(w, r, o.won, &o.defender);
    if (!o.won || o.attacker_gone) {
        if (!o.attacker_fled)
            campaign_hero_defeated(w, hero); /* setEnemyDefeatedAward */
        remove_hero(c, hero);
        return -1;
    }
    if (enemy >= 0 && (o.won || o.defender_gone)) {
        int32_t et = tile_of(w, &w->heroes[enemy]);
        if (!o.defender_fled)
            campaign_hero_defeated(w, enemy);
        remove_hero(c, enemy);
        touched(c, et);
    }
    if (b.castle >= 0) {
        int32_t ct = world_index(w, w->castles[b.castle].x, w->castles[b.castle].y);
        reveal(c, hero, ct, FOG_DIST_CASTLE); /* castle->Scout() */
        task_remove_attack(c, ct);
    }
    return hero;
}

static void action_complete(AiCtx *c, int hero, int32_t tile);
static void cast_guardian(AiCtx *c, int hero);

/* Heroes::Action with the AI's choices; returns the hero's index after it (-1: gone). */
static int visit(AiCtx *c, int hero, int32_t tile)
{
    static ActionResult r; /* 3.4 KB: not on the stack */
    World *w = c->w;
    unsigned type = w->types[tile];
    int guard = 0;
    uint8_t owner;
    if (tile == tile_of(w, &w->heroes[hero]))
        type = w->heroes[hero].under;
    owner = obj_is_capture(type) ? action_owner(w, tile) : (uint8_t)C_NONE;
    mark_tried(c, hero, tile);
    if (type == OBJ_WHIRLPOOL)
        arrange_for_whirlpool(&w->heroes[hero].st.army);
    if (!action_visit(w, hero, tile, &r)) {
        action_complete(c, hero, tile);
        return hero;
    }
    c->st.visits++;
    logf_(c, "  %s visits %s at (%d,%d)", w->heroes[hero].name, action_object_name(type), (int)(tile % w->map.w), (int)(tile / w->map.w));
    for (;;) {
        apply_result(c, hero, &r);
        if (r.hero_lost) { /* the Daemon Cave: no gold to buy his life back */
            remove_hero(c, hero);
            return -1;
        }
        if (r.event == AE_MEET_HERO && r.event_arg >= 0 && r.event_arg < w->nheroes)
            meeting(c, hero, r.event_arg);
        r.event = AE_NONE;
        if (++guard > 16)
            break;
        if (r.q.kind != AQ_NONE) {
            if (!action_answer(w, &r, answer(c, hero, &r)))
                break;
            continue;
        }
        if (r.battle.active) {
            hero = battle(c, hero, &r);
            if (hero < 0) {
                apply_result(c, -1, &r);
                return -1;
            }
            continue;
        }
        break;
    }
    apply_result(c, hero, &r);
    /* Scouting learned (Witch's Hut, a level-up), a Telescope found: Heroes::Scout */
    reveal(c, hero, tile_of(w, &w->heroes[hero]), (int)fog_hero_scout_radius(&w->heroes[hero].st));
    if (owner != c->color && tile == tile_of(w, &w->heroes[hero]) && w->heroes[hero].under == OBJ_MINE && action_owner(w, tile) == c->color)
        cast_guardian(c, hero); /* AIToCaptureObject / AIToAbandonedMine */
    action_complete(c, hero, tile);
    return hero;
}

/* HeroesActionComplete (and updatePriorityTargets for castles). */
static void action_complete(AiCtx *c, int hero, int32_t tile)
{
    World *w = c->w;
    Hero *h = &w->heroes[hero];
    int k = hero_castle(w, hero);
    AiTask *t;
    if (k >= 0 && w->castles[k].color == c->color) {
        reinforce_castle(c, k);
        {
            int s = army_slowest(&h->st.army), i;
            unsigned slow = army_slowest_speed(&h->st.army), fast = 0;
            for (i = 0; i < ARMY_SLOTS; i++)
                if (troop_is_valid(&h->st.army.t[i]) && monster_info(h->st.army.t[i].monster)->speed > fast)
                    fast = monster_info(h->st.army.t[i].monster)->speed;
            if (s >= 0 && (fast - slow) * 100u >= h->move_points) {
                Army ab = h->st.army, gb = w->castles[k].army;
                transfer_slowest(c, hero, k);
                if ((army_slowest_speed(&h->st.army) - slow) * 100u >= h->move_points) {
                    c->sleeper[hero] = 1;
                    logf_(c, "  %s waits in %s for a movement boost", h->name, w->castles[k].name);
                } else {
                    h->st.army = ab;
                    w->castles[k].army = gb;
                }
            }
        }
        t = task_find(c, tile_of(w, h));
        if (t && (t->type == TASK_DEFEND || t->type == TASK_REINFORCE)) {
            c->sleeper[hero] = 1;
            task_remove(c, t->tile);
            logf_(c, "  %s stays in %s", h->name, w->castles[k].name);
        }
    } else {
        army_merge(&h->st.army);
    }
    c->cur_hero = -1; /* armies may have changed */
    if (tile >= 0) {
        t = task_find(c, tile);
        if (t && t->type == TASK_ATTACK) {
            unsigned ty = w->types[tile];
            AiEnemy e;
            if (!(ty == OBJ_HERO || ty == OBJ_CASTLE) || !enemy_on_tile(c, tile, &e))
                task_remove_attack(c, tile);
        }
        obj_update(c, tile);
    }
    c->dirty[hero] = 1;
}

/* ---------------------------------------------------------------- casting */

/* A spell moved hero from tile from (Move2Dest + Scout): the caches, the fog, the screen. */
static void spell_moved(AiCtx *c, int hero, int32_t from, ActionResult *r)
{
    World *w = c->w;
    Hero *h = &w->heroes[hero];
    int32_t to = tile_of(w, h);
    r->tile = to;
    aipath_hero_moved(c->pf, w, from);
    aipath_hero_moved(c->pf, w, to);
    c->version++;
    apply_result(c, hero, r);
    reveal(c, hero, to, (int)fog_hero_scout_radius(&h->st));
    note_tile(c, from);
    note_tile(c, to);
    c->cpath_ok[hero] = 0;
    c->dirty[hero] = 1;
}

/* AI::HeroesCastDimensionDoor */
static int cast_dimension_door(AiCtx *c, int hero, int32_t tile)
{
    static ActionResult r;
    World *w = c->w;
    int32_t from = tile_of(w, &w->heroes[hero]);
    if (!can_cast(c, hero, SPELL_DIMENSIONDOOR) || !advspell_cast(w, hero, SPELL_DIMENSIONDOOR, tile, &r))
        return 0;
    c->dd_uses[hero]++;
    c->st.spells[AI_SP_DIMENSIONDOOR]++;
    logf_(c, "  %s casts Dimension Door to (%d,%d)", w->heroes[hero].name, (int)(tile % w->map.w), (int)(tile / w->map.w));
    spell_moved(c, hero, from, &r); /* ActionNewPosition( false ): no monsters attack */
    return 1;
}

/* AITownPortal: Town Gate if the castle is the nearest one, else Town Portal. */
static int cast_town_spell(AiCtx *c, int hero, int32_t tile)
{
    static ActionResult r;
    World *w = c->w;
    int k = castle_index_at(w, tile), gate;
    int32_t from = tile_of(w, &w->heroes[hero]);
    if (k < 0)
        return 0;
    gate = advspell_town_gate(w, hero);
    if (gate == k && can_cast(c, hero, SPELL_TOWNGATE)) {
        if (!advspell_cast(w, hero, SPELL_TOWNGATE, -1, &r))
            return 0;
        c->st.spells[AI_SP_TOWNGATE]++;
    } else {
        if (!can_cast(c, hero, SPELL_TOWNPORTAL) || !advspell_cast(w, hero, SPELL_TOWNPORTAL, k, &r))
            return 0;
        c->st.spells[AI_SP_TOWNPORTAL]++;
    }
    logf_(c, "  %s casts %s to %s", w->heroes[hero].name, gate == k ? "Town Gate" : "Town Portal", w->castles[k].name);
    spell_moved(c, hero, from, &r);
    return 1;
}

/* AI::HeroesCastSummonBoat to tile dst next to the hero. */
static int cast_summon_boat(AiCtx *c, int hero, int32_t dst)
{
    static ActionResult r;
    World *w = c->w;
    if (!can_cast(c, hero, SPELL_SUMMONBOAT) || !advspell_summon_boat_to(w, hero, dst, &r))
        return 0;
    c->st.spells[AI_SP_SUMMONBOAT]++;
    c->version++;
    logf_(c, "  %s summons a boat to (%d,%d)", w->heroes[hero].name, (int)(dst % w->map.w), (int)(dst / w->map.w));
    apply_result(c, hero, &r); /* both tiles: touched() */
    return 1;
}

/* castGuardianSpellOnCapturedObject */
static void cast_guardian(AiCtx *c, int hero)
{
    static ActionResult r;
    World *w = c->w;
    Hero *h = &w->heroes[hero];
    unsigned sp[4] = { SPELL_SETAGUARDIAN, SPELL_SETEGUARDIAN, SPELL_SETFGUARDIAN, SPELL_SETWGUARDIAN }, mult;
    int i;
    if (!herostats_has_spell_book(&h->st) || h->under != OBJ_MINE)
        return;
    for (i = 3; i > 0; i--) { /* Rand::Shuffle */
        int j = (int)rnd_range(&w->seed, 0, (uint32_t)i);
        unsigned t = sp[i];
        sp[i] = sp[j], sp[j] = t;
    }
    /* Difficulty::getGuardianSpellMultiplier, adjusted by the role: scouts, couriers and hunters
     * min( 1, m / 5 | 3 | 2 ) = 1 for every difficulty */
    mult = w->difficulty == DIFF_EASY ? 16 : w->difficulty == DIFF_NORMAL ? 14 : w->difficulty == DIFF_HARD ? 12 : w->difficulty == DIFF_EXPERT ? 10 : 8;
    if (role_of(c, hero) == ROLE_SCOUT || role_of(c, hero) == ROLE_COURIER || role_of(c, hero) == ROLE_HUNTER)
        mult = 1;
    for (i = 0; i < 4; i++)
        if (can_cast(c, hero, sp[i]) && h->st.spell_points > mult * spell_cost(sp[i], &h->st)) {
            if (advspell_cast(w, hero, sp[i], -1, &r)) {
                c->st.spells[AI_SP_GUARDIAN]++;
                logf_(c, "  %s casts %s on the mine", h->name, spell_info(sp[i])->name);
                apply_result(c, hero, &r);
                return;
            }
        }
}

/* The start of the turn (AI::Planner::KingdomTurn): the best hero for View All casts it (one
 * with Mysticism preferred, the last such); the objects in the fog then count. */
static void cast_view_all(AiCtx *c)
{
    static ActionResult r;
    World *w = c->w;
    int i, best = -1;
    for (i = 0; i < w->nheroes; i++) {
        const Hero *h = &w->heroes[i];
        if (h->gone || h->color != c->color || !can_cast(c, i, SPELL_VIEWALL))
            continue;
        if (best < 0 || herostats_skill_level(&h->st, SK_MYSTICISM) != SKL_NONE)
            best = i;
    }
    if (best < 0 || !advspell_cast(w, best, SPELL_VIEWALL, -1, &r))
        return;
    c->view_all = 1;
    c->st.spells[AI_SP_VIEWALL]++;
    logf_(c, "  %s casts View All", w->heroes[best].name);
}

/* Walk the hero towards target (HeroesMove / Heroes::Move with the AI path). Returns the
 * hero's index after it, -1 if it is gone. */
static int move_hero(AiCtx *c, int hero, int32_t target, unsigned adv, uint32_t cap)
{
    World *w = c->w;
    Path p;
    int s, n;
    int32_t start = tile_of(w, &w->heroes[hero]);
    if (c->cpath_ok[hero] && c->cstart[hero] == start && c->cpath[hero].dest == target && !c->dirty[hero]) {
        /* the route of the evaluation, cut at the first object on it (buildPath(target, true)) */
        int32_t pos = start;
        int water = (w->pass[start] & PF_WATER) != 0;
        p = c->cpath[hero];
        for (n = 0; n < p.len; n++) {
            pos += c->pf->off[kof_dir(p.steps[n].dir)];
            if (!aipath_player_walk_through(w, pos, water)) {
                n++;
                break;
            }
        }
        p.len = (int16_t)n;
        p.dest = pos;
    } else {
        if (!(c->pf_hero == hero && c->pf_version == c->version && c->pf_adv == adv && c->pf_cap == cap))
            c->st.move_searches++;
        ensure_search(c, hero, adv, cap);
        n = aipath_build(c->pf, w, target, 1, &p);
        if (n <= 0) {
            /* path.isValidForTeleportation: Town Gate / Town Portal to a castle first */
            int32_t first = aipath_first_step(c->pf, target);
            if (first >= 0 && (abs(first % w->map.w - start % w->map.w) > 1 || abs(first / w->map.w - start / w->map.w) > 1)) {
                c->cpath_ok[hero] = 0;
                if (cast_town_spell(c, hero, first))
                    return hero; /* the end of this movement: the AI plans again */
            }
        }
    }
    c->cpath_ok[hero] = 0;
    if (n <= 0) {
        mark_tried(c, hero, target);
        c->done[hero] = 1;
        return hero;
    }
    logf_(c, " %s (%d,%d) -> (%d,%d) %s, %d steps, %lu mp", w->heroes[hero].name, w->heroes[hero].x, w->heroes[hero].y, (int)(p.dest % w->map.w),
          (int)(p.dest / w->map.w), action_object_name(w->types[p.dest] == OBJ_HERO && p.dest == target ? OBJ_HERO : w->types[p.dest]), n,
          (unsigned long)w->heroes[hero].move_points);
    c->moved_stop = 0;
    for (s = 0; s < n; s++) {
        Hero *h = &w->heroes[hero];
        int32_t from = tile_of(w, h), to;
        unsigned dir = p.steps[s].dir;
        uint32_t pen;
        int32_t mons[9];
        int nm, summon;
        to = dir_neighbour(&w->map, from, dir);
        if (to < 0 || (c->hk->fog && fog_is(c->hk->fog, to, c->color)))
            break; /* the route no longer works: re-plan */
        aipath_ensure(c->pf, w, from);
        summon = !(c->pf->mask[from] & (1u << kof_dir(dir)));
        if (summon && !(c->pf->smask[from] & (1u << kof_dir(dir))))
            break;
        if (s < n - 1 && !aipath_player_walk_through(w, to, (w->pass[from] & PF_WATER) != 0))
            break; /* something is in the way now */
        pen = step_penalty(w, h, from, to, dir);
        if (h->move_points < pen) {
            c->done[hero] = 1; /* the rest of the route is for another day */
            break;
        }
        if (summon) {
            /* HeroesBeginMovement / HeroesActionNewPosition: the next step goes onto water a boat
             * can be summoned to */
            if (!cast_summon_boat(c, hero, to)) {
                c->done[hero] = 1;
                break;
            }
            if (!(c->pf->mask[from] & (1u << kof_dir(dir))))
                break;
        }
        if (action_stay_in_front(w, hero, to)) {
            int was_water = (w->pass[from] & PF_WATER) != 0;
            h->move_points -= pen;
            h->dir = (uint8_t)dir;
            c->version++;
            hero = visit(c, hero, to);
            if (hero >= 0 && was_water && tile_of(w, &w->heroes[hero]) == to && !hero_on_boat(w, &w->heroes[hero])) {
                /* AIToCoast: ActionNewPosition( true ) */
                nm = aipath_protecting_monsters(w, to, 0, mons);
                if (nm)
                    hero = visit(c, hero, mons[0]);
            }
            break;
        }
        /* step */
        w->types[from] = h->under;
        w->hero_at[from] = 0;
        h->under = w->types[to];
        w->types[to] = OBJ_HERO;
        w->hero_at[to] = (int16_t)(hero + 1);
        h->x = (int16_t)(to % w->map.w);
        h->y = (int16_t)(to / w->map.w);
        h->dir = (uint8_t)dir;
        h->move_points -= pen;
        c->st.steps++;
        aipath_hero_moved(c->pf, w, from);
        aipath_hero_moved(c->pf, w, to);
        c->version++;
        if (c->hk->hero_step)
            c->hk->hero_step(w, hero, from, to, c->hk->user);
        reveal(c, hero, to, (int)fog_hero_scout_radius(&h->st));
        /* ActionNewPosition: monsters guarding the new tile attack */
        nm = aipath_protecting_monsters(w, to, 0, mons);
        if (nm) {
            int m = 0, i;
            for (i = 0; i < nm; i++)
                if (mons[i] == p.dest)
                    m = i;
            hero = visit(c, hero, mons[m]);
            break;
        }
        if (s == n - 1) {
            hero = visit(c, hero, to);
            break;
        }
        if (h->under == OBJ_EVENT) { /* Heroes::Move runs Action on every step (AIToEvent: on it goes) */
            hero = visit(c, hero, to);
            if (hero < 0)
                break;
        }
        if (c->moved_stop)
            break; /* something new came into view: re-plan */
    }
    note_tile(c, start);
    if (hero >= 0)
        note_tile(c, tile_of(w, &w->heroes[hero]));
    return hero;
}

/* isHeroPossiblyBlockingWay (without the Stone Liths cases) */
static int blocking_way(const World *w, int hero)
{
    const Hero *h = &w->heroes[hero];
    int32_t t = tile_of(w, h);
#define R(d) pass_can_move_ex(&w->map, w->pass, w->types, t, (d), h->color)
    int l = R(D_LEFT), r = R(D_RIGHT), tp = R(D_TOP), b = R(D_BOTTOM), tl = R(D_TOP_LEFT), tr = R(D_TOP_RIGHT), bl = R(D_BOTTOM_LEFT), br = R(D_BOTTOM_RIGHT);
#undef R
    if (tp && b && !l && !r) return 1;
    if (l && r && !tp && !b) return 1;
    if (l && (tp || r) && !tl && !b) return 1;
    if (r && (tp || l) && !tr && !b) return 1;
    if (l && (b || r) && !tp && !bl) return 1;
    if (r && (b || l) && !tp && !br) return 1;
    if (l && (tp || b || r) && !tl && !bl) return 1;
    if (tp && (b || r || l) && !tl && !tr) return 1;
    if (r && (tp || b || l) && !tr && !br) return 1;
    if (b && (tp || l || r) && !bl && !br) return 1;
    if (tp && (r || b) && !tr && !l) return 1;
    if (b && (r || tp) && !br && !l) return 1;
    if (tp && (l || b) && !tl && !r) return 1;
    if (b && (l || tp) && !bl && !r) return 1;
    return 0;
}

/* getNearestTileToMove */
static int32_t nearest_tile(AiCtx *c, int hero)
{
    World *w = c->w;
    int32_t start = tile_of(w, &w->heroes[hero]);
    int order[8], k;
    for (k = 0; k < 8; k++)
        order[k] = k;
    for (k = 7; k > 0; k--) {
        int j = (int)rnd_range(&w->seed, 0, (uint32_t)k), t = order[k];
        order[k] = order[j], order[j] = t;
    }
    ensure_search(c, hero, AI_ADV_SMALL, 0);
    for (k = 0; k < 8; k++) {
        int32_t to = dir_neighbour(&w->map, start, pass_dirs[order[k]]);
        if (to < 0 || is_ingame_action(w->types[to]))
            continue;
        if (aipath_cost(c->pf, to) > 0 && aipath_from(c->pf, to) == start)
            return to;
    }
    return -1;
}

static int may_move(const AiCtx *c, int hero)
{
    const Hero *h = &c->w->heroes[hero];
    if (h->color != c->color || c->sleeper[hero] || c->done[hero])
        return 0;
    if ((h->st.modes & HM_PATROL) && !h->st.patrol_radius)
        return 0;
    return hero_can_move(c, hero);
}

/* HeroesTurn; returns 1 if every hero used up its movement (moreTasksAvailable). */
/* StatusPanel::drawAITurnProgress: the value shown never goes back (fheroes2 takes the
 * maximum where it could); the hook also gets the repeated calls. */
static void progress(AiCtx *c, unsigned v)
{
    if (v > c->progress)
        c->progress = v > 9 ? 9 : v;
    if (c->hk->progress)
        c->hk->progress(c->progress, c->hk->user);
}

/* HeroesTurn's progress: from start towards end as heroes finish (add: 3 after a choice, 1
 * after the move, of 4 per hero, as fheroes2 rounds it). */
static void heroes_progress(AiCtx *c, unsigned start, unsigned end, int total, int left, int add)
{
    if (total > 0)
        progress(c, (unsigned)((4 * (end - start) * (unsigned)(total - left) + (unsigned)(add * total)) / (unsigned)(4 * total)) + start);
}

static int heroes_turn(AiCtx *c)
{
    World *w = c->w;
    static const uint8_t common[3] = { AI_ADV_LARGE, AI_ADV_MEDIUM, AI_ADV_SMALL }, emergency[1] = { AI_ADV_DESPERATE };
    int iter, limit = 40 * KINGDOM_MAX_HEROES, total = 0, i;
    /* the progress this round may reach (AI::Planner::KingdomTurn) */
    unsigned start = c->progress, end;
    for (i = 0; i < w->nheroes; i++)
        if (may_move(c, i))
            total++;
    end = start == 1 ? (unsigned)(total * 2 + 1 < 8 ? total * 2 + 1 : 8) : (start + 2 < 9 ? start + 2 : 9);
    if (end < start)
        end = start;
    for (iter = 0; iter < limit; iter++) {
        int best = -1, cfg, ncfg, any = 0;
        int32_t best_t = -1, maxp = 0;
        unsigned best_adv = AI_ADV_SMALL;
        const uint8_t *cfgs = is_losing(c) ? emergency : common;
        ncfg = is_losing(c) ? 1 : 3;
        for (i = 0; i < w->nheroes; i++)
            if (may_move(c, i))
                any++;
        if (!any)
            return 1;
        for (cfg = 0; cfg < ncfg && best_t < 0; cfg++) {
            maxp = 0;
            for (i = 0; i < w->nheroes; i++) {
                int32_t v;
                if (!may_move(c, i))
                    continue;
                if (c->dirty[i] || c->cadv[i] != cfgs[cfg]) {
                    progress(c, c->progress); /* the search takes time: the hourglass runs on */
                    c->ctarget[i] = priority_target(c, i, cfgs[cfg], &v, &c->ccap[i]);
                    c->cvalue[i] = v;
                    c->cpath_ok[i] = c->ctarget[i] >= 0 && aipath_build(c->pf, w, c->ctarget[i], 0, &c->cpath[i]) > 0;
                    c->cstart[i] = tile_of(w, &w->heroes[i]);
                    c->cadv[i] = cfgs[cfg];
                    c->dirty[i] = 0;
                }
                if (c->ctarget[i] >= 0 && (c->cvalue[i] > maxp || best_t < 0)) {
                    maxp = c->cvalue[i];
                    best_t = c->ctarget[i];
                    best = i;
                    best_adv = cfgs[cfg];
                }
            }
        }
        if (best_t < 0) {
            /* maybe a hero blocks the way: move one aside (SIMPLIFIED: once per turn and hero,
             * fheroes2 may shuffle it back and forth until its points are gone) */
            for (i = 0; i < w->nheroes && best_t < 0; i++) {
                if (!may_move(c, i) || hero_castle(w, i) >= 0 || !blocking_way(w, i))
                    continue;
                best_t = nearest_tile(c, i);
                if (best_t >= 0)
                    best = i, best_adv = AI_ADV_SMALL;
            }
            if (best_t < 0)
                return 0; /* nothing to do */
            logf_(c, " %s steps aside", w->heroes[best].name);
            c->done[best] = 1;
            c->ctarget[best] = best_t;
            move_hero(c, best, best_t, best_adv, 0);
            continue;
        }
        logf_(c, " pick %s -> (%d,%d) value %ld", w->heroes[best].name, (int)(best_t % w->map.w), (int)(best_t / w->map.w), (long)c->cvalue[best]);
        heroes_progress(c, start, end, total, any, 3);
        {
            uint32_t cap = c->ctarget[best] == best_t ? c->ccap[best] : 0;
            int h = best, walk = 1;
            if (knows_spell(&w->heroes[best], SPELL_DIMENSIONDOOR) && c->dd_uses[best] < dd_limit(w)) {
                /* Dimension Door towards the target while it is much shorter than walking */
                int32_t jumps[16];
                int nj, j = 0;
                uint32_t regular, ddd;
                ensure_search(c, best, best_adv, cap);
                nj = dd_path(c, best, best_t, best_adv, jumps, 16);
                regular = aipath_cost(c->pf, best_t);
                ddd = (uint32_t)nj * advspell_move_cost(SPELL_DIMENSIONDOOR);
                if (dd_better(regular, ddd)) {
                    while (j < nj && dd_better(regular, ddd)) {
                        if (!cast_dimension_door(c, best, jumps[j]))
                            break;
                        ddd -= advspell_move_cost(SPELL_DIMENSIONDOOR);
                        j++;
                        ensure_search(c, best, best_adv, cap);
                        regular = aipath_cost(c->pf, best_t);
                    }
                    walk = ddd > 0; /* the rest of the way on foot */
                    if (!j)
                        walk = 1;
                }
            }
            if (walk)
                h = move_hero(c, best, best_t, best_adv, cap);
            if (h >= 0) {
                c->dirty[h] = 1;
                if (!hero_can_move(c, h))
                    c->done[h] = 1;
            }
        }
        /* checkGameOver after the hero's action (ai_hero_action.cpp) */
        if (c->hk->stop && c->hk->stop(w, c->hk->user)) {
            c->stopped = 1;
            return 0;
        }
        for (i = 0, any = 0; i < w->nheroes; i++)
            if (may_move(c, i))
                any++;
        heroes_progress(c, start, end, total, any, 1);
    }
    return 1;
}

/* ---------------------------------------------------------------- hiring heroes */

static int32_t recruit_value(const World *w, unsigned id) /* Heroes::getRecruitValue */
{
    HeroStats s;
    uint32_t seed = 12345u + id;
    herostats_new(&s, id, &seed);
    return (int32_t)(army_strength(&s.army) / 10) + (bag_value10(w, &s, 0) + (int32_t)stats_value(&s) * 10) * 10;
}

/* recruitHero */
/* A new hero of the kingdom on the map (hired, freed from a jail): a hunter for now, its Scout. */
static void hero_joined(AiCtx *c, int h)
{
    World *w = c->w;
    int id;
    c->role[h] = ROLE_HUNTER;
    c->sleeper[h] = c->done[h] = 0;
    c->dirty[h] = 1;
    c->ntried[h] = 0;
    c->reach[h] = 2 * world_max_move_points(w, &w->heroes[h]) / 100 + 2;
    memset(c->met[h], 0, sizeof c->met[h]);
    for (id = 0; id < MAX_HEROES; id++)
        c->met[id][h] = 0;
    if (c->hk->hero_added)
        c->hk->hero_added(w, h, c->hk->user);
    aipath_hero_moved(c->pf, w, tile_of(w, &w->heroes[h]));
    c->version++;
    reveal(c, h, tile_of(w, &w->heroes[h]), (int)fog_hero_scout_radius(&w->heroes[h].st));
}

static int recruit_hero(AiCtx *c, int k, int buy_army)
{
    World *w = c->w;
    int id1 = heropool_pick(w->taken, w->castles[k].race, &w->seed), id2, id, h;
    if (id1 >= 0)
        w->taken[id1] |= HP_TAKEN;
    id2 = heropool_pick(w->taken, R_NONE, &w->seed);
    if (id1 >= 0)
        w->taken[id1] &= (uint8_t)~HP_TAKEN;
    id = id1;
    if (id2 >= 0 && (id1 < 0 || recruit_value(w, (unsigned)id2) > recruit_value(w, (unsigned)id1)))
        id = id2;
    if (id < 0)
        return 0;
    h = ai_hire_hero(w, k, (unsigned)id);
    if (h < 0)
        return 0;
    c->st.hired++;
    logf_(c, "  %s hires %s", w->castles[k].name, w->heroes[h].name);
    hero_joined(c, h);
    if (buy_army)
        reinforce_castle(c, k);
    else
        army_merge(&w->heroes[h].st.army);
    return 1;
}

/* purchaseNewHeroes */
static int purchase_heroes(AiCtx *c, int available, int more_tasks)
{
    World *w = c->w;
    int ncs = count_castles(w, c->color), early = w->day < 5 && ncs == 1, limit, k, best = -1;
    uint32_t best_army = 0;
    limit = early ? 2 : w->map.w / 36 + 2;
    if (limit < ncs)
        limit = ncs;
    if (limit > KINGDOM_MAX_HEROES)
        limit = KINGDOM_MAX_HEROES;
    if (available >= limit)
        return 0;
    for (k = 0; k < w->ncastles; k++) {
        const Castle *cs = &w->castles[k];
        int near;
        uint32_t v;
        if (cs->color != c->color || !castle_is_castle(cs))
            continue;
        if (castle_guest(w, cs) >= 0 || (available > 0 && c->danger[k]))
            continue;
        near = heroes_near(c, world_index(w, cs->x, cs->y));
        if (near > 1 || (near > 0 && !more_tasks))
            continue;
        v = castle_recruit_value(c, cs);
        if (best < 0 || v > best_army)
            best = k, best_army = v;
    }
    return best >= 0 && recruit_hero(c, best, !early);
}

/* ---------------------------------------------------------------- the turn */

/* The pathfinder and its caches live across turns (one per World). */
static AiPath g_path;
static const World *g_path_world;
static const void *g_path_tiles;
static uint32_t g_path_seed;
static int g_path_w, g_path_h;

/* The turn's work buffers, kept with the pathfinder (no allocations per turn). */
static struct {
    AiCtx *ctx;
    AiObj *obj;
    int32_t *obj_at, *vcache, *wv;
    int8_t *valid;
    uint16_t *wvgen;
    Path *cpath;
    uint16_t wvg;  /* AiCtx.wvg at the end of the last turn: wvgen is not cleared every turn */
    int nobj;      /* AiCtx.nobj then: the obj_at entries to clear (not all of it every turn) */
} g_buf;

static void free_buffers(void)
{
    free(g_buf.ctx), free(g_buf.obj), free(g_buf.obj_at), free(g_buf.vcache), free(g_buf.wv), free(g_buf.valid), free(g_buf.wvgen);
    free(g_buf.cpath);
    memset(&g_buf, 0, sizeof g_buf);
}

static AiPath *shared_path(const World *w)
{
    if (g_path_world != w || g_path_tiles != (const void *)w->map.tiles || g_path_seed != w->world_seed || g_path_w != w->map.w ||
        g_path_h != w->map.h || !g_path.nodes) {
        size_t n = (size_t)w->map.w * w->map.h;
        aipath_free(&g_path);
        free_buffers();
        g_path_world = NULL;
        g_buf.ctx = malloc(sizeof *g_buf.ctx);
        g_buf.obj = malloc(MAX_OBJECTS * sizeof *g_buf.obj);
        g_buf.obj_at = calloc(n, sizeof *g_buf.obj_at);
        g_buf.vcache = malloc(MAX_OBJECTS * sizeof *g_buf.vcache);
        g_buf.valid = malloc(MAX_OBJECTS);
        g_buf.wv = malloc(n * sizeof *g_buf.wv);
        g_buf.wvgen = calloc(n, sizeof *g_buf.wvgen);
        g_buf.cpath = malloc(MAX_HEROES * sizeof *g_buf.cpath);
        if (!g_buf.ctx || !g_buf.obj || !g_buf.obj_at || !g_buf.vcache || !g_buf.valid || !g_buf.wv || !g_buf.wvgen || !g_buf.cpath ||
            aipath_init(&g_path, w) != 0) {
            free_buffers();
            aipath_free(&g_path);
            return NULL;
        }
        g_path_world = w;
        g_path_tiles = (const void *)w->map.tiles;
        g_path_seed = w->world_seed;
        g_path_w = w->map.w;
        g_path_h = w->map.h;
    }
    return &g_path;
}

void ai_release(void)
{
    aipath_free(&g_path);
    free_buffers();
    g_path_world = NULL;
}

static void scan_map(AiCtx *c)
{
    World *w = c->w;
    int32_t n = w->map.w * w->map.h, i;
    /* obj_at is 0 but at the last turn's objects (obj_update sets it for them only) */
    for (i = 0; i < g_buf.nobj; i++)
        c->obj_at[c->obj[i].tile] = 0;
    c->nobj = 0;
    c->nen = 0;
    for (i = 0; i < n; i++) {
        unsigned type = w->types[i];
        AiEnemy e;
        if (type < OBJ_ACTION_OBJECT_TYPE) {
            /* not valuable; two tiles at a time while neither is an action object */
            typedef uint32_t __attribute__((may_alias)) u32a;
            while (!(i & 1) && i + 2 <= n && !(*(const u32a *)(const void *)(w->types + i) & 0xFF80FF80u))
                i += 2;
            if (i >= n || w->types[i] < OBJ_ACTION_OBJECT_TYPE)
                continue;
            type = w->types[i];
        }
        if (c->hk->fog && !c->view_all && fog_is(c->hk->fog, i, c->color))
            continue; /* isUnderViewSpell: all of them */
        if (!valuable(c, i, type))
            continue;
        obj_update(c, i);
        if (c->nen < MAX_ENEMIES && enemy_on_tile(c, i, &e))
            c->en[c->nen++] = e;
    }
}

void ai_kingdom_turn(World *w, uint8_t color, const AiHooks *hooks)
{
    static const AiHooks none;
    AiCtx *c;
    int i, k, loop, available = 0, more = 0, castles_before;
    if (color >= 6 || !w->kingdoms[color].playing || !shared_path(w))
        return;
    world_day_events(w, color, 1, NULL, NULL); /* Kingdom::ActionNewDayResourceUpdate */
    c = g_buf.ctx;
    memset(c, 0, sizeof *c);
    c->w = w;
    c->hk = hooks ? hooks : &none;
    c->color = color;
    c->k = &w->kingdoms[color];
    c->pf_hero = c->cur_hero = -1;
    c->cap = (uint32_t)(c->hk->search_days ? c->hk->search_days : 2); /* in days */
    c->obj = g_buf.obj;
    c->obj_at = g_buf.obj_at;
    c->vcache = g_buf.vcache;
    c->valid = g_buf.valid;
    c->wv = g_buf.wv;
    c->cpath = g_buf.cpath;
    c->wvgen = g_buf.wvgen;
    c->wvg = g_buf.wvg; /* the older generations in wvgen never match again (reset_caches wraps) */
    c->pf = &g_path;
    for (i = 0; i < 6; i++)
        c->lighthouses[i] = action_lighthouses_owned(w, (uint8_t)i);
    for (i = 0; i < w->nheroes; i++) {
        const Hero *h = &w->heroes[i];
        /* world_max_move_points with the lighthouses counted once */
        uint32_t mp = herostats_max_move_points_ex(&h->st, tile_is_water(&w->map, tile_of(w, h)),
                                                   h->color < 6 ? c->lighthouses[h->color] : action_lighthouses_owned(w, h->color));
        c->ctarget[i] = -1;
        c->dirty[i] = 1;
        c->reach[i] = 2 * mp / 100 + 2; /* two days of movement, in tiles */
        if (h->color == color && !(h->st.modes & HM_PATROL))
            available++;
    }
    aipath_sync(c->pf, w, c->hk->fog, color);
    c->pf->searches = c->pf->expanded = c->pf->reached = 0;
    castles_before = count_castles(w, color);
    logf_(c, "kingdom %d day %u: %d castles, gold %ld", color, w->day, castles_before, (long)c->k->res[RS_GOLD]);
    progress(c, 0);
    cast_view_all(c);
    scan_map(c);
    castle_safety(c);
    update_budget(c);
    progress(c, 1);
    for (loop = 0; loop < 8; loop++) {
        for (i = 0; i < w->nheroes; i++)
            if (w->heroes[i].color == color)
                action_complete(c, i, -1);
        set_roles(c);
        if (loop == 0)
            find_castles_in_danger(c); /* SIMPLIFIED: fheroes2 repeats it after each hero hired */
        for (i = 0; i < w->nheroes; i++) {
            int hk = hero_castle(w, i);
            if (w->heroes[i].color == color && hk >= 0 && c->danger[hk]) {
                c->sleeper[i] = 1; /* stays to defend */
                logf_(c, "  %s defends %s", w->heroes[i].name, w->castles[hk].name);
            }
        }
        more = heroes_turn(c);
        if (c->stopped)
            break;
        if (purchase_heroes(c, available, more)) {
            available++;
            continue;
        }
        if (!more && date_day_of_week(w->day) == 7) {
            int added = 0;
            for (k = 0; k < w->ncastles; k++) {
                const Castle *cs = &w->castles[k];
                int32_t ct = world_index(w, cs->x, cs->y);
                if (cs->color == color && castle_guest(w, cs) < 0 && !task_find(c, ct)) {
                    task_add(c, ct, TASK_REINFORCE, -1);
                    added = 1;
                }
            }
            if (added) {
                for (i = 0; i < w->nheroes; i++)
                    c->dirty[i] = 1;
                continue;
            }
        }
        break;
    }
    progress(c, 9);
    if (c->stopped)
        goto done;
    /* castle development, threatened castles first (re-checked if castles changed hands) */
    castle_safety(c);
    if (count_castles(w, color) != castles_before || c->st.battles)
        find_castles_in_danger(c);
    for (k = 0; k < w->ncastles; k++)
        if (w->castles[k].color == color && c->danger[k]) {
            reinforce_castle(c, k);
            if (army_troop_count(&w->castles[k].army) > 0 || castle_guest(w, &w->castles[k]) >= 0) {
                build_list(c, k, bo_defensive, 1);
                build_list(c, k, bo_support, 1);
            }
        }
    {
        /* the rest by safety, safest first */
        int order[72], no = 0, a, b;
        for (k = 0; k < w->ncastles; k++)
            if (w->castles[k].color == color && !c->danger[k])
                order[no++] = k;
        for (a = 0; a < no; a++)
            for (b = a + 1; b < no; b++)
                if (c->safety[order[b]] > c->safety[order[a]]) {
                    int t = order[a];
                    order[a] = order[b], order[b] = t;
                }
        for (a = 0; a < no; a++)
            castle_development(c, order[a], c->safety[order[a]], 2);
    }
    for (i = 0; i < w->nheroes; i++) {
        int hk = hero_castle(w, i);
        if (w->heroes[i].color == color && hk >= 0 && w->castles[hk].color == color && army_troop_count(&w->heroes[i].st.army) > 1)
            transfer_slowest(c, i, hk);
    }
done:
    g_buf.wvg = c->wvg;
    g_buf.nobj = c->nobj;
    c->st.searches = (unsigned)c->pf->searches;
    c->st.expanded = c->pf->expanded;
    c->st.reached = c->pf->reached;
    if (c->hk->stats) {
        AiTurnStats *s = c->hk->stats;
        s->searches += c->st.searches;
        s->expanded += c->st.expanded;
        s->reached += c->st.reached;
        s->evaluations += c->st.evaluations;
        s->danger_searches += c->st.danger_searches;
        s->move_searches += c->st.move_searches;
        s->uncapped_searches += c->st.uncapped_searches;
        s->uncapped_tiles += c->st.uncapped_tiles;
        s->danger_tiles += c->st.danger_tiles;
        s->steps += c->st.steps;
        s->visits += c->st.visits;
        s->battles += c->st.battles;
        s->battles_won += c->st.battles_won;
        s->hired += c->st.hired;
        s->lost += c->st.lost;
        s->built += c->st.built;
        s->recruited += c->st.recruited;
        s->boarded += c->st.boarded;
        s->disembarked += c->st.disembarked;
        s->boats_bought += c->st.boats_bought;
        for (k = 0; k < AI_SPELL_KINDS; k++)
            s->spells[k] += c->st.spells[k];
    }
}

/* ---------------------------------------------------------------- the stand-in battle */

static uint32_t army_part_lost(Army *a, uint32_t num, uint32_t den)
{
    uint32_t hp = 0;
    int i;
    for (i = 0; i < ARMY_SLOTS; i++) {
        Troop *t = &a->t[i];
        uint32_t lost;
        if (!troop_is_valid(t))
            continue;
        while (num > 65535u || den > 0x0000FFFFu * 2u) /* FP: 32-bit ratio */
            num >>= 1, den >>= 1;
        lost = den ? t->count * num / den : 0;
        if (lost >= t->count)
            lost = t->count - 1u;
        hp += lost * monster_info(t->monster)->hp;
        t->count = (uint16_t)(t->count - lost);
    }
    return hp;
}

void ai_battle_standin(World *w, int hero, const ActBattle *b, AiBattleOutcome *out, void *user)
{
    const Hero *h = &w->heroes[hero];
    uint32_t as = hero_strength(h), ds;
    (void)user;
    memset(out, 0, sizeof *out);
    out->attacker = h->st.army;
    out->defender = b->army;
    if (b->enemy_hero >= 0 && b->enemy_hero < w->nheroes)
        ds = hero_strength(&w->heroes[b->enemy_hero]);
    else
        ds = army_strength(&b->army);
    if (b->castle >= 0 && b->castle < w->ncastles && castle_is_castle(&w->castles[b->castle]))
        ds = ds * 115 / 100;
    if (as > ds) {
        out->won = 1;
        out->attacker_exp = army_hp(&b->army) + (b->castle >= 0 ? 500u : 0u);
        army_part_lost(&out->attacker, ds, 2 * as);
        army_clear(&out->defender);
        out->defender_gone = b->enemy_hero >= 0;
    } else {
        out->won = 0;
        out->defender_exp = army_hp(&h->st.army);
        if (ds)
            army_part_lost(&out->defender, as, 2 * ds);
        army_clear(&out->attacker);
        out->attacker_gone = 1;
    }
}
