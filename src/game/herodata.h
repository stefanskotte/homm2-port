/* Heroes beyond their place on the map: the pool of original heroes and each hero's skills,
 * experience, artifacts and army. Ported from fheroes2 (GPL-2.0-or-later): heroes/heroes.cpp
 * (Heroes enum and names, the constructor, LoadFromMP2, GetMaxMovePoints, experience levels,
 * level-ups, AllHeroes::Init / GetHeroForHire), heroes/skill.cpp and game/game_static.cpp
 * (race tables, secondary skill values), heroes/heroes_base.cpp and resource/artifact*.cpp
 * (the artifact bag and the artifact bonuses that skills and move points use).
 *
 * Random choices (starting experience, army, level-up skills) are drawn from a caller-owned
 * rnd.h seed. fheroes2 derives level-up choices from a hash of the map seed and the hero's
 * stats; the choices and their weights are the same, the sequence is not. */
#ifndef H2_HERODATA_H
#define H2_HERODATA_H

#include <stdint.h>

#include "army.h"

/* Hero ids, in fheroes2 Heroes enum order. The id is also the portrait index (MP2 portrait
 * byte + 1; PORTxxxx.ICN numbering is id - 1). */
enum {
    HERO_UNKNOWN,
    /* knights */
    HERO_LORDKILBURN, HERO_SIRGALLANTH, HERO_ECTOR, HERO_GVENNETH, HERO_TYRO, HERO_AMBROSE,
    HERO_RUBY, HERO_MAXIMUS, HERO_DIMITRY,
    /* barbarians */
    HERO_THUNDAX, HERO_FINEOUS, HERO_JOJOSH, HERO_CRAGHACK, HERO_JEZEBEL, HERO_JACLYN, HERO_ERGON,
    HERO_TSABU, HERO_ATLAS,
    /* sorceresses */
    HERO_ASTRA, HERO_NATASHA, HERO_TROYAN, HERO_VATAWNA, HERO_REBECCA, HERO_GEM, HERO_ARIEL,
    HERO_CARLAWN, HERO_LUNA,
    /* warlocks */
    HERO_ARIE, HERO_ALAMAR, HERO_VESPER, HERO_CRODO, HERO_BAROK, HERO_KASTORE, HERO_AGAR,
    HERO_FALAGAR, HERO_WRATHMONT,
    /* wizards */
    HERO_MYRA, HERO_FLINT, HERO_DAWN, HERO_HALON, HERO_MYRINI, HERO_WILFREY, HERO_SARAKIN,
    HERO_KALINDRA, HERO_MANDIGAL,
    /* necromancers */
    HERO_ZOM, HERO_DARLANA, HERO_ZAM, HERO_RANLOO, HERO_CHARITY, HERO_RIALDO, HERO_ROXANA,
    HERO_SANDRO, HERO_CELIA,
    /* The Succession Wars campaign */
    HERO_ROLAND, HERO_CORLAGON, HERO_ELIZA, HERO_ARCHIBALD, HERO_HALTON, HERO_BRAX,
    /* The Price of Loyalty */
    HERO_SOLMYR, HERO_DAINWIN, HERO_MOG, HERO_UNCLEIVAN, HERO_JOSEPH, HERO_GALLAVANT,
    HERO_ELDERIAN, HERO_CEALLACH, HERO_DRAKONIA, HERO_MARTINE, HERO_JARKONAS,
    HERO_DEBUG, /* fheroes2's development hero, never on a map */
    HERO_COUNT
};
#define HERO_LAST_HIREABLE HERO_CELIA /* only these are offered for hire */

/* Skill::Secondary ids (0 = none) and levels. */
enum {
    SK_NONE, SK_PATHFINDING, SK_ARCHERY, SK_LOGISTICS, SK_SCOUTING, SK_DIPLOMACY, SK_NAVIGATION,
    SK_LEADERSHIP, SK_WISDOM, SK_MYSTICISM, SK_LUCK, SK_BALLISTICS, SK_EAGLE_EYE, SK_NECROMANCY,
    SK_ESTATES, SK_COUNT
};
enum { SKL_NONE, SKL_BASIC, SKL_ADVANCED, SKL_EXPERT };
/* Skill::Primary ids, as hero_level_up reports them. */
enum { PS_NONE, PS_ATTACK, PS_DEFENSE, PS_POWER, PS_KNOWLEDGE };

