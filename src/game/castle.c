#include "castle.h"

#include <stdlib.h>
#include <string.h>

#include "ground.h"
#include "monster.h"
#include "objinfo.h"
#include "rnd.h"

/* Race sets as fheroes2 Race bits, so table entries can name several races. */
#define RK 0x01 /* knight */
#define RB 0x02 /* barbarian */
#define RS 0x04 /* sorceress */
#define RW 0x08 /* warlock */
#define RZ 0x10 /* wizard */
#define RN 0x20 /* necromancer */
#define RALL 0x3F

static unsigned race_bit(int race) { return race >= R_KNIGHT && race <= R_NECROMANCER ? 1u << race : 0; }

/* defaultCastleNames (castle.cpp). */
static const char *const default_names[72] = {
    "Blackridge", "Pinehurst", "Woodhaven", "Hillstone", "Whiteshield", "Bloodreign", "Dragontooth",
    "Greywind", "Blackwind", "Portsmith", "Middle Gate", "Tundara", "Vulcania", "Sansobar", "Atlantium",
    "Baywatch", "Wildabar", "Fountainhead", "Vertigo", "Winterkill", "Nightshadow", "Sandcaster",
    "Lakeside", "Olympus", "Brindamoor", "Burlock", "Xabran", "Dragadune", "Alamar", "Kalindra",
    "Blackfang", "Basenji", "Algary", "Sorpigal", "New Dawn", "Erliquin", "Avone", "Big Oak",
    "Hampshire", "Chandler", "South Mill", "Weed Patch", "Roc Haven", "Avalon", "Antioch", "Brownston",
    "Weddington", "Whittingham", "Westfork", "Hilltop", "Yorksford", "Sherman", "Roscomon", "Elk's Head",
    "Cathcart", "Viper's Nest", "Pig's Eye", "Blacksford", "Burton", "Blackburn", "Lankershire",
    "Lombard", "Timberhill", "Fenton", "Troy", "Forder Oaks", "Meramec", "Quick Silver", "Westmoor",
    "Willow", "Sheltemburg", "Corackston"
};

const char *castle_default_name(unsigned i) { return i < 72 ? default_names[i] : NULL; }

/* buildingStats (buildinginfo.cpp): building, races, then the cost in fheroes2 Cost order
 * gold, wood, mercury, ore, sulfur, crystal, gems. The first entry matching building and
 * race counts. 86 entries, 12 bytes each. */
typedef struct {
    uint32_t type;
    uint8_t races;
    uint8_t res[6]; /* wood, mercury, ore, sulfur, crystal, gems */
    uint16_t gold;
} BuildingStat;

