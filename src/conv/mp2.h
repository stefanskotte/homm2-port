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
} MapTile;

typedef struct {
    int w, h;
    MapTile *tiles;
    MapPart *parts;
    int num_parts;
} Map;

/* ICN file name for an ObjectIcnType, or NULL if that type is unused. */
const char *mp2_icn_name(unsigned icn_type);

int mp2_load(const uint8_t *data, size_t len, Map *m); /* 0 on success */
void mp2_free(Map *m);

#endif