/* fheroes2 Artifact ids. MP2 files count from ULTIMATE_BOOK = 0, i.e. id - 1. */
enum {
    ART_UNKNOWN,
    ART_ULTIMATE_BOOK, ART_ULTIMATE_SWORD, ART_ULTIMATE_CLOAK, ART_ULTIMATE_WAND,
    ART_ULTIMATE_SHIELD, ART_ULTIMATE_STAFF, ART_ULTIMATE_CROWN, ART_GOLDEN_GOOSE,
    ART_ARCANE_NECKLACE, ART_CASTER_BRACELET, ART_MAGE_RING, ART_WITCHES_BROACH, ART_MEDAL_VALOR,
    ART_MEDAL_COURAGE, ART_MEDAL_HONOR, ART_MEDAL_DISTINCTION, ART_FIZBIN_MISFORTUNE,
    ART_THUNDER_MACE, ART_ARMORED_GAUNTLETS, ART_DEFENDER_HELM, ART_GIANT_FLAIL, ART_BALLISTA,
    ART_STEALTH_SHIELD, ART_DRAGON_SWORD, ART_POWER_AXE, ART_DIVINE_BREASTPLATE, ART_MINOR_SCROLL,
    ART_MAJOR_SCROLL, ART_SUPERIOR_SCROLL, ART_FOREMOST_SCROLL, ART_ENDLESS_SACK_GOLD,
    ART_ENDLESS_BAG_GOLD, ART_ENDLESS_PURSE_GOLD, ART_NOMAD_BOOTS_MOBILITY,
    ART_TRAVELER_BOOTS_MOBILITY, ART_RABBIT_FOOT, ART_GOLDEN_HORSESHOE, ART_GAMBLER_LUCKY_COIN,
    ART_FOUR_LEAF_CLOVER, ART_TRUE_COMPASS_MOBILITY, ART_SAILORS_ASTROLABE_MOBILITY, ART_EVIL_EYE,
    ART_ENCHANTED_HOURGLASS, ART_GOLD_WATCH, ART_SKULLCAP, ART_ICE_CLOAK, ART_FIRE_CLOAK,
    ART_LIGHTNING_HELM, ART_EVERCOLD_ICICLE, ART_EVERHOT_LAVA_ROCK, ART_LIGHTNING_ROD,
    ART_SNAKE_RING, ART_ANKH, ART_BOOK_ELEMENTS, ART_ELEMENTAL_RING, ART_HOLY_PENDANT,
    ART_PENDANT_FREE_WILL, ART_PENDANT_LIFE, ART_SERENITY_PENDANT, ART_SEEING_EYE_PENDANT,
    ART_KINETIC_PENDANT, ART_PENDANT_DEATH, ART_WAND_NEGATION, ART_GOLDEN_BOW, ART_TELESCOPE,
    ART_STATESMAN_QUILL, ART_WIZARD_HAT, ART_POWER_RING, ART_AMMO_CART, ART_TAX_LIEN,
    ART_HIDEOUS_MASK, ART_ENDLESS_POUCH_SULFUR, ART_ENDLESS_VIAL_MERCURY, ART_ENDLESS_POUCH_GEMS,
    ART_ENDLESS_CORD_WOOD, ART_ENDLESS_CART_ORE, ART_ENDLESS_POUCH_CRYSTAL, ART_SPIKED_HELM,
    ART_SPIKED_SHIELD, ART_WHITE_PEARL, ART_BLACK_PEARL, ART_MAGIC_BOOK,
    ART_EDITOR_ANY_ULTIMATE_ARTIFACT, ART_UNUSED_84, ART_UNUSED_85, ART_UNUSED_86,
    /* The Price of Loyalty */
    ART_SPELL_SCROLL, ART_ARM_MARTYR, ART_BREASTPLATE_ANDURAN, ART_BROACH_SHIELDING,
    ART_BATTLE_GARB, ART_CRYSTAL_BALL, ART_HEART_FIRE, ART_HEART_ICE, ART_HELMET_ANDURAN,
    ART_HOLY_HAMMER, ART_LEGENDARY_SCEPTER, ART_MASTHEAD, ART_SPHERE_NEGATION, ART_STAFF_WIZARDRY,
    ART_SWORD_BREAKER, ART_SWORD_ANDURAN, ART_SPADE_NECROMANCY,
    ART_COUNT
};
/* Artifact::isValid */
static inline int artifact_is_valid(unsigned a)
{
    return a > ART_UNKNOWN && a < ART_COUNT && a != ART_EDITOR_ANY_ULTIMATE_ARTIFACT
           && (a < ART_UNUSED_84 || a > ART_UNUSED_86);
}