#define B(t, r, g, w, m, o, s, c, ge) { t, r, { w, m, o, s, c, ge }, g }
static const BuildingStat building_stats[86] = {
    B(BUILD_THIEVESGUILD, RALL, 750, 5, 0, 0, 0, 0, 0),   B(BUILD_TAVERN, RALL, 500, 5, 0, 0, 0, 0, 0),
    B(BUILD_SHIPYARD, RALL, 2000, 20, 0, 0, 0, 0, 0),     B(BUILD_WELL, RALL, 500, 0, 0, 0, 0, 0, 0),
    B(BUILD_STATUE, RALL, 1250, 0, 0, 5, 0, 0, 0),        B(BUILD_LEFTTURRET, RALL, 1500, 0, 0, 5, 0, 0, 0),
    B(BUILD_RIGHTTURRET, RALL, 1500, 0, 0, 5, 0, 0, 0),   B(BUILD_MARKETPLACE, RALL, 500, 5, 0, 0, 0, 0, 0),
    B(BUILD_MOAT, RALL, 750, 0, 0, 0, 0, 0, 0),           B(BUILD_CASTLE, RALL, 5000, 20, 0, 20, 0, 0, 0),
    B(BUILD_CAPTAIN, RALL, 500, 0, 0, 0, 0, 0, 0),        B(BUILD_MAGEGUILD1, RALL, 2000, 5, 0, 5, 0, 0, 0),
    B(BUILD_MAGEGUILD2, RALL, 1000, 5, 4, 5, 4, 4, 4),    B(BUILD_MAGEGUILD3, RALL, 1000, 5, 6, 5, 6, 6, 6),
    B(BUILD_MAGEGUILD4, RALL, 1000, 5, 8, 5, 8, 8, 8),    B(BUILD_MAGEGUILD5, RALL, 1000, 5, 10, 5, 10, 10, 10),

    B(BUILD_WEL2, RK, 1000, 0, 0, 0, 0, 0, 0), B(BUILD_WEL2, RB, 1000, 0, 0, 0, 0, 0, 0),
    B(BUILD_WEL2, RS, 1000, 0, 0, 0, 0, 0, 0), B(BUILD_WEL2, RW, 1000, 0, 0, 0, 0, 0, 0),
    B(BUILD_WEL2, RZ, 1000, 0, 0, 0, 0, 0, 0), B(BUILD_WEL2, RN, 1000, 0, 0, 0, 0, 0, 0),

    B(BUILD_SPEC, RK, 1500, 5, 0, 15, 0, 0, 0), B(BUILD_SPEC, RB, 2000, 10, 0, 10, 0, 0, 0),
    B(BUILD_SPEC, RS, 1500, 0, 0, 0, 0, 10, 0), B(BUILD_SPEC, RW, 3000, 5, 0, 10, 0, 0, 0),
    B(BUILD_SPEC, RZ, 1500, 5, 5, 5, 5, 5, 5),  B(BUILD_SPEC, RN, 1000, 0, 10, 0, 10, 0, 0),

    B(BUILD_SHRINE, RN, 4000, 10, 0, 0, 0, 10, 0),

    B(DWELLING_MONSTER1, RK, 200, 0, 0, 0, 0, 0, 0),    B(DWELLING_MONSTER2, RK, 1000, 0, 0, 0, 0, 0, 0),
    B(DWELLING_UPGRADE2, RK, 1500, 5, 0, 0, 0, 0, 0),   B(DWELLING_MONSTER3, RK, 1000, 0, 0, 5, 0, 0, 0),
    B(DWELLING_UPGRADE3, RK, 1500, 0, 0, 5, 0, 0, 0),   B(DWELLING_MONSTER4, RK, 2000, 10, 0, 10, 0, 0, 0),
    B(DWELLING_UPGRADE4, RK, 2000, 5, 0, 5, 0, 0, 0),   B(DWELLING_MONSTER5, RK, 3000, 20, 0, 0, 0, 0, 0),
    B(DWELLING_UPGRADE5, RK, 3000, 10, 0, 0, 0, 0, 0),  B(DWELLING_MONSTER6, RK, 5000, 20, 0, 0, 0, 20, 0),
    B(DWELLING_UPGRADE6, RK, 5000, 10, 0, 0, 0, 10, 0),

    B(DWELLING_MONSTER1, RB, 300, 0, 0, 0, 0, 0, 0),    B(DWELLING_MONSTER2, RB, 800, 5, 0, 0, 0, 0, 0),
    B(DWELLING_UPGRADE2, RB, 1200, 5, 0, 0, 0, 0, 0),   B(DWELLING_MONSTER3, RB, 1000, 0, 0, 0, 0, 0, 0),
    B(DWELLING_MONSTER4, RB, 2000, 10, 0, 10, 0, 0, 0), B(DWELLING_UPGRADE4, RB, 3000, 5, 0, 5, 0, 0, 0),
    B(DWELLING_MONSTER5, RB, 4000, 0, 0, 20, 0, 0, 0),  B(DWELLING_UPGRADE5, RB, 2000, 0, 0, 10, 0, 0, 0),
    B(DWELLING_MONSTER6, RB, 6000, 0, 0, 20, 0, 20, 0),

    B(DWELLING_MONSTER1, RS, 500, 5, 0, 0, 0, 0, 0),    B(DWELLING_MONSTER2, RS, 1000, 5, 0, 0, 0, 0, 0),
    B(DWELLING_UPGRADE2, RS, 1500, 5, 0, 0, 0, 0, 0),   B(DWELLING_MONSTER3, RS, 1500, 0, 0, 0, 0, 0, 0),
    B(DWELLING_UPGRADE3, RS, 1500, 5, 0, 0, 0, 0, 0),   B(DWELLING_MONSTER4, RS, 2500, 0, 0, 10, 0, 0, 0),
    B(DWELLING_UPGRADE4, RS, 1500, 0, 5, 0, 0, 0, 0),   B(DWELLING_MONSTER5, RS, 3000, 10, 0, 0, 0, 0, 10),
    B(DWELLING_MONSTER6, RS, 10000, 0, 20, 30, 0, 0, 0),

    B(DWELLING_MONSTER1, RW, 500, 0, 0, 0, 0, 0, 0),    B(DWELLING_MONSTER2, RW, 1000, 0, 0, 10, 0, 0, 0),
    B(DWELLING_MONSTER3, RW, 2000, 0, 0, 0, 0, 0, 0),   B(DWELLING_MONSTER4, RW, 3000, 0, 0, 0, 0, 0, 10),
    B(DWELLING_UPGRADE4, RW, 2000, 0, 0, 0, 0, 0, 5),   B(DWELLING_MONSTER5, RW, 4000, 0, 0, 0, 10, 0, 0),
    B(DWELLING_MONSTER6, RW, 15000, 0, 0, 30, 20, 0, 0), B(DWELLING_UPGRADE6, RW, 5000, 0, 0, 5, 10, 0, 0),
    B(DWELLING_UPGRADE7, RW, 5000, 0, 0, 5, 10, 0, 0),

    B(DWELLING_MONSTER1, RZ, 400, 0, 0, 0, 0, 0, 0),    B(DWELLING_MONSTER2, RZ, 800, 0, 0, 0, 0, 0, 0),
    B(DWELLING_MONSTER3, RZ, 1500, 5, 0, 5, 0, 0, 0),   B(DWELLING_UPGRADE3, RZ, 1500, 0, 5, 0, 0, 0, 0),
    B(DWELLING_MONSTER4, RZ, 3000, 5, 0, 0, 0, 0, 0),   B(DWELLING_MONSTER5, RZ, 3500, 5, 5, 5, 5, 5, 5),
    B(DWELLING_UPGRADE5, RZ, 4000, 5, 0, 5, 0, 0, 0),   B(DWELLING_MONSTER6, RZ, 12500, 5, 0, 5, 0, 0, 20),
    B(DWELLING_UPGRADE6, RZ, 12500, 5, 0, 5, 0, 0, 20),

    B(DWELLING_MONSTER1, RN, 400, 0, 0, 0, 0, 0, 0),    B(DWELLING_MONSTER2, RN, 1000, 0, 0, 0, 0, 0, 0),
    B(DWELLING_UPGRADE2, RN, 1000, 0, 0, 0, 0, 0, 0),   B(DWELLING_MONSTER3, RN, 1500, 0, 0, 10, 0, 0, 0),
    B(DWELLING_UPGRADE3, RN, 1500, 0, 0, 5, 0, 0, 0),   B(DWELLING_MONSTER4, RN, 3000, 10, 0, 0, 0, 0, 0),
    B(DWELLING_UPGRADE4, RN, 4000, 5, 0, 0, 0, 10, 10), B(DWELLING_MONSTER5, RN, 4000, 10, 0, 0, 10, 0, 0),
    B(DWELLING_UPGRADE5, RN, 3000, 0, 0, 5, 0, 5, 0),   B(DWELLING_MONSTER6, RN, 10000, 10, 5, 10, 5, 5, 5)
};
#undef B

