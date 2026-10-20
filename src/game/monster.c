/* Monster table, from fheroes2 monster/monster_info.cpp (GPL-2.0-or-later): stats, names,
 * costs and abilities as listed there; upgrade from Monster::GetUpgrade and random level from
 * Monster::GetRandomUnitLevel (monster.cpp). The rows were extracted from the fheroes2 source
 * by a script and the base strength evaluated with fheroes2's getMonsterBaseStrength formula
 * in double precision (the comment after each row is the exact value).
 *
 * Ability parameters not held in MonsterInfo (battle only, for later):
 *   Crusader          immune to Curse, Mass Curse
 *   Air Elemental     immune to Meteor Shower; +100% from Chain Lightning, Elemental Storm,
 *                     Lightning Bolt
 *   Earth Elemental   immune to Chain Lightning, Elemental Storm, Lightning Bolt; +100% from
 *                     Meteor Shower
 *   Iron/Steel Golem  50% less damage from elemental spells and from Armageddon */
#include "monster.h"

#include "rnd.h"

/* name, plural, race, level, rnd_level, attack, defense, dmg_min, dmg_max, hp, speed, shots,
 * growth, gold, res, res_amount, flags, weak, magic_resist, spell_chance, spell, upgrade,
 * strength100 */
static const MonsterInfo monsters[MON_COUNT] = {
    { "Unknown Monster", "Unknown Monsters", R_NONE, 0, 0, 0, 0, 0, 0, 0, SPD_VERYSLOW, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, /* UNKNOWN 0.0000 */
    { "Peasant", "Peasants", R_KNIGHT, 1, 1, 1, 1, 1, 1, 1, SPD_VERYSLOW, 0, 12, 20, 0, 0, 0, 0, 0, 0, 0, 1, 80 }, /* PEASANT 0.8000 */
    { "Archer", "Archers", R_KNIGHT, 2, 1, 5, 3, 2, 3, 10, SPD_VERYSLOW, 12, 8, 150, 0, 0, 0, 0, 0, 0, 0, 3, 600 }, /* ARCHER 6.0000 */
    { "Ranger", "Rangers", R_KNIGHT, 2, 2, 5, 3, 2, 3, 10, SPD_AVERAGE, 24, 8, 200, 0, 0, MF_DOUBLE_SHOOTING, 0, 0, 0, 0, 3, 990 }, /* RANGER 9.8995 */
    { "Pikeman", "Pikemen", R_KNIGHT, 3, 2, 5, 9, 3, 4, 15, SPD_AVERAGE, 0, 5, 200, 0, 0, 0, 0, 0, 0, 0, 5, 725 }, /* PIKEMAN 7.2457 */
    { "Veteran Pikeman", "Veteran Pikemen", R_KNIGHT, 3, 2, 5, 9, 3, 4, 20, SPD_FAST, 0, 5, 250, 0, 0, 0, 0, 0, 0, 0, 5, 878 }, /* VETERAN_PIKEMAN 8.7849 */
    { "Swordsman", "Swordsmen", R_KNIGHT, 4, 3, 7, 9, 4, 6, 25, SPD_AVERAGE, 0, 4, 250, 0, 0, 0, 0, 0, 0, 0, 7, 1118 }, /* SWORDSMAN 11.1803 */
    { "Master Swordsman", "Master Swordsmen", R_KNIGHT, 4, 3, 7, 9, 4, 6, 30, SPD_FAST, 0, 4, 300, 0, 0, 0, 0, 0, 0, 0, 7, 1286 }, /* MASTER_SWORDSMAN 12.8598 */
    { "Cavalry", "Cavalries", R_KNIGHT, 5, 3, 10, 9, 5, 10, 30, SPD_VERYFAST, 0, 3, 300, 0, 0, MF_DOUBLE_HEX_SIZE, 0, 0, 0, 0, 9, 1650 }, /* CAVALRY 16.5000 */
    { "Champion", "Champions", R_KNIGHT, 5, 3, 10, 9, 5, 10, 40, SPD_ULTRAFAST, 0, 3, 375, 0, 0, MF_DOUBLE_HEX_SIZE, 0, 0, 0, 0, 9, 1992 }, /* CHAMPION 19.9186 */
    { "Paladin", "Paladins", R_KNIGHT, 6, 4, 11, 12, 10, 20, 50, SPD_FAST, 0, 2, 600, 0, 0, MF_DOUBLE_MELEE_ATTACK, 0, 0, 0, 0, 11, 3804 }, /* PALADIN 38.0399 */
    { "Crusader", "Crusaders", R_KNIGHT, 6, 4, 11, 12, 10, 20, 65, SPD_VERYFAST, 0, 2, 1000, 0, 0, MF_DOUBLE_MELEE_ATTACK | MF_DOUBLE_DAMAGE_TO_UNDEAD | MF_IMMUNE_TO_CERTAIN_SPELL, 0, 0, 0, 0, 11, 4873 }, /* CRUSADER 48.7262 */
    { "Goblin", "Goblins", R_BARBARIAN, 1, 1, 3, 1, 1, 2, 3, SPD_AVERAGE, 0, 10, 40, 0, 0, 0, 0, 0, 0, 0, 12, 212 }, /* GOBLIN 2.1213 */
    { "Orc", "Orcs", R_BARBARIAN, 2, 1, 3, 4, 2, 3, 10, SPD_VERYSLOW, 8, 8, 140, 0, 0, 0, 0, 0, 0, 0, 14, 600 }, /* ORC 6.0000 */
    { "Orc Chief", "Orc Chiefs", R_BARBARIAN, 2, 2, 3, 4, 3, 4, 15, SPD_SLOW, 16, 8, 175, 0, 0, 0, 0, 0, 0, 0, 14, 942 }, /* ORC_CHIEF 9.4194 */
    { "Wolf", "Wolves", R_BARBARIAN, 3, 2, 6, 2, 3, 5, 20, SPD_VERYFAST, 0, 5, 200, 0, 0, MF_DOUBLE_HEX_SIZE | MF_DOUBLE_MELEE_ATTACK, 0, 0, 0, 0, 15, 1302 }, /* WOLF 13.0154 */
    { "Ogre", "Ogres", R_BARBARIAN, 4, 3, 9, 5, 4, 6, 40, SPD_VERYSLOW, 0, 4, 300, 0, 0, 0, 0, 0, 0, 0, 17, 1131 }, /* OGRE 11.3137 */
    { "Ogre Lord", "Ogre Lords", R_BARBARIAN, 4, 3, 9, 5, 5, 7, 60, SPD_AVERAGE, 0, 4, 500, 0, 0, 0, 0, 0, 0, 0, 17, 1897 }, /* OGRE_LORD 18.9737 */
    { "Troll", "Trolls", R_BARBARIAN, 5, 3, 10, 5, 5, 7, 40, SPD_AVERAGE, 8, 3, 600, 0, 0, MF_HP_REGENERATION, 0, 0, 0, 0, 19, 2169 }, /* TROLL 21.6887 */
    { "War Troll", "War Trolls", R_BARBARIAN, 5, 3, 10, 5, 7, 9, 40, SPD_FAST, 16, 3, 700, 0, 0, MF_HP_REGENERATION, 0, 0, 0, 0, 19, 2594 }, /* WAR_TROLL 25.9384 */
    { "Cyclops", "Cyclopes", R_BARBARIAN, 6, 4, 12, 9, 12, 24, 80, SPD_FAST, 0, 2, 750, 5, 1, MF_TWO_CELL_MELEE_ATTACK | MF_SPELL_CASTER, 0, 0, 20, 31, 20, 5196 }, /* CYCLOPS 51.9615 */
    { "Sprite", "Sprites", R_SORCERESS, 1, 1, 4, 2, 1, 2, 2, SPD_AVERAGE, 0, 8, 50, 0, 0, MF_NO_ENEMY_RETALIATION | MF_FLYING, 0, 0, 0, 0, 21, 266 }, /* SPRITE 2.6642 */
    { "Dwarf", "Dwarves", R_SORCERESS, 2, 2, 6, 5, 2, 4, 20, SPD_VERYSLOW, 0, 6, 200, 0, 0, MF_MAGIC_RESISTANCE, 0, 25, 0, 0, 23, 620 }, /* DWARF 6.1968 */
    { "Battle Dwarf", "Battle Dwarves", R_SORCERESS, 2, 2, 6, 6, 2, 4, 20, SPD_AVERAGE, 0, 6, 250, 0, 0, MF_MAGIC_RESISTANCE, 0, 25, 0, 0, 23, 775 }, /* BATTLE_DWARF 7.7460 */
    { "Elf", "Elves", R_SORCERESS, 3, 2, 4, 3, 2, 3, 15, SPD_AVERAGE, 24, 4, 250, 0, 0, MF_DOUBLE_SHOOTING, 0, 0, 0, 0, 25, 1212 }, /* ELF 12.1244 */
    { "Grand Elf", "Grand Elves", R_SORCERESS, 3, 2, 5, 5, 2, 3, 15, SPD_VERYFAST, 24, 4, 300, 0, 0, MF_DOUBLE_SHOOTING, 0, 0, 0, 0, 25, 1299 }, /* GRAND_ELF 12.9904 */
    { "Druid", "Druids", R_SORCERESS, 4, 3, 7, 5, 5, 8, 25, SPD_FAST, 8, 3, 350, 0, 0, 0, 0, 0, 0, 0, 27, 1848 }, /* DRUID 18.4839 */
    { "Greater Druid", "Greater Druids", R_SORCERESS, 4, 3, 7, 7, 5, 8, 25, SPD_VERYFAST, 16, 3, 400, 0, 0, 0, 0, 0, 0, 0, 27, 1912 }, /* GREATER_DRUID 19.1213 */
    { "Unicorn", "Unicorns", R_SORCERESS, 5, 4, 10, 9, 7, 14, 40, SPD_FAST, 0, 2, 500, 0, 0, MF_DOUBLE_HEX_SIZE | MF_SPELL_CASTER, 0, 0, 20, 14, 28, 2562 }, /* UNICORN 25.6174 */
    { "Phoenix", "Phoenixes", R_SORCERESS, 6, 4, 12, 10, 20, 40, 100, SPD_ULTRAFAST, 0, 1, 1500, 2, 1, MF_DOUBLE_HEX_SIZE | MF_TWO_CELL_MELEE_ATTACK | MF_FLYING | MF_ELEMENTAL_SPELL_IMMUNITY, 0, 0, 0, 0, 29, 8700 }, /* PHOENIX 87.0000 */
    { "Centaur", "Centaurs", R_WARLOCK, 1, 1, 3, 1, 1, 2, 5, SPD_AVERAGE, 8, 8, 60, 0, 0, MF_DOUBLE_HEX_SIZE, 0, 0, 0, 0, 30, 383 }, /* CENTAUR 3.8341 */
    { "Gargoyle", "Gargoyles", R_WARLOCK, 2, 2, 4, 7, 2, 3, 15, SPD_VERYFAST, 0, 6, 200, 0, 0, MF_FLYING, 0, 0, 0, 0, 31, 857 }, /* GARGOYLE 8.5732 */
    { "Griffin", "Griffins", R_WARLOCK, 3, 3, 6, 6, 3, 5, 25, SPD_AVERAGE, 0, 4, 300, 0, 0, MF_DOUBLE_HEX_SIZE | MF_FLYING | MF_UNLIMITED_RETALIATION, 0, 0, 0, 0, 32, 1453 }, /* GRIFFIN 14.5344 */
    { "Minotaur", "Minotaurs", R_WARLOCK, 4, 3, 9, 8, 5, 10, 35, SPD_AVERAGE, 0, 3, 400, 0, 0, 0, 0, 0, 0, 0, 34, 1620 }, /* MINOTAUR 16.2019 */
    { "Minotaur King", "Minotaur Kings", R_WARLOCK, 4, 3, 9, 8, 5, 10, 45, SPD_VERYFAST, 0, 3, 500, 0, 0, 0, 0, 0, 0, 0, 34, 2021 }, /* MINOTAUR_KING 20.2083 */
    { "Hydra", "Hydras", R_WARLOCK, 5, 4, 8, 9, 6, 12, 75, SPD_VERYSLOW, 0, 2, 800, 0, 0, MF_DOUBLE_HEX_SIZE | MF_ALL_ADJACENT_CELL_MELEE_ATTACK | MF_NO_ENEMY_RETALIATION, 0, 0, 0, 0, 35, 2804 }, /* HYDRA 28.0400 */
    { "Green Dragon", "Green Dragons", R_WARLOCK, 6, 4, 12, 12, 25, 50, 200, SPD_AVERAGE, 0, 1, 3000, 4, 1, MF_DRAGON | MF_DOUBLE_HEX_SIZE | MF_FLYING | MF_MAGIC_RESISTANCE | MF_TWO_CELL_MELEE_ATTACK, 0, 100, 0, 0, 37, 12333 }, /* GREEN_DRAGON 123.3288 */
    { "Red Dragon", "Red Dragons", R_WARLOCK, 6, 4, 13, 13, 25, 50, 250, SPD_FAST, 0, 1, 3500, 4, 1, MF_DRAGON | MF_DOUBLE_HEX_SIZE | MF_FLYING | MF_MAGIC_RESISTANCE | MF_TWO_CELL_MELEE_ATTACK, 0, 100, 0, 0, 38, 14319 }, /* RED_DRAGON 143.1891 */
    { "Black Dragon", "Black Dragons", R_WARLOCK, 6, 4, 14, 14, 25, 50, 300, SPD_VERYFAST, 0, 1, 4000, 4, 2, MF_DRAGON | MF_DOUBLE_HEX_SIZE | MF_FLYING | MF_MAGIC_RESISTANCE | MF_TWO_CELL_MELEE_ATTACK, 0, 100, 0, 0, 38, 16267 }, /* BLACK_DRAGON 162.6653 */
    { "Halfling", "Halflings", R_WIZARD, 1, 1, 2, 1, 1, 3, 3, SPD_SLOW, 12, 8, 50, 0, 0, 0, 0, 0, 0, 0, 39, 318 }, /* HALFLING 3.1843 */
    { "Boar", "Boars", R_WIZARD, 2, 2, 5, 4, 2, 3, 15, SPD_VERYFAST, 0, 6, 150, 0, 0, MF_DOUBLE_HEX_SIZE, 0, 0, 0, 0, 40, 674 }, /* BOAR 6.7361 */
    { "Iron Golem", "Iron Golems", R_WIZARD, 3, 2, 5, 10, 4, 5, 30, SPD_VERYSLOW, 0, 4, 300, 0, 0, MF_ELEMENTAL_SPELL_DAMAGE_REDUCTION | MF_CERTAIN_SPELL_DAMAGE_REDUCTION, 0, 0, 0, 0, 42, 930 }, /* IRON_GOLEM 9.2952 */
    { "Steel Golem", "Steel Golems", R_WIZARD, 3, 3, 7, 10, 4, 5, 35, SPD_SLOW, 0, 4, 350, 0, 0, MF_ELEMENTAL_SPELL_DAMAGE_REDUCTION | MF_CERTAIN_SPELL_DAMAGE_REDUCTION, 0, 0, 0, 0, 42, 1129 }, /* STEEL_GOLEM 11.2949 */
    { "Roc", "Rocs", R_WIZARD, 4, 3, 7, 7, 4, 8, 40, SPD_AVERAGE, 0, 3, 400, 0, 0, MF_DOUBLE_HEX_SIZE | MF_FLYING, 0, 0, 0, 0, 43, 2014 }, /* ROC 20.1395 */
    { "Mage", "Magi", R_WIZARD, 5, 3, 11, 7, 7, 9, 30, SPD_FAST, 12, 2, 600, 0, 0, MF_NO_MELEE_PENALTY, 0, 0, 0, 0, 45, 2401 }, /* MAGE 24.0125 */
    { "Archmage", "Archmagi", R_WIZARD, 5, 3, 12, 8, 7, 9, 35, SPD_VERYFAST, 24, 2, 700, 0, 0, MF_NO_MELEE_PENALTY | MF_SPELL_CASTER, 0, 0, 20, 24, 45, 2711 }, /* ARCHMAGE 27.1078 */
    { "Giant", "Giants", R_WIZARD, 6, 4, 13, 10, 20, 30, 150, SPD_AVERAGE, 0, 1, 2000, 6, 1, MF_MIND_SPELL_IMMUNITY, 0, 0, 0, 0, 47, 6124 }, /* GIANT 61.2372 */
    { "Titan", "Titans", R_WIZARD, 6, 4, 15, 15, 20, 30, 300, SPD_VERYFAST, 24, 1, 5000, 6, 2, MF_NO_MELEE_PENALTY | MF_MIND_SPELL_IMMUNITY, 0, 0, 0, 0, 47, 13856 }, /* TITAN 138.5641 */
    { "Skeleton", "Skeletons", R_NECROMANCER, 1, 1, 4, 3, 2, 3, 4, SPD_AVERAGE, 0, 8, 75, 0, 0, MF_UNDEAD, 0, 0, 0, 0, 48, 316 }, /* SKELETON 3.1623 */
    { "Zombie", "Zombies", R_NECROMANCER, 2, 1, 5, 2, 2, 3, 15, SPD_VERYSLOW, 0, 6, 150, 0, 0, MF_UNDEAD, 0, 0, 0, 0, 50, 490 }, /* ZOMBIE 4.8990 */
    { "Mutant Zombie", "Mutant Zombies", R_NECROMANCER, 2, 2, 5, 2, 2, 3, 20, SPD_AVERAGE, 0, 6, 200, 0, 0, MF_UNDEAD, 0, 0, 0, 0, 50, 707 }, /* MUTANT_ZOMBIE 7.0711 */
    { "Mummy", "Mummies", R_NECROMANCER, 3, 2, 6, 6, 3, 4, 25, SPD_AVERAGE, 0, 4, 250, 0, 0, MF_UNDEAD | MF_SPELL_CASTER, 0, 0, 20, 19, 52, 954 }, /* MUMMY 9.5412 */
    { "Royal Mummy", "Royal Mummies", R_NECROMANCER, 3, 3, 6, 6, 3, 4, 30, SPD_FAST, 0, 4, 300, 0, 0, MF_UNDEAD | MF_SPELL_CASTER, 0, 0, 30, 19, 52, 1107 }, /* ROYAL_MUMMY 11.0667 */
    { "Vampire", "Vampires", R_NECROMANCER, 4, 3, 8, 6, 5, 7, 30, SPD_AVERAGE, 0, 3, 500, 0, 0, MF_UNDEAD | MF_FLYING | MF_NO_ENEMY_RETALIATION, 0, 0, 0, 0, 54, 2064 }, /* VAMPIRE 20.6369 */
    { "Vampire Lord", "Vampire Lords", R_NECROMANCER, 4, 3, 8, 6, 5, 7, 40, SPD_FAST, 0, 3, 650, 0, 0, MF_UNDEAD | MF_FLYING | MF_NO_ENEMY_RETALIATION | MF_HP_DRAIN, 0, 0, 0, 0, 54, 3024 }, /* VAMPIRE_LORD 30.2450 */
    { "Lich", "Liches", R_NECROMANCER, 5, 3, 7, 12, 8, 10, 25, SPD_FAST, 12, 2, 750, 0, 0, MF_UNDEAD | MF_AREA_SHOT, 0, 0, 0, 0, 56, 2480 }, /* LICH 24.7988 */
    { "Power Lich", "Power Liches", R_NECROMANCER, 5, 4, 7, 13, 8, 10, 35, SPD_VERYFAST, 24, 2, 900, 0, 0, MF_UNDEAD | MF_AREA_SHOT, 0, 0, 0, 0, 56, 3035 }, /* POWER_LICH 30.3542 */
    { "Bone Dragon", "Bone Dragons", R_NECROMANCER, 6, 4, 11, 9, 25, 45, 150, SPD_AVERAGE, 0, 1, 1500, 0, 0, MF_UNDEAD | MF_DRAGON | MF_DOUBLE_HEX_SIZE | MF_FLYING | MF_MORAL_DECREMENT, 0, 0, 0, 0, 57, 9419 }, /* BONE_DRAGON 94.1939 */
    { "Rogue", "Rogues", R_NONE, 1, 1, 6, 1, 1, 2, 4, SPD_FAST, 0, 8, 50, 0, 0, MF_NO_ENEMY_RETALIATION, 0, 0, 0, 0, 58, 304 }, /* ROGUE 3.0432 */
    { "Nomad", "Nomads", R_NONE, 2, 2, 7, 6, 2, 5, 20, SPD_VERYFAST, 0, 4, 200, 0, 0, MF_DOUBLE_HEX_SIZE, 0, 0, 0, 0, 59, 920 }, /* NOMAD 9.2033 */
    { "Ghost", "Ghosts", R_NONE, 3, 3, 8, 7, 4, 6, 20, SPD_FAST, 0, 3, 1000, 0, 0, MF_SOUL_EATER | MF_FLYING | MF_UNDEAD, 0, 0, 0, 0, 60, 3350 }, /* GHOST 33.5000 */
    { "Genie", "Genies", R_NONE, 6, 4, 10, 9, 20, 30, 50, SPD_VERYFAST, 0, 2, 650, 6, 1, MF_ENEMY_HALVING | MF_FLYING, 0, 0, 0, 0, 61, 8485 }, /* GENIE 84.8528 */
    { "Medusa", "Medusas", R_NONE, 4, 3, 8, 9, 6, 10, 35, SPD_AVERAGE, 0, 5, 500, 0, 0, MF_DOUBLE_HEX_SIZE | MF_SPELL_CASTER, 0, 0, 20, 73, 62, 2008 }, /* MEDUSA 20.0798 */
    { "Earth Elemental", "Earth Elementals", R_NONE, 4, 3, 8, 8, 4, 5, 50, SPD_SLOW, 0, 4, 500, 0, 0, MF_ELEMENTAL | MF_EARTH_CREATURE | MF_IMMUNE_TO_CERTAIN_SPELL, MW_EXTRA_DAMAGE_FROM_CERTAIN_SPELL | MW_DOUBLE_DAMAGE_FROM_AIR_CREATURES, 0, 0, 0, 63, 1350 }, /* EARTH_ELEMENT 13.5000 */
    { "Air Elemental", "Air Elementals", R_NONE, 4, 3, 7, 7, 2, 8, 35, SPD_VERYFAST, 0, 4, 500, 0, 0, MF_ELEMENTAL | MF_AIR_CREATURE | MF_IMMUNE_TO_CERTAIN_SPELL, MW_EXTRA_DAMAGE_FROM_CERTAIN_SPELL | MW_DOUBLE_DAMAGE_FROM_EARTH_CREATURES, 0, 0, 0, 64, 1455 }, /* AIR_ELEMENT 14.5516 */
    { "Fire Elemental", "Fire Elementals", R_NONE, 4, 3, 8, 6, 4, 6, 40, SPD_FAST, 0, 4, 500, 0, 0, MF_ELEMENTAL | MF_FIRE_CREATURE | MF_FIRE_SPELL_IMMUNITY, MW_DOUBLE_DAMAGE_FROM_COLD_SPELLS | MW_DOUBLE_DAMAGE_FROM_WATER_CREATURES, 0, 0, 0, 65, 1485 }, /* FIRE_ELEMENT 14.8492 */
    { "Water Elemental", "Water Elementals", R_NONE, 4, 3, 6, 8, 3, 7, 45, SPD_AVERAGE, 0, 4, 500, 0, 0, MF_ELEMENTAL | MF_WATER_CREATURE | MF_COLD_SPELL_IMMUNITY, MW_DOUBLE_DAMAGE_FROM_FIRE_SPELLS | MW_DOUBLE_DAMAGE_FROM_FIRE_CREATURES, 0, 0, 0, 66, 1500 }, /* WATER_ELEMENT 15.0000 */
    { "Random Monster", "Random Monsters", R_NONE, 0, 0, 0, 0, 0, 0, 0, SPD_VERYSLOW, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 67, 0 }, /* RANDOM_MONSTER 0.0000 */
    { "Random Monster 1", "Random Monsters 1", R_NONE, 1, 1, 0, 0, 0, 0, 0, SPD_VERYSLOW, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 68, 0 }, /* RANDOM_MONSTER_LEVEL_1 0.0000 */
    { "Random Monster 2", "Random Monsters 2", R_NONE, 2, 2, 0, 0, 0, 0, 0, SPD_VERYSLOW, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 69, 0 }, /* RANDOM_MONSTER_LEVEL_2 0.0000 */
    { "Random Monster 3", "Random Monsters 3", R_NONE, 3, 3, 0, 0, 0, 0, 0, SPD_VERYSLOW, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 70, 0 }, /* RANDOM_MONSTER_LEVEL_3 0.0000 */
    { "Random Monster 4", "Random Monsters 4", R_NONE, 4, 4, 0, 0, 0, 0, 0, SPD_VERYSLOW, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 71, 0 }, /* RANDOM_MONSTER_LEVEL_4 0.0000 */
};

const MonsterInfo *monster_info(unsigned id)
{
    return &monsters[id < MON_COUNT ? id : MON_UNKNOWN];
}

unsigned monster_count(void)
{
    return MON_COUNT;
}

unsigned monster_from_mons32(unsigned icn_index)
{
    return icn_index + 1 < MON_COUNT ? icn_index + 1 : MON_UNKNOWN;
}

unsigned monster_mons32_index(unsigned id)
{
    return id > MON_UNKNOWN && id < MON_COUNT ? id - 1 : 0;
}

uint32_t monster_strength100(unsigned id, unsigned attack, unsigned defense)
{
    /* base * (1 + a/10 + d/20) = base * (20 + 2a + d) / 20 */
    return (uint32_t)monster_info(id)->strength100 * (20 + 2 * attack + defense) / 20;
}

unsigned monster_of_race(unsigned race, unsigned level)
{
    static const uint8_t base[6][6] = {
        { MON_PEASANT, MON_ARCHER, MON_PIKEMAN, MON_SWORDSMAN, MON_CAVALRY, MON_PALADIN },
        { MON_GOBLIN, MON_ORC, MON_WOLF, MON_OGRE, MON_TROLL, MON_CYCLOPS },
        { MON_SPRITE, MON_DWARF, MON_ELF, MON_DRUID, MON_UNICORN, MON_PHOENIX },
        { MON_CENTAUR, MON_GARGOYLE, MON_GRIFFIN, MON_MINOTAUR, MON_HYDRA, MON_GREEN_DRAGON },
        { MON_HALFLING, MON_BOAR, MON_IRON_GOLEM, MON_ROC, MON_MAGE, MON_GIANT },
        { MON_SKELETON, MON_ZOMBIE, MON_MUMMY, MON_VAMPIRE, MON_LICH, MON_BONE_DRAGON }
    };
    if (race > R_NECROMANCER || level < 1 || level > 6)
        return MON_UNKNOWN;
    return base[race][level - 1];
}

unsigned monster_rand(unsigned rnd_level, uint32_t *seed)
{
    unsigned id, n = 0, pick;

    if (rnd_level == 0 || rnd_level > 4)
        return rnd_range(seed, MON_PEASANT, MON_WATER_ELEMENT);
    for (id = MON_PEASANT; id <= MON_WATER_ELEMENT; id++)
        n += monsters[id].rnd_level == rnd_level;
    pick = rnd_range(seed, 0, n - 1);
    for (id = MON_PEASANT; id <= MON_WATER_ELEMENT; id++)
        if (monsters[id].rnd_level == rnd_level && pick-- == 0)
            return id;
    return MON_UNKNOWN; /* not reached */
}

unsigned monster_rnd_size(unsigned id, uint32_t *seed)
{
    static const uint8_t per_level[7] = { 0, 50, 30, 25, 25, 12, 8 };
    unsigned r;

    if (!monster_is_valid(id))
        return 0;
    switch (id) { /* the outliers of Monster::GetRNDSize */
    case MON_PEASANT: r = 80; break;
    case MON_ROGUE: r = 40; break;
    case MON_PIKEMAN: case MON_VETERAN_PIKEMAN: case MON_WOLF: case MON_ELF: case MON_GRAND_ELF:
        r = 30; break;
    case MON_GARGOYLE: r = 25; break;
    case MON_GHOST: case MON_MEDUSA: r = 20; break;
    case MON_MINOTAUR: case MON_MINOTAUR_KING: case MON_ROC: case MON_VAMPIRE:
    case MON_VAMPIRE_LORD: case MON_UNICORN:
        r = 16; break;
    case MON_CAVALRY: case MON_CHAMPION: r = 18; break;
    case MON_PALADIN: case MON_CRUSADER: case MON_CYCLOPS: case MON_PHOENIX: r = 12; break;
    default: r = per_level[monsters[id].level]; break;
    }
    return r > 1 ? rnd_range(seed, r / 2, r) : 1;
}