#define HERO_SEC_SKILLS 8  /* Heroes::maxNumOfSecSkills */
#define HERO_ARTIFACTS 14  /* BagArtifacts::maxCapacity; the Magic Book is kept in slot 0 */
#define HERO_SPELL_WORDS 3 /* spell book bitset: fheroes2 Spell ids 0..95 */
#define HERO_MP2_BLOCK 76  /* MP2::MP2_HEROES_STRUCTURE_SIZE */

/* HeroStats.modes: fheroes2 Heroes modes kept here; HM_GROUPED: the army's combat formation
 * is grouped (Army::isSpreadFormation false). */
enum { HM_CUSTOM = 0x01, HM_PATROL = 0x02, HM_JAIL = 0x04, HM_GROUPED = 0x08 };

typedef struct {
    uint8_t id;        /* HERO_* */
    uint8_t portrait;  /* HERO_* whose portrait is shown */
    uint8_t race;      /* R_* */
    uint8_t modes;     /* HM_* */
    uint8_t attack, defense, power, knowledge; /* the hero's own, without artifacts */
    uint8_t level;     /* hero_level_for_exp(experience), kept up to date */
    uint8_t patrol_radius; /* HM_PATROL: tiles around the start position (the caller's x, y) */
    uint8_t visited_stables; /* Stables visited this week: +400 land move points */
    uint32_t experience;
    uint16_t spell_points;
    uint8_t sec_skill[HERO_SEC_SKILLS]; /* SK_*; a slot with SK_NONE or SKL_NONE is free */
    uint8_t sec_level[HERO_SEC_SKILLS]; /* SKL_* */
    uint8_t artifacts[HERO_ARTIFACTS];  /* ART_*, ART_UNKNOWN = empty slot */
    uint32_t spells[HERO_SPELL_WORDS];  /* bit n: fheroes2 Spell id n in the spell book */
    Army army;
    char name[14];     /* default or custom name, NUL-terminated */
} HeroStats;

/* --- the hero pool --- */

unsigned hero_count(void);              /* HERO_COUNT: ids 0 (unknown) .. HERO_DEBUG */
const char *hero_name(unsigned id);     /* default English name ("Unknown" if out of range) */
unsigned hero_race(unsigned id);        /* R_*, the race fheroes2 AllHeroes::Init gives it */

/* taken[] flags per hero id for heropool_pick. */
enum {
    HP_TAKEN = 0x01,          /* hired, imprisoned or on the map: not available */
    HP_PORTRAIT_SHOWN = 0x02, /* a customised hero shows this hero's portrait: avoid if possible */
    HP_RECRUIT = 0x04         /* offered for hire in some tavern already: avoid if possible */
};
/* AllHeroes::GetHeroForHire(race): a random available hero among ids 1..HERO_LAST_HIREABLE,
 * preferring (1) the race, avoiding HP_PORTRAIT_SHOWN, (2) any race, avoiding
 * HP_PORTRAIT_SHOWN, (3) any race; within the chosen set heroes without HP_RECRUIT are
 * preferred. race outside R_KNIGHT..R_NECROMANCER means any race. taken[] is indexed by hero
 * id (HERO_COUNT entries); a hero is available when bit HP_TAKEN is clear. -1 if none. */
int heropool_pick(const uint8_t *taken, unsigned race, uint32_t *seed);

/* The hero World::LoadMapMP2 assigns to a map hero / jail info block: the hero of the custom
 * portrait (block bytes 17, 18) if that hero is available, else heropool_pick(race). For a
 * Succession Wars (.MP2) map mark HERO_SOLMYR..HERO_JARKONAS HP_TAKEN: fheroes2 only creates
 * the Price of Loyalty heroes for Price of Loyalty maps. */
int heropool_pick_mp2(const uint8_t *taken, const uint8_t *block76, unsigned race, uint32_t *seed);
/* Race of a jailed hero: block byte 60 (R_KNIGHT if invalid). */
unsigned hero_mp2_jail_race(const uint8_t *block76);