void building_cost(uint32_t building, int race, int32_t out[7])
{
    unsigned i, k, rb = race_bit(race);

    memset(out, 0, 7 * sizeof out[0]);
    for (i = 0; i < sizeof building_stats / sizeof building_stats[0]; i++) {
        const BuildingStat *s = &building_stats[i];
        if (s->type == building && (s->races & rb)) {
            for (k = 0; k < 6; k++)
                out[k] = s->res[k];
            out[6] = s->gold;
            return;
        }
    }
}

/* getBuildingRequirement (castle_building_info.cpp) as (building, races, requirement) rows;
 * the first match counts, no match means no requirement. 37 entries. */
typedef struct {
    uint32_t building;
    uint32_t req;
    uint8_t races;
} BuildingReq;

#define D1 DWELLING_MONSTER1
#define D2 DWELLING_MONSTER2
#define D3 DWELLING_MONSTER3
#define D4 DWELLING_MONSTER4
#define D5 DWELLING_MONSTER5
#define D6 DWELLING_MONSTER6
static const BuildingReq building_reqs[] = {
    { BUILD_SPEC, BUILD_MAGEGUILD1, RZ },
    { D2, D1, RK | RB | RZ | RW | RN }, { D2, D1 | BUILD_TAVERN, RS },
    { D3, D1 | BUILD_WELL, RK }, { D3, D1, RB | RS | RZ | RW | RN },
    { D4, D1 | BUILD_TAVERN, RK }, { D4, D1, RB }, { D4, D3 | BUILD_MAGEGUILD1, RS }, { D4, D2, RZ | RW },
    { D4, D3 | BUILD_THIEVESGUILD, RN },
    { D5, D2 | D3 | D4, RK | RB }, { D5, D4, RS }, { D5, D3, RW }, { D5, D3 | BUILD_MAGEGUILD1, RZ },
    { D5, D2 | BUILD_MAGEGUILD1, RN },
    { D6, D2 | D3 | D4, RK }, { D6, D5, RB | RS | RN }, { D6, D4 | D5, RW | RZ },
    { DWELLING_UPGRADE2, D2 | D3 | D4, RK | RB }, { DWELLING_UPGRADE2, D2 | BUILD_WELL, RS },
    { DWELLING_UPGRADE2, D2, RN },
    { DWELLING_UPGRADE3, D2 | D3 | D4, RK }, { DWELLING_UPGRADE3, D3 | D4, RS },
    { DWELLING_UPGRADE3, D3 | BUILD_WELL, RZ }, { DWELLING_UPGRADE3, D3, RN },
    { DWELLING_UPGRADE4, D2 | D3 | D4, RK | RB }, { DWELLING_UPGRADE4, D4, RS | RW | RN },
    { DWELLING_UPGRADE5, D5, RK | RB }, { DWELLING_UPGRADE5, BUILD_SPEC | D5, RZ },
    { DWELLING_UPGRADE5, BUILD_MAGEGUILD2 | D5, RN },
    { DWELLING_UPGRADE6, D6, RK | RW | RZ },
    { DWELLING_UPGRADE7, DWELLING_UPGRADE6, RW }
};

