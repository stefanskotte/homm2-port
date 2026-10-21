#include "herodata.h"

#include <string.h>

#include "monster.h"
#include "rnd.h"

/* --- tables --- */

/* defaultHeroNames (heroes.cpp) */
static const char *const hero_names[HERO_COUNT] = {
    "Unknown",
    "Lord Kilburn", "Sir Gallant", "Ector", "Gwenneth", "Tyro", "Ambrose", "Ruby", "Maximus",
    "Dimitry",
    "Thundax", "Fineous", "Jojosh", "Crag Hack", "Jezebel", "Jaclyn", "Ergon", "Tsabu", "Atlas",
    "Astra", "Natasha", "Troyan", "Vatawna", "Rebecca", "Gem", "Ariel", "Carlawn", "Luna",
    "Arie", "Alamar", "Vesper", "Crodo", "Barok", "Kastore", "Agar", "Falagar", "Wrathmont",
    "Myra", "Flint", "Dawn", "Halon", "Myrini", "Wilfrey", "Sarakin", "Kalindra", "Mandigal",
    "Zom", "Darlana", "Zam", "Ranloo", "Charity", "Rialdo", "Roxana", "Sandro", "Celia",
    "Roland", "Lord Corlagon", "Sister Eliza", "Archibald", "Lord Halton", "Brother Brax",
    "Solmyr", "Dainwin", "Mog", "Uncle Ivan", "Joseph", "Gallavant", "Elderian", "Ceallach",
    "Drakonia", "Martine", "Jarkonas",
    "Debug Hero"
};

/* Races of the heroes after the six blocks of nine (AllHeroes::Init). */
static const uint8_t special_races[HERO_COUNT - HERO_ROLAND] = {
    R_WIZARD, R_KNIGHT, R_SORCERESS, R_WARLOCK, R_KNIGHT, R_NECROMANCER, /* campaign */
    R_WIZARD, R_WARLOCK, R_NECROMANCER, R_BARBARIAN, R_WIZARD, R_KNIGHT, R_WARLOCK, R_KNIGHT,
    R_WIZARD, R_SORCERESS, R_BARBARIAN,                                  /* Price of Loyalty */
    R_WARLOCK                                                            /* debug */
};

/* GameStatic factionProperties (game_static.cpp), per race. The secondary skill weights and
 * initial skills are reordered from fheroes2's alphabetical struct into SK_* order. */
typedef struct {
    uint8_t primary[4];      /* heroInitialPrimarySkills: attack, defense, power, knowledge */
    uint8_t spell;           /* initialSpell (fheroes2 Spell id, 0 = none) */
    uint8_t boundary;        /* boundaryBetweenLowAndHighLevels */
    uint8_t weight_low[4], weight_high[4]; /* primary skill level-up weights */
    uint8_t sec_init[SK_COUNT];   /* heroInitialSecondarySkills, by SK_* */
    uint8_t sec_weight[SK_COUNT]; /* weightsOfSecondarySkills, by SK_* */
} Faction;

