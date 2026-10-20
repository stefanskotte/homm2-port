/* The adventure map world: the map as read from its MP2 file plus everything on it that
 * the game changes, starting with the heroes. Plain C with no Amiga calls, so the rules
 * build and run on the host too.
 *
 * The rules follow fheroes2 (src/fheroes2/world, heroes), which documents how the
 * original game behaves. */
#ifndef H2_WORLD_H
#define H2_WORLD_H

#include <stddef.h>
#include <stdint.h>

#include "../conv/mp2.h"

/* Races, in MP2 order. */
enum { R_KNIGHT, R_BARBARIAN, R_SORCERESS, R_WARLOCK, R_WIZARD, R_NECROMANCER, R_RANDOM, R_NONE = 0xFF };
/* Player colours, in MP2 order. */
enum { C_BLUE, C_GREEN, C_RED, C_YELLOW, C_ORANGE, C_PURPLE, C_NONE = 0xFF };

#define MAX_HEROES 72
#define MAX_PATH 256

typedef struct {
    uint8_t dir;      /* D_* from pass.h: the step's direction */
    uint16_t penalty; /* its movement cost */
} Step;

typedef struct {
    int16_t len, done; /* steps, and how many have been walked */
    int32_t dest;      /* destination tile index, -1 if none */
    Step steps[MAX_PATH];
} Path;

typedef struct {
    int16_t x, y;
    uint8_t color, race, portrait;
    uint8_t dir;     /* D_* the hero faces */
    uint8_t sprite;  /* fheroes2 _spriteIndex: 9 frames per direction (TOP, TOP_RIGHT, RIGHT,
                      * BOTTOM_RIGHT, BOTTOM; left directions mirror the right ones) */
    uint8_t moving;
    uint16_t under;  /* main object type of its tile with the hero gone */
    char name[14];
    uint32_t move_points;
    Path path;
} Hero;

typedef struct {
    Map map;
    uint16_t *pass;   /* per tile: passability directions and static flags (pass.h) */
    uint16_t *types;  /* per tile: the live main object type (OBJ_HERO where a hero stands) */
    int16_t *hero_at; /* per tile: hero index + 1, 0 if none */
    int nheroes;
    Hero heroes[MAX_HEROES];
} World;

/* Read the map and place what is on it. 0 on success. */
int world_load(World *w, const uint8_t *mp2, size_t len);
void world_free(World *w);

static inline int world_index(const World *w, int x, int y) { return y * w->map.w + x; }

#endif