uint32_t building_requirement(int race, uint32_t building)
{
    unsigned i, rb = race_bit(race);
    for (i = 0; i < sizeof building_reqs / sizeof building_reqs[0]; i++)
        if (building_reqs[i].building == building && (building_reqs[i].races & rb))
            return building_reqs[i].req;
    return 0;
}

int32_t building_profit(uint32_t building, int race)
{
    switch (building) {
    case BUILD_CASTLE: return 1000;
    case BUILD_TENT:
    case BUILD_STATUE: return 250;
    case BUILD_SPEC: return race == R_WARLOCK ? 500 : 0;
    default: return 0;
    }
}

int castle_mage_guild_level(const Castle *c)
{
    int i;
    for (i = 5; i >= 1; i--)
        if (c->buildings & (BUILD_MAGEGUILD1 << (i - 1)))
            return i;
    return 0;
}

unsigned castle_count_buildings(const Castle *c)
{
    /* Castle::CountBuildings: a necromancer's tavern does not count, its shrine does (Price of
     * Loyalty); the mage guild counts once */
    uint32_t tavern = c->race == R_NECROMANCER ? ((c->flags & CF_POL) ? BUILD_SHRINE : 0) : BUILD_TAVERN;
    uint32_t v = c->buildings & (BUILD_THIEVESGUILD | tavern | BUILD_SHIPYARD | BUILD_WELL | BUILD_STATUE | BUILD_LEFTTURRET
                                 | BUILD_RIGHTTURRET | BUILD_MARKETPLACE | BUILD_WEL2 | BUILD_MOAT | BUILD_SPEC | BUILD_CAPTAIN
                                 | BUILD_CASTLE | BUILD_MAGEGUILD1 | DWELLING_MONSTERS);
    unsigned n = 0;

    while (v) {
        n += v & 1u;
        v >>= 1;
    }
    return n;
}

int castle_morale_bonus(const Castle *c)
{
    return ((c->buildings & BUILD_TAVERN) ? 1 : 0) + ((c->race == R_BARBARIAN && (c->buildings & BUILD_SPEC)) ? 2 : 0);
}

int castle_luck_bonus(const Castle *c)
{
    return (c->race == R_SORCERESS && (c->buildings & BUILD_SPEC)) ? 2 : 0;
}

int castle_power_bonus(const Castle *c)
{
    return (c->race == R_NECROMANCER && (c->buildings & BUILD_SPEC)) ? 2 : 0;
}

int castle_dwelling_level(uint32_t d)
{
    switch (d) {
    case DWELLING_MONSTER1: return 0;
    case DWELLING_MONSTER2: case DWELLING_UPGRADE2: return 1;
    case DWELLING_MONSTER3: case DWELLING_UPGRADE3: return 2;
    case DWELLING_MONSTER4: case DWELLING_UPGRADE4: return 3;
    case DWELLING_MONSTER5: case DWELLING_UPGRADE5: return 4;
    case DWELLING_MONSTER6: case DWELLING_UPGRADE6: case DWELLING_UPGRADE7: return 5;
    default: return -1;
    }
}

uint32_t castle_actual_dwelling(const Castle *c, uint32_t d)
{
    uint32_t b = c->buildings;
    switch (d) {
    case DWELLING_MONSTER1: case DWELLING_UPGRADE2: case DWELLING_UPGRADE3: case DWELLING_UPGRADE4:
    case DWELLING_UPGRADE5: case DWELLING_UPGRADE7:
        return d;
    case DWELLING_MONSTER2: return b & DWELLING_UPGRADE2 ? DWELLING_UPGRADE2 : d;
    case DWELLING_MONSTER3: return b & DWELLING_UPGRADE3 ? DWELLING_UPGRADE3 : d;
    case DWELLING_MONSTER4: return b & DWELLING_UPGRADE4 ? DWELLING_UPGRADE4 : d;
    case DWELLING_MONSTER5: return b & DWELLING_UPGRADE5 ? DWELLING_UPGRADE5 : d;
    case DWELLING_MONSTER6:
        return b & DWELLING_UPGRADE7 ? DWELLING_UPGRADE7 : (b & DWELLING_UPGRADE6 ? DWELLING_UPGRADE6 : d);
    case DWELLING_UPGRADE6: return b & DWELLING_UPGRADE7 ? DWELLING_UPGRADE7 : d;
    default: return BUILD_NOTHING;
    }
}

