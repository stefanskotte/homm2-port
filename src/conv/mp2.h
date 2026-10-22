/* Reader for the original MP2/MX2 map files (adventure map layer only, for now).
 *
 * Layout (little-endian): 428-byte info block whose last 8 bytes are width and height;
 * width*height 20-byte tiles; u32 addon count; 15-byte addons; then castles, events etc.
 * Field meanings follow fheroes2's MP2TileInfo / MP2AddonInfo documentation. */
#ifndef H2_MP2_H
#define H2_MP2_H

#include <stddef.h>
#include <stdint.h>

/* Rendering layers of ground object parts. The game draws them as
 * TERRAIN + BACKGROUND, then SHADOW, then OBJECT, then the top parts. */
enum { L_OBJECT = 0, L_BACKGROUND = 1, L_SHADOW = 2, L_TERRAIN = 3, L_TOP = 4 };

typedef struct {
    uint8_t icn_type; /* ObjectIcnType: index into mp2_icn_names */
    uint8_t index;    /* sprite index inside that ICN */
    uint8_t layer;    /* L_* */
    uint8_t animated; /* bit 0 of the object name byte */
    uint32_t uid;
} MapPart;

typedef struct {
    uint16_t terrain;       /* image index in GROUND32.TIL */
    uint8_t terrain_flags;  /* bit 0 vertical flip, bit 1 horizontal flip */
    uint8_t object_type;    /* MapObjectType */
    uint32_t first_part; /* index into Map.parts */
    uint16_t num_parts;
    uint16_t quantity;   /* fheroes2 metadata[0]: (quantity2 << 8 | quantity1) >> 3; for objects
                          * with an info block, its 1-based index */
} MapTile;

/* Castle/town and capturable-object positions from the tail of the file. */
typedef struct {
    uint8_t x, y, type;
} MapPos;

/* An info block (castle, hero, sign, event, sphinx, rumour...) as raw bytes. */
typedef struct {
    uint32_t offset; /* into Map.blob */
    uint16_t size;
} MapBlock;

typedef struct {
    int w, h;
    MapTile *tiles;
    MapPart *parts;
    int num_parts;
    uint8_t info[428]; /* the map info block: name, players, conditions (fheroes2 FileInfo) */
    MapPos castles[72]; /* x == 0xFF: unused */
    MapPos captures[144];
    int num_blocks;
    MapBlock *blocks; /* block i has the 1-based number i + 1 */
    uint8_t *blob;
} Map;

/* ICN file name for an ObjectIcnType, or NULL if that type is unused. */
const char *mp2_icn_name(unsigned icn_type);

/* Graphics banks: the map's ObjectIcnTypes 0..63, then the ICNs of moving objects. */
enum {
    BANK_HERO = 64,      /* + race: KNGT32 BARB32 SORC32 WRLK32 WZRD32 NECR32 */
    BANK_SHADOW = 70,    /* SHADOW32 */
    BANK_BOATSHAD = 71,
    BANK_FLAG = 72,      /* + colour: B_ G_ R_ Y_ O_ P_FLAG32 */
    BANK_BOATFLAG = 78,  /* + colour: B_BFLG32 .. P_BFLG32 */
    BANK_FROTH = 84,
    BANK_ROUTE = 85,
    BANK_ROUTERED = 86, /* ROUTE recoloured red: route steps beyond this turn */
    /* Dialogs: frame pieces, buttons, and the icons of what a hero gets. */
    BANK_BUYBUILD = 87, BANK_SYSTEM, BANK_RESOURCE, BANK_ARTIFACT, BANK_EXPMRL, BANK_PRIMSKIL, BANK_SECSKILL, BANK_REQUESTS,
    /* The panel's hero and castle lists. */
    BANK_MINIPORT, BANK_LOCATORS, BANK_PORTXTRA, BANK_MOBILITY, BANK_MANA,
    /* The panel's status box during the computer players' turns: its stone, the hourglass,
     * the crests of the player colours. */
    BANK_STONBACK, BANK_HOURGLAS, BANK_BRCREST,
    /* The Arena's choice of a primary skill (Dialog::SelectSkillFromArena). */
    BANK_XPRIMARY,
    /* Dimension Door's radar panel and its exit button (also the view world's and puzzle's buttons). */
    BANK_VIEWDDOR, BANK_LGNDXTRA,
    /* The map's right-click information (Dialog::QuickInfo): the windows of a tile, a hero and a
     * castle, the hero's small luck and morale icons. */
    BANK_QWIKINFO, BANK_QWIKHERO, BANK_QWIKTOWN, BANK_MINILKMR,
    BANK_COUNT
};
/* A hero's portrait (Hero.portrait, the fheroes2 hero id: 0 is UNKNOWN) as the frame of
 * MINIPORT and the number of PORTxxxx.ICN (ICN::getHeroPortraitIcnId: id - 1). */
#define PORTRAIT_INDEX(id) ((unsigned)(id) ? (unsigned)(id) - 1 : 0)
const char *bank_icn_name(unsigned bank); /* NULL if unused */

/* ObjectIcnType values used by game logic (fheroes2 MP2::ObjectIcnType). */
enum { ICN_BOAT32 = 6, ICN_MONS32 = 12, ICN_FLAG32 = 14, ICN_MINIMON = 20, ICN_MINIHERO = 21, ICN_ROAD = 30, ICN_STREAM = 45 };

/* The tile's main object part (fheroes2 Tile::_mainObjectPart): the last ground part in
 * render order that is not a flag. NULL if the tile has none. */
const MapPart *mp2_main_part(const Map *m, const MapTile *t);

int mp2_load(const uint8_t *data, size_t len, Map *m); /* 0 on success */
void mp2_free(Map *m);

#endif
