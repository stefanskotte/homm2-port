/* Battle graphics names (see battledef.h). Tables from fheroes2 (GPL-2.0-or-later):
 * monster/monster_info.cpp (monster ICNs and BIN files), monster/monster.cpp
 * (GetMissileICN), battle/battle_interface.cpp (backgrounds, border objects, heroes, flags,
 * cell objects). */
#include "battledef.h"

#include <stddef.h>

static const char *const monster_icn[BATTLE_MONSTERS] = {
    NULL,       "PEASANT",  "ARCHER",   "ARCHER2",  "PIKEMAN",  "PIKEMAN2", "SWORDSMN", "SWORDSM2", "CAVALRYR",
    "CAVALRYB", "PALADIN",  "PALADIN2", "GOBLIN",   "ORC",      "ORC2",     "WOLF",     "OGRE",     "OGRE2",
    "TROLL",    "TROLL2",   "CYCLOPS",  "SPRITE",   "DWARF",    "DWARF2",   "ELF",      "ELF2",     "DRUID",
    "DRUID2",   "UNICORN",  "PHOENIX",  "CENTAUR",  "GARGOYLE", "GRIFFIN",  "MINOTAUR", "MINOTAU2", "HYDRA",
    "DRAGGREE", "DRAGRED",  "DRAGBLAK", "HALFLING", "BOAR",     "GOLEM",    "GOLEM2",   "ROC",      "MAGE1",
    "MAGE2",    "TITANBLU", "TITANBLA", "SKELETON", "ZOMBIE",   "ZOMBIE2",  "MUMMYW",   "MUMMY2",   "VAMPIRE",
    "VAMPIRE2", "LICH",     "LICH2",    "DRAGBONE", "ROGUE",    "NOMAD",    "GHOST",    "GENIE",    "MEDUSA",
    "EELEM",    "AELEM",    "FELEM",    "WELEM",
};

static const char *const monster_bin[BATTLE_MONSTERS] = {
    NULL,           "PEAS_FRM.BIN", "ARCHRFRM.BIN", "ARCHRFRM.BIN", "PIKMNFRM.BIN", "PIKMNFRM.BIN", "SWRDSFRM.BIN",
    "SWRDSFRM.BIN", "CVLRYFRM.BIN", "CVLR2FRM.BIN", "PALADFRM.BIN", "PALADFRM.BIN", "GOBLNFRM.BIN", "ORC__FRM.BIN",
    "ORC__FRM.BIN", "WOLF_FRM.BIN", "OGRE_FRM.BIN", "OGRE_FRM.BIN", "TROLLFRM.BIN", "TROLLFRM.BIN", "CYCLOFRM.BIN",
    "SPRITFRM.BIN", "DWARFFRM.BIN", "DWARFFRM.BIN", "ELF__FRM.BIN", "ELF__FRM.BIN", "DRUIDFRM.BIN", "DRUIDFRM.BIN",
    "UNICOFRM.BIN", "PHOENFRM.BIN", "CENTRFRM.BIN", "GARGLFRM.BIN", "GRIFFFRM.BIN", "MINOTFRM.BIN", "MINOTFRM.BIN",
    "HYDRAFRM.BIN", "DRAGGFRM.BIN", "DRAGRFRM.BIN", "DRAGBFRM.BIN", "HALFLFRM.BIN", "BOAR_FRM.BIN", "GOLEMFRM.BIN",
    "GOLEMFRM.BIN", "ROC__FRM.BIN", "MAGE1FRM.BIN", "MAGE1FRM.BIN", "TITANFRM.BIN", "TITA2FRM.BIN", "SKEL_FRM.BIN",
    "ZOMB_FRM.BIN", "ZOMB_FRM.BIN", "MUMMYFRM.BIN", "MUMMYFRM.BIN", "VAMPIFRM.BIN", "VAMPIFRM.BIN", "LICH_FRM.BIN",
    "LICH_FRM.BIN", "DRABNFRM.BIN", "ROGUEFRM.BIN", "NOMADFRM.BIN", "GHOSTFRM.BIN", "GENIEFRM.BIN", "MEDUSFRM.BIN",
    "FELEMFRM.BIN", "FELEMFRM.BIN", "FELEMFRM.BIN", "FELEMFRM.BIN",
};

const char *battle_monster_icn(unsigned m) { return m < BATTLE_MONSTERS ? monster_icn[m] : NULL; }
const char *battle_monster_bin(unsigned m) { return m < BATTLE_MONSTERS ? monster_bin[m] : NULL; }

const char *battle_missile_icn(unsigned m)
{
    switch (m) {
    case 2: case 3: return "ARCH_MSL";   /* archer, ranger */
    case 13: case 14: return "ORC__MSL"; /* orc, orc chief */
    case 18: case 19: return "TROLLMSL"; /* troll; war troll: fheroes2 recolours it (TROLL2MSL) */
    case 24: case 25: return "ELF__MSL"; /* elf, grand elf */
    case 26: case 27: return "DRUIDMSL";
    case 30: return "ELF__MSL";          /* centaur: no own missile, the game falls back to the elf's */
    case 39: return "HALFLMSL";
    case 47: return "TITANMSL";
    case 55: case 56: return "LICH_MSL";
    default: return NULL;
    }
}