/* getUpgradeForBuilding: which dwellings each race can upgrade (the UPGRADEk bit for
 * DWELLING_MONSTERk), indexed by R_*. Warlock UPGRADE6 itself upgrades to UPGRADE7. */
static const uint32_t race_upgrades[6] = {
    DWELLING_UPGRADE2 | DWELLING_UPGRADE3 | DWELLING_UPGRADE4 | DWELLING_UPGRADE5 | DWELLING_UPGRADE6, /* K */
    DWELLING_UPGRADE2 | DWELLING_UPGRADE4 | DWELLING_UPGRADE5,                                         /* B */
    DWELLING_UPGRADE2 | DWELLING_UPGRADE3 | DWELLING_UPGRADE4,                                         /* S */
    DWELLING_UPGRADE4 | DWELLING_UPGRADE6,                                                             /* W */
    DWELLING_UPGRADE3 | DWELLING_UPGRADE5 | DWELLING_UPGRADE6,                                         /* Z */
    DWELLING_UPGRADE2 | DWELLING_UPGRADE3 | DWELLING_UPGRADE4 | DWELLING_UPGRADE5                      /* N */
};

static uint32_t upgrade_for(int race, uint32_t b)
{
    switch (b) {
    case BUILD_TENT: return BUILD_CASTLE;
    case BUILD_MAGEGUILD1: case BUILD_MAGEGUILD2: case BUILD_MAGEGUILD3: case BUILD_MAGEGUILD4:
        return b << 1;
    default: break;
    }
    if (race < R_KNIGHT || race > R_NECROMANCER)
        return b;
    if (b == DWELLING_UPGRADE6)
        return race == R_WARLOCK ? DWELLING_UPGRADE7 : b;
    if (b >= DWELLING_MONSTER2 && b <= DWELLING_MONSTER6) {
        uint32_t up = b << 5; /* DWELLING_MONSTERk -> DWELLING_UPGRADEk */
        return race_upgrades[race] & up ? up : b;
    }
    return b;
}

uint32_t castle_upgrade_building(const Castle *c, uint32_t b)
{
    if (c->race == R_WARLOCK && b == DWELLING_MONSTER6 && (c->buildings & DWELLING_UPGRADE6))
        return upgrade_for(c->race, DWELLING_UPGRADE6);
    return upgrade_for(c->race, b);
}

unsigned dwelling_monster(int race, uint32_t d)
{
    unsigned m;
    int lvl = castle_dwelling_level(d);

    if (lvl < 0 || race < R_KNIGHT || race > R_NECROMANCER)
        return MON_UNKNOWN;
    m = monster_of_race((unsigned)race, (unsigned)lvl + 1);
    /* FromDwelling of UPGRADEk is GetUpgrade of the level-k monster (itself if it has none);
     * UPGRADE7 upgrades twice (Green -> Red -> Black Dragon). */
    if (d & DWELLING_UPGRADES)
        m = monster_info(m)->upgrade;
    if (d == DWELLING_UPGRADE7)
        m = monster_info(m)->upgrade;
    return m;
}

unsigned castle_level_monster(const Castle *c, unsigned level)
{
    uint32_t base;
    if (level >= CASTLE_DWELLINGS)
        return MON_UNKNOWN;
    base = DWELLING_MONSTER1 << level;
    if (!(c->buildings & base))
        return MON_UNKNOWN;
    return dwelling_monster(c->race, castle_actual_dwelling(c, base));
}

void castle_join_rnd_army(Castle *c, unsigned day, uint32_t *seed)
{
    uint32_t time_mod = day / 10;
    uint32_t quality = rnd_range(seed, 1, 15) + time_mod;
    uint32_t count = time_mod / 2, d = DWELLING_MONSTER1;

    if (quality > 15)
        d = DWELLING_MONSTER5, count += 1;
    else if (quality > 13)
        d = DWELLING_MONSTER4, count += rnd_range(seed, 1, 3);
    else if (quality > 10)
        d = DWELLING_MONSTER3, count += rnd_range(seed, 3, 5);
    else if (quality > 5)
        d = DWELLING_MONSTER2, count += rnd_range(seed, 5, 7);
    else
        count += rnd_range(seed, 8, 15);
    army_add(&c->army, dwelling_monster(c->race, d), count);
}

void castle_init(Castle *c, int x, int y, int race)
{
    memset(c, 0, sizeof *c);
    c->x = (int16_t)x;
    c->y = (int16_t)y;
    c->color = C_NONE;
    c->race = (uint8_t)race;
}

/* _setDefaultBuildings. */
static void default_buildings(Castle *c, int difficulty, uint32_t *seed)
{
    static const uint8_t chance[5] = { 75, 50, 25, 10, 0 };
    unsigned p = difficulty >= DIFF_EASY && difficulty <= DIFF_IMPOSSIBLE ? chance[difficulty] : 0;

    c->buildings |= DWELLING_MONSTER1;
    if (p >= rnd_range(seed, 1, 100))
        c->buildings |= DWELLING_MONSTER2;
}