/* --- experience --- */

unsigned hero_level_for_exp(uint32_t exp);   /* Heroes::GetLevelFromExperience (1..) */
uint32_t hero_exp_for_level(unsigned level); /* Heroes::GetExperienceFromLevel: exp needed to leave level */

/* --- one hero --- */

/* A hero as fheroes2 creates it (Heroes::Heroes(id, race), and for the campaign and Price of
 * Loyalty heroes the extra 5000 experience of AllHeroes::Init): race defaults for primary and
 * secondary skills, Magic Book with the race's initial spell for the magic races, 40..90
 * experience, the default army, full spell points. HERO_DEBUG gets no debug extras. */
void herostats_new(HeroStats *s, unsigned hero_id, uint32_t *seed);

/* Heroes::LoadFromMP2 on a hero made by herostats_new (pick it with heropool_pick_mp2): the
 * hero takes race (the colour/race of the map sprite for a map hero, hero_mp2_jail_race for a
 * jailed one), then the block's custom army, portrait, artifacts, experience, secondary
 * skills, name and patrol; levels gained from the experience are applied (primary skills,
 * and secondary skills unless the block sets them). Spell points are set to the maximum. */
void herostats_from_mp2(HeroStats *s, const uint8_t *block76, unsigned race, int in_jail, uint32_t *seed);

/* Heroes::GetMaxMovePoints. Land: 1000..1500 by the slowest troop (VERYSLOW..ULTRAFAST; 0
 * with no troops), Logistics, Nomad Boots / Traveler's Boots / True Compass, Stables. Water:
 * 1500, Navigation, True Compass / Sailor's Astrolabe, and 500 per lighthouse the hero's
 * kingdom owns (the _ex variant; the plain one assumes none). */
unsigned herostats_max_move_points(const HeroStats *s, int on_water);
unsigned herostats_max_move_points_ex(const HeroStats *s, int on_water, unsigned lighthouses);

/* Primary skills with artifact bonuses (Heroes::GetAttack etc.; castle bonuses not included). */
int herostats_attack(const HeroStats *s);
int herostats_defense(const HeroStats *s);
int herostats_power(const HeroStats *s);
int herostats_knowledge(const HeroStats *s);
unsigned herostats_max_spell_points(const HeroStats *s); /* 10 * knowledge */

unsigned herostats_skill_level(const HeroStats *s, unsigned skill); /* SKL_* */
unsigned herostats_skill_value(const HeroStats *s, unsigned skill); /* GetSecondarySkillValue */
/* SecSkills::AddSkill: set the skill's level, in its slot or the first free one. */
void herostats_add_skill(HeroStats *s, unsigned skill, unsigned level);

int herostats_has_artifact(const HeroStats *s, unsigned art);
int herostats_has_spell_book(const HeroStats *s);
/* Heroes::PickupArtifact (bag part): 0 if invalid, a second Magic Book, or the bag is full.
 * Assembles the Battle Garb from its three parts. */
int herostats_add_artifact(HeroStats *s, unsigned art);

/* Heroes::IncreaseExperience(amount, autoselect = true): level-ups with random skill choices. */
void herostats_add_experience(HeroStats *s, uint32_t amount, uint32_t *seed);
/* The same with autoselect = false: at each level-up, after the primary skill went up, choose
 * gets the skill raised (PS_*) and the secondary skills offered (SK_*, SK_NONE for none; sec2 is
 * SK_NONE when only one is offered) and returns the one to learn (Dialog::LevelUpSelectSkill;
 * anything else: the random pick). The random numbers drawn are the same as without choose. */
typedef unsigned (*HeroSkillChoice)(void *user, const HeroStats *s, unsigned primary, unsigned sec1, unsigned sec2);
void herostats_add_experience_choose(HeroStats *s, uint32_t amount, uint32_t *seed, HeroSkillChoice choose, void *user);

/* Skill::Secondary::GetValue of a skill at a level (0 for none). */
unsigned skill_value_at(unsigned skill, unsigned level);
/* The bonus one artifact gives to a primary skill (PS_*), as herostats_attack etc. add it. */
int artifact_primary_bonus(unsigned art, unsigned skill);

#endif