/*                        -  Pf Ar Lo Sc Di Na Le Wi My Lu Ba EE Ne Es */
static const Faction factions[6] = {
    { { 2, 2, 1, 1 }, 0, 10, { 35, 45, 10, 10 }, { 25, 25, 25, 25 },
      { 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 },
      { 0, 3, 2, 3, 2, 3, 2, 5, 2, 1, 1, 4, 1, 0, 3 } }, /* knight */
    { { 3, 1, 1, 1 }, 0, 10, { 55, 35, 5, 5 }, { 30, 30, 20, 20 },
      { 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
      { 0, 4, 3, 3, 4, 2, 3, 3, 1, 1, 2, 3, 1, 0, 2 } }, /* barbarian */
    { { 0, 0, 2, 3 }, 15, 10, { 10, 10, 30, 50 }, { 20, 20, 30, 30 },
      { 0, 0, 0, 0, 0, 0, 2, 0, 1, 0, 0, 0, 0, 0, 0 },
      { 0, 2, 3, 2, 1, 2, 4, 1, 4, 3, 3, 3, 2, 0, 2 } }, /* sorceress */
    { { 0, 0, 3, 2 }, 19, 10, { 10, 10, 50, 30 }, { 20, 20, 30, 30 },
      { 0, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0 },
      { 0, 2, 1, 2, 4, 2, 2, 1, 5, 3, 1, 3, 3, 1, 2 } }, /* warlock */
    { { 0, 1, 2, 2 }, 17, 10, { 10, 10, 40, 40 }, { 20, 20, 30, 30 },
      { 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0 },
      { 0, 2, 1, 2, 2, 2, 2, 2, 5, 4, 2, 3, 3, 0, 2 } }, /* wizard */
    { { 1, 0, 2, 2 }, 10, 10, { 15, 15, 35, 35 }, { 25, 25, 25, 25 },
      { 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 },
      { 0, 3, 1, 2, 1, 2, 2, 0, 4, 3, 1, 3, 3, 5, 2 } }, /* necromancer */
};

/* The order in which Skill::SecSkills(race) adds the initial skills (skill.cpp). */
static const uint8_t sec_init_order[14] = {
    SK_ARCHERY, SK_DIPLOMACY, SK_EAGLE_EYE, SK_ESTATES, SK_LOGISTICS, SK_LUCK, SK_MYSTICISM,
    SK_PATHFINDING, SK_LEADERSHIP, SK_BALLISTICS, SK_NAVIGATION, SK_SCOUTING, SK_NECROMANCY,
    SK_WISDOM
};

/* secondarySkillValuesPerLevel (game_static.cpp): basic, advanced, expert */
static const uint16_t sec_values[SK_COUNT][3] = {
    { 0, 0, 0 },
    { 25, 50, 100 }, /* pathfinding */
    { 10, 25, 50 },  /* archery */
    { 10, 20, 30 },  /* logistics */
    { 1, 2, 3 },     /* scouting */
    { 25, 50, 100 }, /* diplomacy */
    { 33, 66, 100 }, /* navigation */
    { 1, 2, 3 },     /* leadership */
    { 3, 4, 5 },     /* wisdom */
    { 1, 2, 3 },     /* mysticism */
    { 1, 2, 3 },     /* luck */
    { 0, 0, 0 },     /* ballistics */
    { 20, 30, 40 },  /* eagle eye */
    { 10, 20, 30 },  /* necromancy */
    { 100, 250, 500 } /* estates */
};

/* The artifact bonuses heroes.cpp / heroes_base.cpp read for primary skills and move points
 * (artifact_info.cpp). Primary skill bonuses count every copy (isBonusCumulative, and the
 * cumulative SPELL_POWER_SKILL curse of the Broach of Shielding); mobility counts each
 * artifact type once. land/sea are move points / 100. */
typedef struct {
    int8_t attack, defense, power, knowledge;
    uint8_t land, sea;
} ArtBonus;

static const ArtBonus art_bonus[ART_COUNT] = {
    [ART_ULTIMATE_BOOK] = { 0, 0, 0, 12, 0, 0 },
    [ART_ULTIMATE_SWORD] = { 12, 0, 0, 0, 0, 0 },
    [ART_ULTIMATE_CLOAK] = { 0, 12, 0, 0, 0, 0 },
    [ART_ULTIMATE_WAND] = { 0, 0, 12, 0, 0, 0 },
    [ART_ULTIMATE_SHIELD] = { 6, 6, 0, 0, 0, 0 },
    [ART_ULTIMATE_STAFF] = { 0, 0, 6, 6, 0, 0 },
    [ART_ULTIMATE_CROWN] = { 4, 4, 4, 4, 0, 0 },
    [ART_ARCANE_NECKLACE] = { 0, 0, 4, 0, 0, 0 },
    [ART_CASTER_BRACELET] = { 0, 0, 2, 0, 0, 0 },
    [ART_MAGE_RING] = { 0, 0, 2, 0, 0, 0 },
    [ART_WITCHES_BROACH] = { 0, 0, 3, 0, 0, 0 },
    [ART_THUNDER_MACE] = { 1, 0, 0, 0, 0, 0 },
    [ART_ARMORED_GAUNTLETS] = { 0, 1, 0, 0, 0, 0 },
    [ART_DEFENDER_HELM] = { 0, 1, 0, 0, 0, 0 },
    [ART_GIANT_FLAIL] = { 1, 0, 0, 0, 0, 0 },
    [ART_STEALTH_SHIELD] = { 0, 2, 0, 0, 0, 0 },
    [ART_DRAGON_SWORD] = { 3, 0, 0, 0, 0, 0 },
    [ART_POWER_AXE] = { 2, 0, 0, 0, 0, 0 },
    [ART_DIVINE_BREASTPLATE] = { 0, 3, 0, 0, 0, 0 },
    [ART_MINOR_SCROLL] = { 0, 0, 0, 2, 0, 0 },
    [ART_MAJOR_SCROLL] = { 0, 0, 0, 3, 0, 0 },
    [ART_SUPERIOR_SCROLL] = { 0, 0, 0, 4, 0, 0 },
    [ART_FOREMOST_SCROLL] = { 0, 0, 0, 5, 0, 0 },
    [ART_NOMAD_BOOTS_MOBILITY] = { 0, 0, 0, 0, 6, 0 },
    [ART_TRAVELER_BOOTS_MOBILITY] = { 0, 0, 0, 0, 3, 0 },
    [ART_TRUE_COMPASS_MOBILITY] = { 0, 0, 0, 0, 5, 5 },
    [ART_SAILORS_ASTROLABE_MOBILITY] = { 0, 0, 0, 0, 0, 10 },
    [ART_SPIKED_HELM] = { 1, 1, 0, 0, 0, 0 },
    [ART_SPIKED_SHIELD] = { 2, 2, 0, 0, 0, 0 },
    [ART_WHITE_PEARL] = { 0, 0, 1, 1, 0, 0 },
    [ART_BLACK_PEARL] = { 0, 0, 2, 2, 0, 0 },
    [ART_ARM_MARTYR] = { 0, 0, 3, 0, 0, 0 },
    [ART_BREASTPLATE_ANDURAN] = { 0, 5, 0, 0, 0, 0 },
    [ART_BROACH_SHIELDING] = { 0, 0, -2, 0, 0, 0 },
    [ART_BATTLE_GARB] = { 5, 5, 5, 0, 0, 0 },
    [ART_HELMET_ANDURAN] = { 0, 0, 5, 0, 0, 0 },
    [ART_HOLY_HAMMER] = { 5, 0, 0, 0, 0, 0 },
    [ART_LEGENDARY_SCEPTER] = { 2, 2, 2, 2, 0, 0 },
    [ART_STAFF_WIZARDRY] = { 0, 0, 5, 0, 0, 0 },
    [ART_SWORD_BREAKER] = { 1, 4, 0, 0, 0, 0 },
    [ART_SWORD_ANDURAN] = { 5, 0, 0, 0, 0, 0 },
};

/* --- the pool --- */

unsigned hero_count(void)
{
    return HERO_COUNT;
}

const char *hero_name(unsigned id)
{
    return hero_names[id < HERO_COUNT ? id : HERO_UNKNOWN];
}

unsigned hero_race(unsigned id)
{
    if (id == HERO_UNKNOWN || id >= HERO_COUNT)
        return R_KNIGHT; /* fheroes2 fills unused slots with UNKNOWN knights */
    if (id < HERO_ROLAND)
        return (id - 1) / 9;
    return special_races[id - HERO_ROLAND];
}

int heropool_pick(const uint8_t *taken, unsigned race, uint32_t *seed)
{
    uint8_t cand[HERO_LAST_HIREABLE];
    unsigned pass, id, n = 0, m = 0, pick;

    if (race > R_NECROMANCER)
        race = R_NONE;
    for (pass = 0; pass < 3 && n == 0; pass++) {
        if (pass == 1 && race == R_NONE)
            continue;
        for (id = 1; id <= HERO_LAST_HIREABLE; id++) {
            if (taken[id] & HP_TAKEN)
                continue;
            if (pass == 0 && race != R_NONE && hero_race(id) != race)
                continue;
            if (pass < 2 && (taken[id] & HP_PORTRAIT_SHOWN))
                continue;
            cand[n++] = (uint8_t)id;
        }
    }
    if (n == 0)
        return -1;
    for (id = 0; id < n; id++) /* heroes not yet offered in a tavern */
        m += !(taken[cand[id]] & HP_RECRUIT);
    if (m == 0)
        return cand[rnd_range(seed, 0, n - 1)];
    pick = rnd_range(seed, 0, m - 1);
    for (id = 0; id < n; id++)
        if (!(taken[cand[id]] & HP_RECRUIT) && pick-- == 0)
            return cand[id];
    return -1; /* not reached */
}

int heropool_pick_mp2(const uint8_t *taken, const uint8_t *block76, unsigned race, uint32_t *seed)
{
    if (block76[17] && block76[18] + 1 <= HERO_JARKONAS && !(taken[block76[18] + 1] & HP_TAKEN))
        return block76[18] + 1;
    return heropool_pick(taken, race, seed);
}

unsigned hero_mp2_jail_race(const uint8_t *block76)
{
    return block76[60] <= R_NECROMANCER ? block76[60] : R_KNIGHT;
}

/* --- experience --- */

uint32_t hero_exp_for_level(unsigned level)
{
    static const uint32_t table[40] = {
        0, 1000, 2000, 3200, 4500, 6000, 7700, 9000, 11000, 13200, 15500, 18500, 22100, 26400,
        31600, 37800, 45300, 54200, 65000, 78000, 93600, 112300, 134700, 161600, 193900, 232700,
        279300, 335200, 402300, 482800, 579400, 695300, 834400, 1001300, 1201600, 1442000,
        1730500, 2076700, 2492100, 2990600
    };
    uint32_t prev, cur;
    unsigned l;

    if (level < 40)
        return table[level];
    /* l1 + round((l1 - l2) * 1.2 / 100) * 100. All values are multiples of 100 and the
     * product's fraction is a multiple of 0.2, so integer rounding gives the same result.
     * Saturates instead of wrapping. */
    prev = table[38];
    cur = table[39];
    for (l = 40; l <= level; l++) {
        uint32_t k = (cur - prev) / 100, step = (k * 12 + 5) / 10 * 100;
        prev = cur;
        cur = cur > UINT32_MAX - step ? UINT32_MAX : cur + step;
    }
    return cur;
}

unsigned hero_level_for_exp(uint32_t exp)
{
    unsigned lvl;

    for (lvl = 1; lvl < 255; lvl++)
        if (exp < hero_exp_for_level(lvl))
            return lvl;
    return 0;
}

/* --- skills and artifacts --- */

static const Faction *faction(unsigned race)
{
    return race <= R_NECROMANCER ? &factions[race] : NULL;
}

unsigned herostats_skill_level(const HeroStats *s, unsigned skill)
{
    int i;

    for (i = 0; i < HERO_SEC_SKILLS; i++)
        if (s->sec_skill[i] == skill && skill != SK_NONE)
            return s->sec_level[i];
    return SKL_NONE;
}

unsigned herostats_skill_value(const HeroStats *s, unsigned skill)
{
    unsigned l = herostats_skill_level(s, skill);

    return skill < SK_COUNT && l != SKL_NONE ? sec_values[skill][l - 1] : 0;
}

unsigned skill_value_at(unsigned skill, unsigned level)
{
    return skill > SK_NONE && skill < SK_COUNT && level >= SKL_BASIC && level <= SKL_EXPERT ? sec_values[skill][level - 1] : 0;
}

int artifact_primary_bonus(unsigned art, unsigned skill)
{
    const ArtBonus *b = &art_bonus[art < ART_COUNT ? art : 0];
    switch (skill) {
    case PS_ATTACK: return b->attack;
    case PS_DEFENSE: return b->defense;
    case PS_POWER: return b->power;
    case PS_KNOWLEDGE: return b->knowledge;
    default: return 0;
    }
}

static int sec_count(const HeroStats *s) /* SecSkills::Count */
{
    int i, n = 0;

    for (i = 0; i < HERO_SEC_SKILLS; i++)
        n += s->sec_skill[i] != SK_NONE && s->sec_level[i] != SKL_NONE;
    return n;
}

void herostats_add_skill(HeroStats *s, unsigned skill, unsigned level)
{
    int i;

    if (skill == SK_NONE || skill >= SK_COUNT || level == SKL_NONE || level > SKL_EXPERT)
        return;
    for (i = 0; i < HERO_SEC_SKILLS; i++)
        if (s->sec_skill[i] == skill) {
            s->sec_level[i] = (uint8_t)level;
            return;
        }
    for (i = 0; i < HERO_SEC_SKILLS; i++)
        if (s->sec_skill[i] == SK_NONE || s->sec_level[i] == SKL_NONE) {
            s->sec_skill[i] = (uint8_t)skill;
            s->sec_level[i] = (uint8_t)level;
            return;
        }
}

int herostats_has_artifact(const HeroStats *s, unsigned art)
{
    int i;

    for (i = 0; i < HERO_ARTIFACTS; i++)
        if (s->artifacts[i] == art)
            return 1;
    return 0;
}

int herostats_has_spell_book(const HeroStats *s)
{
    return herostats_has_artifact(s, ART_MAGIC_BOOK);
}

static void remove_artifact(HeroStats *s, unsigned art) /* BagArtifacts::RemoveArtifact */
{
    int i;

    for (i = 0; i < HERO_ARTIFACTS; i++)
        if (s->artifacts[i] == art) {
            s->artifacts[i] = ART_UNKNOWN;
            return;
        }
}

static int push_artifact(HeroStats *s, unsigned art) /* BagArtifacts::PushArtifact */
{
    int i;

    if (!artifact_is_valid(art) || (art == ART_MAGIC_BOOK && herostats_has_spell_book(s)))
        return 0;
    for (i = 0; i < HERO_ARTIFACTS && s->artifacts[i] != ART_UNKNOWN; i++)
        ;
    if (i == HERO_ARTIFACTS)
        return 0;
    if (art == ART_MAGIC_BOOK) { /* shift right up to the first hole, book goes first */
        memmove(s->artifacts + 1, s->artifacts, (size_t)i);
        i = 0;
    }
    s->artifacts[i] = (uint8_t)art;
    return 1;
}

int herostats_add_artifact(HeroStats *s, unsigned art)
{
    if (!push_artifact(s, art))
        return 0;
    /* assembleArtifactSetIfPossible: the only set is the Battle Garb of Anduran */
    while (herostats_has_artifact(s, ART_HELMET_ANDURAN) && herostats_has_artifact(s, ART_SWORD_ANDURAN)
           && herostats_has_artifact(s, ART_BREASTPLATE_ANDURAN)) {
        remove_artifact(s, ART_HELMET_ANDURAN);
        remove_artifact(s, ART_SWORD_ANDURAN);
        remove_artifact(s, ART_BREASTPLATE_ANDURAN);
        push_artifact(s, ART_BATTLE_GARB);
    }
    return 1;
}

static int art_sum(const HeroStats *s, int which) /* cumulative primary skill bonus */
{
    int i, sum = 0;

    for (i = 0; i < HERO_ARTIFACTS; i++) {
        const ArtBonus *b = &art_bonus[s->artifacts[i] < ART_COUNT ? s->artifacts[i] : 0];
        sum += which == 0 ? b->attack : which == 1 ? b->defense : which == 2 ? b->power : b->knowledge;
    }
    return sum;
}

static unsigned art_mobility(const HeroStats *s, int sea) /* per artifact type */
{
    unsigned sum = 0;
    int i, j;

    for (i = 0; i < HERO_ARTIFACTS; i++) {
        unsigned a = s->artifacts[i] < ART_COUNT ? s->artifacts[i] : 0;
        for (j = 0; j < i && s->artifacts[j] != a; j++)
            ;
        if (j == i)
            sum += 100u * (sea ? art_bonus[a].sea : art_bonus[a].land);
    }
    return sum;
}

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

int herostats_attack(const HeroStats *s) { return clamp(s->attack + art_sum(s, 0), 0, 255); }
int herostats_defense(const HeroStats *s) { return clamp(s->defense + art_sum(s, 1), 0, 255); }
int herostats_power(const HeroStats *s) { return clamp(s->power + art_sum(s, 2), 1, 255); }
int herostats_knowledge(const HeroStats *s) { return clamp(s->knowledge + art_sum(s, 3), 0, 255); }

unsigned herostats_max_spell_points(const HeroStats *s)
{
    return 10u * (unsigned)herostats_knowledge(s);
}

/* --- move points --- */

/* Heroes::_updateMovementPoints */
static unsigned skill_move_bonus(const HeroStats *s, unsigned mp, unsigned skill)
{
    unsigned v;

    if (herostats_skill_level(s, skill) == SKL_NONE)
        return mp;
    v = herostats_skill_value(s, skill);
    if (v == 33)
        return mp * 4 / 3;
    if (v == 66)
        return mp * 5 / 3;
    return mp + v * mp / 100;
}

unsigned herostats_max_move_points_ex(const HeroStats *s, int on_water, unsigned lighthouses)
{
    static const uint16_t by_speed[SPD_ULTRAFAST + 1] = { 0, 0, 1000, 1100, 1200, 1300, 1400, 1500 };
    unsigned mp, spd;

    if (on_water) {
        mp = skill_move_bonus(s, 1500, SK_NAVIGATION);
        mp += art_mobility(s, 1);
        mp += 500 * lighthouses;
    } else {
        spd = army_slowest_speed(&s->army);
        mp = spd <= SPD_ULTRAFAST ? by_speed[spd] : 0; /* other speeds: fheroes2 asserts, 0 */
        mp = skill_move_bonus(s, mp, SK_LOGISTICS);
        mp += art_mobility(s, 0);
        if (s->visited_stables)
            mp += 400; /* GameStatic::getMovementPointBonus(OBJ_STABLES) */
    }
    return mp;
}

unsigned herostats_max_move_points(const HeroStats *s, int on_water)
{
    return herostats_max_move_points_ex(s, on_water, 0);
}

/* --- level-ups --- */

/* Rand::Queue::Get: weighted choice, zero weights left out. -1 if all weights are 0. */
static int weighted(const uint8_t *weight, unsigned n, uint32_t *seed)
{
    unsigned i, sum = 0, r;

    for (i = 0; i < n; i++)
        sum += weight[i];
    if (sum == 0)
        return -1;
    r = rnd_range(seed, 0, sum - 1);
    for (i = 0; i < n; i++) {
        if (r < weight[i])
            return (int)i;
        r -= weight[i];
    }
    return -1; /* not reached */
}

/* Skill::Primary::LevelUp with the hero's current level. */
static int level_up_primary(HeroStats *s, uint32_t *seed)
{
    const Faction *f = faction(s->race);
    int r;

    if (!f)
        return PS_NONE;
    r = weighted(f->boundary > s->level ? f->weight_low : f->weight_high, 4, seed);
    switch (r) {
    case 0: s->attack++; break;
    case 1: s->defense++; break;
    case 2: s->power++; break;
    case 3: s->knowledge++; break;
    default: return PS_NONE;
    }
    return PS_ATTACK + r;
}

/* SecondaryPriorityFromRace: weighted pick among SK_PATHFINDING..SK_ESTATES not blacklisted. */
static unsigned pick_secondary(const Faction *f, const uint8_t *black, uint32_t *seed)
{
    uint8_t w[SK_COUNT];
    unsigned k;
    int r;

    for (k = 0; k < SK_COUNT; k++)
        w[k] = black[k] ? 0 : f->sec_weight[k];
    r = weighted(w, SK_COUNT, seed);
    return r < 0 ? SK_NONE : (unsigned)r;
}

/* Heroes::_levelUpSecondarySkill: SecSkills::FindSkillsForLevelUp, then the choice between the
 * two offers. Autoselect (choose NULL: the computer players, and every level-up made while a
 * hero is created) is a coin toss; otherwise choose picks (Dialog::LevelUpSelectSkill). The
 * coin is tossed either way, so a choice made by the player does not shift the random
 * numbers that follow. */
static void level_up_secondary(HeroStats *s, unsigned primary, uint32_t *seed, HeroSkillChoice choose, void *user)
{
    const Faction *f = faction(s->race);
    uint8_t black[SK_COUNT];
    unsigned k, first, second, chosen, total = 0;
    int i;

    if (!f)
        return;
    memset(black, 0, sizeof black);
    black[SK_NONE] = 1;
    for (i = 0; i < HERO_SEC_SKILLS; i++) {
        if (s->sec_skill[i] < SK_COUNT && s->sec_level[i] == SKL_EXPERT)
            black[s->sec_skill[i]] = 1;
        if (s->sec_skill[i] != SK_NONE && s->sec_level[i] != SKL_NONE)
            total += s->sec_level[i]; /* SecSkills::GetTotalLevel */
    }
    if (sec_count(s) >= HERO_SEC_SKILLS)
        for (k = SK_PATHFINDING; k < SK_COUNT; k++)
            if (herostats_skill_level(s, k) == SKL_NONE)
                black[k] = 1;
    /* Wisdom is offered to the magic races at least every third level-up. */
    if (s->race >= R_SORCERESS && total % 3 == 0 && !black[SK_WISDOM])
        first = SK_WISDOM;
    else
        first = pick_secondary(f, black, seed);
    if (first == SK_NONE) {
        if (choose) /* DialogPrimaryOnly */
            choose(user, s, primary, SK_NONE, SK_NONE);
        return;
    }
    black[first] = 1;
    second = pick_secondary(f, black, seed);
    chosen = second == SK_NONE ? first : rnd_range(seed, 0, 1) ? first : second;
    if (choose) {
        unsigned c = choose(user, s, primary, first, second);
        if (c == first || (c == second && second != SK_NONE))
            chosen = c;
    }
    herostats_add_skill(s, chosen, herostats_skill_level(s, chosen) + 1);
}

/* Heroes::_levelUp(skipSecondary, autoselect) */
static void level_up(HeroStats *s, int skip_secondary, uint32_t *seed, HeroSkillChoice choose, void *user)
{
    unsigned p = (unsigned)level_up_primary(s, seed);
    if (!skip_secondary)
        level_up_secondary(s, p, seed, choose, user);
}

void herostats_add_experience_choose(HeroStats *s, uint32_t amount, uint32_t *seed, HeroSkillChoice choose, void *user)
{
    uint32_t total = s->experience + amount < s->experience ? UINT32_MAX : s->experience + amount;
    unsigned old_level = hero_level_for_exp(s->experience), new_level = hero_level_for_exp(total), l;

    for (l = old_level; l + 1 < new_level; l++) {
        s->experience = hero_exp_for_level(l);
        s->level = (uint8_t)hero_level_for_exp(s->experience);
        level_up(s, 0, seed, choose, user);
    }
    s->experience = total;
    s->level = (uint8_t)new_level;
    if (new_level > old_level)
        level_up(s, 0, seed, choose, user);
}

void herostats_add_experience(HeroStats *s, uint32_t amount, uint32_t *seed)
{
    herostats_add_experience_choose(s, amount, seed, NULL, NULL);
}

/* --- creating heroes --- */

/* HeroBase::LoadDefaults(HEROES, race) after SpellBookDeactivate: primary skills, and the
 * Magic Book with the initial spell for the races that have one. */
static void load_defaults(HeroStats *s)
{
    const Faction *f = faction(s->race);

    remove_artifact(s, ART_MAGIC_BOOK);
    memset(s->spells, 0, sizeof s->spells);
    if (!f)
        return;
    s->attack = f->primary[0];
    s->defense = f->primary[1];
    s->power = f->primary[2];
    s->knowledge = f->primary[3];
    if (f->spell) {
        push_artifact(s, ART_MAGIC_BOOK);
        s->spells[f->spell / 32] |= 1ul << (f->spell % 32);
    }
}

/* Skill::SecSkills(race) */
static void default_skills(HeroStats *s)
{
    const Faction *f = faction(s->race);
    int i;

    memset(s->sec_skill, 0, sizeof s->sec_skill);
    memset(s->sec_level, 0, sizeof s->sec_level);
    if (!f)
        return;
    for (i = 0; i < 14; i++)
        if (f->sec_init[sec_init_order[i]])
            herostats_add_skill(s, sec_init_order[i], f->sec_init[sec_init_order[i]]);
}

void herostats_new(HeroStats *s, unsigned hero_id, uint32_t *seed)
{
    memset(s, 0, sizeof *s);
    if (hero_id >= HERO_COUNT)
        hero_id = HERO_UNKNOWN;
    s->id = (uint8_t)hero_id;
    s->portrait = (uint8_t)hero_id;
    s->race = (uint8_t)hero_race(hero_id);
    strncpy(s->name, hero_name(hero_id), sizeof s->name - 1);
    load_defaults(s);
    s->experience = rnd_range(seed, 40, 90); /* Heroes::_getStartingXp */
    s->level = (uint8_t)hero_level_for_exp(s->experience);
    default_skills(s);
    army_hero_default(&s->army, s->race, seed);
    s->spell_points = (uint16_t)herostats_max_spell_points(s);
    if (hero_id >= HERO_ROLAND && hero_id <= HERO_JARKONAS) {
        /* AllHeroes::Init: the campaign and Price of Loyalty heroes start 5000 points ahead.
         * Spell points stay as set by the constructor, as in fheroes2. */
        herostats_add_experience(s, 5000, seed);
    }
}

void herostats_from_mp2(HeroStats *s, const uint8_t *b, unsigned race, int in_jail, uint32_t *seed)
{
    int custom_skills, i;
    unsigned lvl;

    s->modes = in_jail ? HM_JAIL : 0;
    s->patrol_radius = 0;
    if (race <= R_NECROMANCER && s->race != race) {
        s->modes |= HM_CUSTOM;
        s->race = (uint8_t)race;
    }
    load_defaults(s);
    default_skills(s);
    army_hero_default(&s->army, s->race, seed);

    if (b[1]) { /* custom army: 5 monster bytes (MP2 ids count from 0), 5 LE16 counts */
        army_clear(&s->army);
        for (i = 0; i < ARMY_SLOTS; i++) {
            Troop t;
            t.monster = (uint8_t)(b[2 + i] + 1 < MON_COUNT ? b[2 + i] + 1 : MON_UNKNOWN);
            t.count = (uint16_t)(b[7 + 2 * i] | b[8 + 2 * i] << 8);
            if (troop_is_valid(&t))
                s->army.t[i] = t;
        }
        if (army_is_empty(&s->army))
            army_hero_minimal(&s->army, s->race);
    }
    if (b[17]) { /* custom portrait */
        s->modes |= HM_CUSTOM;
        s->portrait = (uint8_t)(b[18] + 1 < HERO_COUNT ? b[18] + 1 : s->id);
    }
    for (i = 0; i < 3; i++) { /* artifacts, MP2 ids count from 0 */
        unsigned a = b[19 + i] + 1u;
        if (a == ART_MAGIC_BOOK && herostats_has_spell_book(s))
            continue;
        herostats_add_artifact(s, a < ART_COUNT ? a : ART_UNKNOWN);
    }
    s->experience = (uint32_t)b[23] | (uint32_t)b[24] << 8 | (uint32_t)b[25] << 16 | (uint32_t)b[26] << 24;

    custom_skills = b[27] != 0;
    if (custom_skills) {
        s->modes |= HM_CUSTOM;
        memset(s->sec_skill, 0, sizeof s->sec_skill);
        memset(s->sec_level, 0, sizeof s->sec_level);
        for (i = 0; i < 8; i++) {
            unsigned sk = b[28 + i] + 1u, l = b[36 + i];
            if (sk >= SK_COUNT)
                sk = SK_NONE;
            if (l > SKL_EXPERT)
                l = SKL_NONE;
            /* The original editor allows repeated skills: keep the highest level. */
            if (sk != SK_NONE && l != SKL_NONE && herostats_skill_level(s, sk) < l)
                herostats_add_skill(s, sk, l);
        }
    }
    if (b[45] && b[46]) { /* custom name, 13 bytes; an empty one is ignored */
        memcpy(s->name, b + 46, 13);
        s->name[13] = 0;
        s->modes |= HM_CUSTOM;
    }
    if (b[59]) {
        s->modes |= HM_PATROL;
        s->patrol_radius = b[60];
    }

    /* Level-ups for the experience, all at the final level (as GetLevel() is constant during
     * the loop in fheroes2); secondary skills only when the map did not set them. */
    lvl = hero_level_for_exp(s->experience);
    s->level = (uint8_t)lvl;
    if (lvl > 1) {
        s->modes |= HM_CUSTOM;
        for (i = 1; i < (int)lvl; i++)
            level_up(s, custom_skills, seed, NULL, NULL);
    }
    s->spell_points = (uint16_t)herostats_max_spell_points(s);
}