/* The race-dependent part of _postLoad. */
static void post_load(Castle *c, uint32_t *seed)
{
    /* Dwelling upgrades the race does not have (random-race towns). */
    static const uint32_t no_upgrades[6] = {
        DWELLING_UPGRADE7,
        DWELLING_UPGRADE3 | DWELLING_UPGRADE6 | DWELLING_UPGRADE7,
        DWELLING_UPGRADE5 | DWELLING_UPGRADE6 | DWELLING_UPGRADE7,
        DWELLING_UPGRADE2 | DWELLING_UPGRADE3 | DWELLING_UPGRADE5,
        DWELLING_UPGRADE2 | DWELLING_UPGRADE4 | DWELLING_UPGRADE7,
        DWELLING_UPGRADE6 | DWELLING_UPGRADE7
    };
    unsigned i;

    if (c->race <= R_NECROMANCER)
        c->buildings &= ~no_upgrades[c->race];
    /* Built dwellings start with one week's growth of their (upgraded) monster. */
    for (i = 0; i < CASTLE_DWELLINGS; i++)
        c->dwelling[i] = monster_info(castle_level_monster(c, i))->growth;
    /* The captain's defaults and spell points (Captain::LoadDefaults) are made for each battle
     * (battle_captain_stats: fheroes2 restores them after every battle), and trained in the
     * mage guild there (fight.c). The guild's spells: world.c init_guilds, mageguild.h. */
    /* Neutral towns without set defenders get 4 reinforcements at the start. */
    if (c->color == C_NONE && !(c->flags & CF_CUSTOM_ARMY))
        for (i = 0; i < 4; i++)
            castle_join_rnd_army(c, 0, seed);
    /* Necromancers have no tavern; in Price of Loyalty a shrine replaces it. */
    if (c->race == R_NECROMANCER && (c->buildings & BUILD_TAVERN)) {
        c->buildings &= ~BUILD_TAVERN;
        if (c->flags & CF_POL)
            c->buildings |= BUILD_SHRINE;
    }
    c->flags |= CF_BUILD_TODAY;
    c->flags &= ~CF_PENDING;
}

int castle_load_mp2(Castle *c, const uint8_t *b, int x, int y, uint8_t type_byte, int difficulty,
                    int pol, uint32_t *seed)
{
    unsigned i;

    castle_init(c, x, y, (type_byte & 0x7F) < 6 ? (type_byte & 0x7F) : R_NONE);
    if (!b)
        return -1;
    c->color = b[0] < 6 ? b[0] : C_NONE;
    if (pol)
        c->flags |= CF_POL;
    if (b[1]) {
        /* Custom buildings: MP2 bit -> BuildingType. */
        static const struct { uint16_t mp2; uint32_t build; } common[11] = {
            { 0x0002, BUILD_THIEVESGUILD }, { 0x0004, BUILD_TAVERN }, { 0x0008, BUILD_SHIPYARD },
            { 0x0010, BUILD_WELL }, { 0x0080, BUILD_STATUE }, { 0x0100, BUILD_LEFTTURRET },
            { 0x0200, BUILD_RIGHTTURRET }, { 0x0400, BUILD_MARKETPLACE }, { 0x1000, BUILD_MOAT },
            { 0x0800, BUILD_WEL2 }, { 0x2000, BUILD_SPEC }
        };
        unsigned bits = (unsigned)(b[2] | b[3] << 8), dw = (unsigned)(b[4] | b[5] << 8);
        for (i = 0; i < 11; i++)
            if (bits & common[i].mp2)
                c->buildings |= common[i].build;
        /* 0x0008 << k: dwelling k + 1; 0x0200 << k: upgraded dwelling k + 2 (implies it). */
        for (i = 0; i < 6; i++)
            if (dw & (0x0008u << i))
                c->buildings |= DWELLING_MONSTER1 << i;
        for (i = 0; i < 5; i++)
            if (dw & (0x0200u << i))
                c->buildings |= (DWELLING_UPGRADE2 << i) | (DWELLING_MONSTER2 << i);
        for (i = 0; i < 5 && i < b[6]; i++)
            c->buildings |= BUILD_MAGEGUILD1 << i;
    } else {
        default_buildings(c, difficulty, seed);
    }
    if (b[7]) {
        /* Custom defenders: 5 monster ids (MP2 counts from PEASANT = 0), then 5 LE16 counts. */
        for (i = 0; i < ARMY_SLOTS; i++) {
            unsigned m = b[8 + i] + 1u, n = (unsigned)(b[13 + 2 * i] | b[14 + 2 * i] << 8);
            if (monster_is_valid(m) && n) { /* Troops::Assign keeps the slots */
                c->army.t[i].monster = (uint8_t)m;
                c->army.t[i].count = (uint16_t)n;
            }
        }
        c->flags |= CF_CUSTOM_ARMY;
    }
    if (b[23])
        c->buildings |= BUILD_CAPTAIN;
    if (b[24]) {
        memcpy(c->name, b + 25, 13);
        c->name[13] = 0;
    }
    c->buildings |= b[39] ? BUILD_CASTLE : BUILD_TENT;
    if (b[40])
        c->disabled |= BUILD_CASTLE;
    if (b[38] < 6) {
        c->race = b[38];
        post_load(c, seed);
    } else {
        /* Random: LoadFromMP2 takes the owner's kingdom race or a random one; see
         * castle_random_race / castle_set_race. */
        c->race = R_RANDOM;
        c->flags |= CF_PENDING;
    }
    return 0;
}

