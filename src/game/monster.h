/* The monster (creature) table, ported from fheroes2 (GPL-2.0-or-later): Monster::MonsterType
 * (monster/monster.h), the battle and general stats and abilities of monster/monster_info.cpp,
 * and Monster::GetUpgrade / GetRandomUnitLevel / GetRNDSize / Rand / GetMonsterStrength
 * (monster/monster.cpp).
 *
 * fheroes2 computes a monster's base strength in double precision (getMonsterBaseStrength);
 * the table holds it precomputed, times 100, rounded. Strength with attack/defense is then
 * base * (1 + attack/10 + defense/20) in integers. */
#ifndef H2_MONSTER_H
#define H2_MONSTER_H

#include <stdint.h>

#include "../conv/mp2.h"
#include "gamedefs.h" /* R_*, C_* */

/* Monster ids, in fheroes2 Monster::MonsterType order. MP2 files and the MONS32 icons count
 * from PEASANT = 0, i.e. id - 1. */
enum {
    MON_UNKNOWN,
    MON_PEASANT, MON_ARCHER, MON_RANGER, MON_PIKEMAN, MON_VETERAN_PIKEMAN, MON_SWORDSMAN,
    MON_MASTER_SWORDSMAN, MON_CAVALRY, MON_CHAMPION, MON_PALADIN, MON_CRUSADER,
    MON_GOBLIN, MON_ORC, MON_ORC_CHIEF, MON_WOLF, MON_OGRE, MON_OGRE_LORD, MON_TROLL,
    MON_WAR_TROLL, MON_CYCLOPS,
    MON_SPRITE, MON_DWARF, MON_BATTLE_DWARF, MON_ELF, MON_GRAND_ELF, MON_DRUID,
    MON_GREATER_DRUID, MON_UNICORN, MON_PHOENIX,
    MON_CENTAUR, MON_GARGOYLE, MON_GRIFFIN, MON_MINOTAUR, MON_MINOTAUR_KING, MON_HYDRA,
    MON_GREEN_DRAGON, MON_RED_DRAGON, MON_BLACK_DRAGON,
    MON_HALFLING, MON_BOAR, MON_IRON_GOLEM, MON_STEEL_GOLEM, MON_ROC, MON_MAGE, MON_ARCHMAGE,
    MON_GIANT, MON_TITAN,
    MON_SKELETON, MON_ZOMBIE, MON_MUTANT_ZOMBIE, MON_MUMMY, MON_ROYAL_MUMMY, MON_VAMPIRE,
    MON_VAMPIRE_LORD, MON_LICH, MON_POWER_LICH, MON_BONE_DRAGON,
    /* neutral, then the four Price of Loyalty elementals */
    MON_ROGUE, MON_NOMAD, MON_GHOST, MON_GENIE, MON_MEDUSA,
    MON_EARTH_ELEMENT, MON_AIR_ELEMENT, MON_FIRE_ELEMENT, MON_WATER_ELEMENT,
    /* pseudo monsters: random placeholders on the map, resolved at load */
    MON_RANDOM_MONSTER, MON_RANDOM_MONSTER_LEVEL_1, MON_RANDOM_MONSTER_LEVEL_2,
    MON_RANDOM_MONSTER_LEVEL_3, MON_RANDOM_MONSTER_LEVEL_4,
    MON_COUNT
};

/* fheroes2 Speed values. */
enum {
    SPD_STANDING, SPD_CRAWLING, SPD_VERYSLOW, SPD_SLOW, SPD_AVERAGE, SPD_FAST, SPD_VERYFAST,
    SPD_ULTRAFAST, SPD_BLAZING, SPD_INSTANT
};

/* Resources other than gold, for MonsterInfo.res (fheroes2 Cost order). */
enum { RES_NONE, RES_WOOD, RES_MERCURY, RES_ORE, RES_SULFUR, RES_CRYSTAL, RES_GEMS };

/* fheroes2 MonsterAbilityType as flag bits: bit (type - 1). */
#define MF_DOUBLE_HEX_SIZE                 (1ul << 0)
#define MF_FLYING                          (1ul << 1)
#define MF_DRAGON                          (1ul << 2)
#define MF_EARTH_CREATURE                  (1ul << 3)
#define MF_AIR_CREATURE                    (1ul << 4)
#define MF_FIRE_CREATURE                   (1ul << 5)
#define MF_WATER_CREATURE                  (1ul << 6)
#define MF_UNDEAD                          (1ul << 7)
#define MF_ELEMENTAL                       (1ul << 8)
#define MF_DOUBLE_SHOOTING                 (1ul << 9)
#define MF_DOUBLE_MELEE_ATTACK             (1ul << 10)
#define MF_DOUBLE_DAMAGE_TO_UNDEAD         (1ul << 11)
#define MF_MAGIC_RESISTANCE                (1ul << 12) /* percentage in magic_resist */
#define MF_MIND_SPELL_IMMUNITY             (1ul << 13)
#define MF_ELEMENTAL_SPELL_IMMUNITY        (1ul << 14)
#define MF_FIRE_SPELL_IMMUNITY             (1ul << 15)
#define MF_COLD_SPELL_IMMUNITY             (1ul << 16)
#define MF_IMMUNE_TO_CERTAIN_SPELL         (1ul << 17) /* which spells: see monster.c */
#define MF_ELEMENTAL_SPELL_DAMAGE_REDUCTION (1ul << 18) /* 50% */
#define MF_CERTAIN_SPELL_DAMAGE_REDUCTION  (1ul << 19) /* 50% Armageddon (golems) */
#define MF_SPELL_CASTER                    (1ul << 20) /* spell_chance % to cast spell */
#define MF_HP_REGENERATION                 (1ul << 21)
#define MF_TWO_CELL_MELEE_ATTACK           (1ul << 22)
#define MF_UNLIMITED_RETALIATION           (1ul << 23)
#define MF_ALL_ADJACENT_CELL_MELEE_ATTACK  (1ul << 24)
#define MF_NO_MELEE_PENALTY                (1ul << 25)
#define MF_NO_ENEMY_RETALIATION            (1ul << 26)
#define MF_HP_DRAIN                        (1ul << 27)
#define MF_AREA_SHOT                       (1ul << 28)
#define MF_MORAL_DECREMENT                 (1ul << 29) /* by 1 (Bone Dragon) */
#define MF_ENEMY_HALVING                   (1ul << 30) /* 10% (Genie) */
#define MF_SOUL_EATER                      (1ul << 31)

