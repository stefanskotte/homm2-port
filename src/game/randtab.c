/* Tables for random map objects: see randtab.h. Values extracted from the fheroes2 sources
 * (GPL-2.0-or-later) named there. */
#include "randtab.h"

/* Monster::GetRandomUnitLevel: LEVEL_1 .. LEVEL_4, in id order as Monster::Rand collects them. */
const uint8_t randtab_mon_level[4][27] = {
    /* peasant archer goblin orc sprite centaur halfling skeleton zombie rogue */
    { 0, 1, 11, 12, 20, 29, 38, 47, 48, 57 },
    /* ranger pikeman vet.pikeman orc chief wolf dwarf battle dwarf elf grand elf gargoyle boar
     * iron golem mutant zombie mummy nomad */
    { 2, 3, 4, 13, 14, 21, 22, 23, 24, 30, 39, 40, 49, 50, 58 },
    /* swordsman master swordsman cavalry champion ogre ogre lord troll war troll druid greater
     * druid griffin minotaur minotaur king steel golem roc mage archmage royal mummy vampire
     * vampire lord lich ghost medusa earth/air/fire/water elemental */
    { 5, 6, 7, 8, 15, 16, 17, 18, 25, 26, 31, 32, 33, 41, 42, 43, 44, 51, 52, 53, 54, 59, 61, 62, 63, 64, 65 },
    /* paladin crusader cyclops unicorn phoenix hydra green/red/black dragon giant titan power lich
     * bone dragon genie */
    { 9, 10, 19, 27, 28, 34, 35, 36, 37, 45, 46, 55, 56, 60 },
};
const uint8_t randtab_mon_level_count[4] = { 10, 15, 27, 14 };

/* Monster::GetRNDSize: the outliers, else { 0, 50, 30, 25, 25, 12, 8 }[monster level]. */
const uint8_t randtab_mon_rnd_size[RT_MONSTERS] = {
    80, 30, 30, 30, 30, 25, 25, 18, 18, 12, 12, /* knight */
    50, 30, 30, 30, 25, 25, 12, 12, 12,         /* barbarian */
    50, 30, 30, 30, 30, 25, 25, 16, 12,         /* sorceress */
    50, 25, 25, 16, 16, 12, 8, 8, 8,            /* warlock */
    50, 30, 25, 25, 16, 12, 12, 8, 8,           /* wizard */
    50, 30, 30, 25, 25, 16, 16, 12, 12, 8,      /* necromancer */
    40, 30, 20, 8, 20, 25, 25, 25, 25,          /* rogue nomad ghost genie medusa elementals */
};

/* Artifact::Level (treasure 01, minor 02, major 04, ultimate 08, PoL 10 | LoyaltyLevel,
 * no random 20). */
const uint8_t randtab_art_level[RT_ARTIFACTS] = {
    0x00, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x04, 0x02, 0x02, 0x04, 0x01, 0x01, 0x01, /* 0..15 */
    0x01, 0x20, 0x01, 0x01, 0x01, 0x01, 0x04, 0x02, 0x04, 0x02, 0x04, 0x02, 0x04, 0x04, 0x04, 0x04, /* 16..31 */
    0x04, 0x02, 0x04, 0x04, 0x01, 0x01, 0x01, 0x01, 0x04, 0x02, 0x02, 0x01, 0x02, 0x02, 0x01, 0x01, /* 32..47 */
    0x01, 0x02, 0x02, 0x02, 0x01, 0x02, 0x02, 0x02, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x04, /* 48..63 */
    0x01, 0x01, 0x01, 0x04, 0x02, 0x02, 0x20, 0x20, 0x04, 0x04, 0x04, 0x02, 0x02, 0x04, 0x02, 0x04, /* 64..79 */
    0x02, 0x04, 0x20, 0x00, 0x00, 0x00, 0x00, 0x30, 0x14, 0x30, 0x30, 0x30, 0x14, 0x12, 0x12, 0x30, /* 80..95 */
    0x14, 0x14, 0x12, 0x30, 0x14, 0x14, 0x30, 0x12,                                                 /* 96..103 */
};