int castle_random_race(const Castle *c, int kingdom_race, uint32_t *seed)
{
    if (c->color != C_NONE && kingdom_race >= R_KNIGHT && kingdom_race <= R_NECROMANCER)
        return kingdom_race;
    return (int)rnd_range(seed, R_KNIGHT, R_NECROMANCER); /* Race::Rand */
}

void castle_set_race(Castle *c, int race, uint32_t *seed)
{
    c->race = (uint8_t)race;
    if (c->flags & CF_PENDING) {
        post_load(c, seed);
        if (!(c->flags & CF_SEA))
            c->buildings &= ~BUILD_SHIPYARD;
    }
}

void castle_set_sea_access(Castle *c, int has)
{
    if (has)
        c->flags |= CF_SEA;
    else {
        c->flags &= ~CF_SEA;
        c->buildings &= ~BUILD_SHIPYARD;
    }
}

/* doesTileAllowsToPutBoat (HasSeaAccess). */
static int boat_tile(const Map *m, int i)
{
    const MapTile *t = &m->tiles[i];
    const MapPart *p;
    unsigned k;

    if (!tile_is_water(m, i))
        return 0;
    p = mp2_main_part(m, t);
    if (!p)
        return 1;
    if (obj_is_pickup(t->object_type) || t->object_type == OBJ_BOAT)
        return 1;
    /* Tile::isPassabilityTransparent: every ground part is a shadow or terrain part. */
    for (k = 0; k < t->num_parts; k++) {
        const MapPart *q = &m->parts[t->first_part + k];
        if (q->layer != L_TOP && !obj_layer_is_transparent(q->layer))
            return 0;
    }
    return 1;
}

int castle_sea_access(const Map *m, int x, int y)
{
    int sy = y + 2;
    if (x < 0 || x >= m->w || sy < 0 || sy >= m->h)
        return 0;
    return boat_tile(m, sy * m->w + x) || (x > 0 && boat_tile(m, sy * m->w + x - 1)) ||
           (x + 1 < m->w && boat_tile(m, sy * m->w + x + 1));
}

int castle_find(const Castle *cs, int n, int x, int y)
{
    int i;
    for (i = 0; i < n; i++) {
        int dx = x - cs[i].x, dy = y - cs[i].y;
        if (dx == 0 && dy == -3)
            return i;
        if (dx >= -2 && dx <= 2 && dy >= -2 && dy <= 1 && !(dx == 0 && dy == 1))
            return i;
    }
    return -1;
}

int castle_find_entrance(const Castle *cs, int n, unsigned tile_type, int x, int y)
{
    return tile_type == OBJ_CASTLE ? castle_find(cs, n, x, y) : -1;
}

void castles_assign_names(Castle *cs, int n, uint32_t *seed)
{
    const char *names[72];
    int i, j, k;

    for (i = 0; i < n; i++) {
        if (cs[i].name[0])
            continue;
        /* Rand::Shuffle (Fisher-Yates) of the default names, then the first one unused. */
        memcpy(names, default_names, sizeof names);
        for (j = 71; j > 0; j--) {
            int r = (int)rnd_range(seed, 0, (uint32_t)j);
            const char *t = names[j];
            names[j] = names[r];
            names[r] = t;
        }
        for (j = 0; j < 72; j++) {
            for (k = 0; k < n; k++)
                if (k != i && strcmp(cs[k].name, names[j]) == 0)
                    break;
            if (k == n)
                break;
        }
        if (j < 72) {
            strncpy(cs[i].name, names[j], sizeof cs[i].name - 1);
            cs[i].name[sizeof cs[i].name - 1] = 0;
        }
    }
}