/* fheroes2 MonsterWeaknessType as flag bits: bit (type - 1). */
#define MW_DOUBLE_DAMAGE_FROM_EARTH_CREATURES (1u << 0)
#define MW_DOUBLE_DAMAGE_FROM_AIR_CREATURES   (1u << 1)
#define MW_DOUBLE_DAMAGE_FROM_FIRE_CREATURES  (1u << 2)
#define MW_DOUBLE_DAMAGE_FROM_WATER_CREATURES (1u << 3)
#define MW_DOUBLE_DAMAGE_FROM_FIRE_SPELLS     (1u << 4)
#define MW_DOUBLE_DAMAGE_FROM_COLD_SPELLS     (1u << 5)
#define MW_EXTRA_DAMAGE_FROM_CERTAIN_SPELL    (1u << 6) /* +100%; which spells: see monster.c */

typedef struct {
    const char *name, *plural;
    uint8_t race;      /* R_KNIGHT..R_NECROMANCER, R_NONE for neutral and pseudo monsters */
    uint8_t level;     /* 1..6 (dwelling level), 0 for UNKNOWN / RANDOM_MONSTER */
    uint8_t rnd_level; /* Monster::GetRandomUnitLevel: 1..4, 0 = none (RANDOM_MONSTER: drawn) */
    uint8_t attack, defense, dmg_min, dmg_max;
    uint16_t hp;
    uint8_t speed;     /* SPD_* */
    uint8_t shots;     /* > 0: an archer (Monster::isArchers) */
    uint8_t growth;    /* base weekly growth */
    uint16_t gold;     /* cost per unit */
    uint8_t res, res_amount; /* RES_* and amount, the other resource of the cost */
    uint32_t flags;    /* MF_* */
    uint8_t weak;      /* MW_* */
    uint8_t magic_resist;               /* MF_MAGIC_RESISTANCE percentage */
    uint8_t spell_chance, spell;        /* MF_SPELL_CASTER: chance in %, fheroes2 Spell id */
    uint8_t upgrade;                    /* Monster::GetUpgrade, itself if none */
    uint16_t strength100;               /* getMonsterBaseStrength * 100, rounded */
} MonsterInfo;

/* Entry for a monster id; ids out of range give the UNKNOWN entry. */
extern const MonsterInfo monster_table[]; /* MON_COUNT entries; use monster_info */
/* inline: the battle AI asks for it in its inner loops */
static inline const MonsterInfo *monster_info(unsigned id) { return &monster_table[id < MON_COUNT ? id : MON_UNKNOWN]; }
unsigned monster_count(void); /* MON_COUNT, pseudo monsters included */

/* Monster::isValid: a real monster (not UNKNOWN, not a random placeholder). */
static inline int monster_is_valid(unsigned id) { return id > MON_UNKNOWN && id < MON_RANDOM_MONSTER; }
static inline int monster_is_random(unsigned id)
{
    return id >= MON_RANDOM_MONSTER && id <= MON_RANDOM_MONSTER_LEVEL_4;
}
static inline int monster_has(unsigned id, uint32_t mf) { return (monster_info(id)->flags & mf) != 0; }
static inline int monster_is_archer(unsigned id) { return monster_info(id)->shots > 0; }

/* The OBJ_MONSTER tile sprite (MONS32.ICN index) <-> monster id: fheroes2 reads Monster(index
 * + 1) (maps_tiles_helper.cpp) and draws GetSpriteIndex() = id - 1. Pseudo monsters have
 * sprites too (66..70). Out of range gives MON_UNKNOWN / 0. */
unsigned monster_from_mons32(unsigned icn_index);
unsigned monster_mons32_index(unsigned id);

/* Monster::GetMonsterStrength(attack, defense) * 100: base * (1 + attack * 0.1 + defense * 0.05),
 * truncated. Pass the monster's own attack/defense (plus hero bonuses) as fheroes2 does. */
uint32_t monster_strength100(unsigned id, unsigned attack, unsigned defense);

/* The non-upgraded monster of a race's dwelling level 1..6 (Monster::FromDwelling with
 * DWELLING_MONSTER1..6); MON_UNKNOWN for other races / levels. */
unsigned monster_of_race(unsigned race, unsigned level);

/* Monster::Rand(LevelType): level 0 = any real monster PEASANT..WATER_ELEMENT, 1..4 = among
 * those whose rnd_level is that level. */
unsigned monster_rand(unsigned rnd_level, uint32_t *seed);

/* Monster::GetRNDSize: the random size of a map monster stack (0 for invalid monsters). */
unsigned monster_rnd_size(unsigned id, uint32_t *seed);

#endif