static const char *const bg_icn[BTERRAIN_COUNT] = {
    "CBKGDSRT", "CBKGSNTR", "CBKGSNMT", "CBKGSWMP", "CBKGCRCK", "CBKGBEAC",
    "CBKGLAVA", "CBKGDITR", "CBKGDIMT", "CBKGGRTR", "CBKGGRMT", "CBKGWATR",
};
static const char *const frng_icn[BTERRAIN_COUNT] = {
    "FRNG0004", "FRNG0006", "FRNG0007", "FRNG0008", "FRNG0003", "FRNG0002",
    "FRNG0005", "FRNG0010", "FRNG0009", "FRNG0011", "FRNG0012", "FRNG0013",
};

const char *battle_bg_icn(unsigned t) { return t < BTERRAIN_COUNT ? bg_icn[t] : NULL; }
const char *battle_frng_icn(unsigned t) { return t < BTERRAIN_COUNT ? frng_icn[t] : NULL; }

unsigned battle_terrain_of(unsigned ground, int trees)
{
    switch (ground) {
    case 0x001: return BTERRAIN_DESERT;
    case 0x002: return trees ? BTERRAIN_SNOW_TREES : BTERRAIN_SNOW;
    case 0x004: return BTERRAIN_SWAMP;
    case 0x008: return BTERRAIN_WASTELAND;
    case 0x010: return BTERRAIN_BEACH;
    case 0x020: return BTERRAIN_LAVA;
    case 0x040: return trees ? BTERRAIN_DIRT_TREES : BTERRAIN_DIRT;
    case 0x100: return BTERRAIN_WATER;
    default: return trees ? BTERRAIN_GRASS_TREES : BTERRAIN_GRASS;
    }
}

const char *battle_hero_icn(unsigned race, int captain)
{
    static const char *const hero[2][BATTLE_HERO_RACES] = {
        { "CMBTHROK", "CMBTHROB", "CMBTHROS", "CMBTHROW", "CMBTHROZ", "CMBTHRON" },
        { "CMBTCAPK", "CMBTCAPB", "CMBTCAPS", "CMBTCAPW", "CMBTCAPZ", "CMBTCAPN" },
    };
    return race < BATTLE_HERO_RACES ? hero[captain ? 1 : 0][race] : NULL;
}

const char *battle_flag_icn(unsigned colour)
{
    static const char *const flag[7] = { "HEROFL00", "HEROFL01", "HEROFL02", "HEROFL03", "HEROFL04", "HEROFL05", "HEROFL06" };
    return flag[colour < 6 ? colour : 6];
}

int battle_cobj_of(unsigned object)
{
    return object >= 0x80 && object <= 0x9F ? (int)(object - 0x80) : -1;
}

int battle_cobj_is_ground(unsigned object)
{
    return object == 0x90 || object == 0x9E || object == 0x9F;
}

/* The spell effects (battle_interface.cpp redrawActionSpellCastPart1/2, RedrawActionLuck /
 * Morale, the Lich's cloud in _redrawActionWincesKills), the spell book (spell_book.cpp) and
 * the hero and surrender dialogs (battle_dialogs.cpp DialogBattleHero, DialogBattleSurrender),
 * the castle of a siege. */
static const char *const fx_icn[] = {
    "FIREBALL", "FIREBAL2", "METEOR",   "COLDRING", "SHIELD",   "MAGIC01",  "HASTE",    "MAGIC02",  "BLESS",
    "CURSE",    "MAGIC07",  "REDDEATH", "MAGIC08",  "STORM",    "BLIND",    "MAGIC06",  "STONSKIN", "STELSKIN",
    "PARALYZE", "HYPNOTIZ", "DRAGSLAY", "BERZERK",  "SPARKS",   "COLDRAY",  "ICECLOUD", "DISRRAY",  "YINYANG",
    "MORALEG",  "MORALEB",  "CLOUDLUK", "EXPMRL",   "LICHCLOD", "BOOK",     "SPELLS",   "VGENBKG",  "VIEWGEN",
    "SURDRBKG", "SURRENDR",
    /* the troop info window's spell icons (dialog_armyinfo.cpp GetModesSprite; VIEWARMY is the
     * hero screen's) */
    "SPELLINL",
    /* sieges (RedrawCastle, RedrawCastleMainTower, _redrawBattleGround, the catapult) */
    "CASTLEK",  "CASTLEB",  "CASTLES",  "CASTLEW",  "CASTLEZ",  "CASTLEN",  "CASTBKGK", "CASTBKGB", "CASTBKGS",
    "CASTBKGW", "CASTBKGZ", "CASTBKGN", "MOATWHOL", "CATAPULT", "BOULDER",  "SMALCLOD", NULL
};

const char *battle_fx_icn(unsigned i) { return i < sizeof fx_icn / sizeof *fx_icn ? fx_icn[i] : NULL; }

const char *battle_castle_icn(unsigned race)
{
    static const char *const n[6] = { "CASTLEK", "CASTLEB", "CASTLES", "CASTLEW", "CASTLEZ", "CASTLEN" };
    return race < 6 ? n[race] : NULL;
}

const char *battle_castle_bg_icn(unsigned race)
{
    static const char *const n[6] = { "CASTBKGK", "CASTBKGB", "CASTBKGS", "CASTBKGW", "CASTBKGZ", "CASTBKGN" };
    return race < 6 ? n[race] : NULL;
}