int castles_load(const Map *m, Castle *out, int max, int difficulty, int pol, uint32_t *seed)
{
    int n = 0, i, b, ntiles = m->w * m->h;
    int32_t *first = NULL;

    for (i = 0; i < 72 && n < max; i++) {
        const MapPos *p = &m->castles[i];
        if (p->x == 0xFF && p->y == 0xFF)
            continue;
        if ((p->type & 0x7F) > 6)
            continue; /* invalid type: fheroes2 skips it too */
        castle_init(&out[n++], p->x, p->y, (p->type & 0x7F) < 6 ? (p->type & 0x7F) : R_NONE);
    }
    /* The tile of info block b + 1: the first tile (index order) with that number. */
    if (m->num_blocks > 0)
        first = malloc((size_t)m->num_blocks * sizeof *first);
    if (first) {
        for (b = 0; b < m->num_blocks; b++)
            first[b] = -1;
        for (i = 0; i < ntiles; i++) {
            const MapTile *t = &m->tiles[i];
            const MapPart *mp;
            unsigned q = t->quantity;
            if (q < 1 || q > (unsigned)m->num_blocks || first[q - 1] >= 0 || !obj_need_ext_metadata(t->object_type))
                continue;
            mp = mp2_main_part(m, t);
            if (mp && (mp->layer & 3) == L_OBJECT)
                first[q - 1] = i;
        }
        for (b = 0; b < m->num_blocks; b++) {
            int tile = first[b], ci = -1, k;
            unsigned type;
            uint8_t type_byte = 0;
            Castle *c;
            if (tile < 0 || m->blocks[b].size != CASTLE_BLOCK_SIZE)
                continue;
            type = m->tiles[tile].object_type;
            if (type == OBJ_CASTLE)
                ci = castle_find_entrance(out, n, type, tile % m->w, tile / m->w);
            else if (type == OBJ_RANDOM_TOWN || type == OBJ_RANDOM_CASTLE)
                ci = castle_find(out, n, tile % m->w, tile / m->w);
            if (ci < 0)
                continue;
            c = &out[ci];
            for (k = 0; k < 72; k++)
                if (m->castles[k].x == c->x && m->castles[k].y == c->y) {
                    type_byte = m->castles[k].type;
                    break;
                }
            castle_load_mp2(c, m->blob + m->blocks[b].offset, c->x, c->y, type_byte, difficulty, pol, seed);
        }
        free(first);
    }
    for (i = 0; i < n; i++)
        castle_set_sea_access(&out[i], castle_sea_access(m, out[i].x, out[i].y));
    castles_assign_names(out, n, seed);
    return n;
}

int castle_check_build(const Castle *c, const int32_t funds[7], uint32_t build)
{
    int32_t cost[7];
    unsigned i;
    uint32_t req;
    unsigned rb = race_bit(c->race);

    if (build & c->buildings)
        return BS_ALREADY_BUILT;
    if (c->disabled & build)
        return BS_BUILD_DISABLE;
    switch (build) {
    case BUILD_SHIPYARD:
        if (!(c->flags & CF_SEA))
            return BS_SHIPYARD_NOT_ALLOWED;
        break;
    case BUILD_SHRINE:
        if (c->race != R_NECROMANCER || !(c->flags & CF_POL))
            return BS_BUILD_DISABLE;
        break;
    case BUILD_TAVERN:
        if (c->race == R_NECROMANCER)
            return BS_BUILD_DISABLE;
        break;
    default:
        break;
    }
    if (build >= BUILD_MAGEGUILD2 && build <= BUILD_MAGEGUILD5 && !(c->buildings & (build >> 1)))
        return BS_BUILD_DISABLE;
    if (!(c->flags & CF_BUILD_TODAY))
        return BS_NOT_TODAY;
    if (castle_is_castle(c)) {
        if (build == BUILD_TENT)
            return BS_BUILD_DISABLE;
    } else if (build != BUILD_CASTLE) {
        return BS_NEED_CASTLE;
    }
    switch (build) {
    case DWELLING_UPGRADE2: if (rb & (RW | RZ)) return BS_UNKNOWN_UPGRADE; break;
    case DWELLING_UPGRADE3: if (rb & (RB | RW)) return BS_UNKNOWN_UPGRADE; break;
    case DWELLING_UPGRADE4: if (rb & RZ) return BS_UNKNOWN_UPGRADE; break;
    case DWELLING_UPGRADE5: if (rb & (RS | RW)) return BS_UNKNOWN_UPGRADE; break;
    case DWELLING_UPGRADE6: if (rb & (RB | RS | RN)) return BS_UNKNOWN_UPGRADE; break;
    case DWELLING_UPGRADE7: if (c->race != R_WARLOCK) return BS_UNKNOWN_UPGRADE; break;
    default: break;
    }
    req = building_requirement(c->race, build);
    if ((req & c->buildings) != req)
        return BS_REQUIRES_BUILD;
    building_cost(build, c->race, cost);
    for (i = 0; i < 7; i++)
        if (cost[i] && funds[i] < cost[i])
            return BS_LACK_RESOURCES;
    return BS_ALLOW_BUILD;
}
