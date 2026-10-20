#include "world.h"

#include <stdlib.h>
#include <string.h>

#include "objinfo.h"
#include "pass.h"

#define OBJ_HERO_TILE (55 + 128) /* MP2 OBJ_HERO */
#define HERO_BLOCK_SIZE 76

/* The race of a player's kingdom as the map sets it (info bytes 38..43). Random races are
 * chosen at game setup, which does not exist yet: they become knights for now. */
static uint8_t kingdom_race(const World *w, uint8_t color)
{
    uint8_t r = color < 6 ? w->map.info[38 + color] : 7;
    return r < 6 ? r : R_KNIGHT; /* TODO: 6 multi, 7 random: decided by the game setup */
}

/* A hero standing on the map: fheroes2 Heroes::LoadFromMP2, so far the position, owner,
 * race, portrait and name. Armies, artifacts, skills and experience follow with the rules
 * that use them. */
static void place_hero(World *w, int index, unsigned sprite_index)
{
    Hero *h;
    const MapTile *t = &w->map.tiles[index];
    unsigned q = t->quantity;

    if (w->nheroes >= MAX_HEROES)
        return;
    h = &w->heroes[w->nheroes];
    memset(h, 0, sizeof *h);
    h->x = (int16_t)(index % w->map.w);
    h->y = (int16_t)(index / w->map.w);
    h->color = (uint8_t)(sprite_index / 7 < 6 ? sprite_index / 7 : C_PURPLE);
    h->race = (uint8_t)(sprite_index % 7);
    if (h->race == R_RANDOM)
        h->race = kingdom_race(w, h->color);
    h->dir = D_RIGHT;
    h->sprite = 18;
    h->path.dest = -1;
    h->move_points = 1500; /* TODO: from army speed, skills and artifacts */
    if (q >= 1 && (int)q <= w->map.num_blocks && w->map.blocks[q - 1].size == HERO_BLOCK_SIZE) {
        const uint8_t *b = w->map.blob + w->map.blocks[q - 1].offset;
        if (b[17])
            h->portrait = b[18];
        if (b[45]) {
            memcpy(h->name, b + 46, 13);
            h->name[13] = 0;
        }
    }
    w->hero_at[index] = (int16_t)(++w->nheroes);
}

int world_load(World *w, const uint8_t *mp2, size_t len)
{
    int i, n;

    memset(w, 0, sizeof *w);
    if (mp2_load(mp2, len, &w->map) != 0)
        return -1;
    n = w->map.w * w->map.h;
    w->hero_at = calloc((size_t)n, sizeof(int16_t));
    w->pass = calloc((size_t)n, sizeof(uint16_t));
    w->types = calloc((size_t)n, sizeof(uint16_t));
    if (!w->hero_at || !w->pass || !w->types) {
        world_free(w);
        return -1;
    }
    for (i = 0; i < n; i++) {
        const MapTile *t = &w->map.tiles[i];
        const MapPart *p = mp2_main_part(&w->map, t);
        if (t->object_type == OBJ_HERO_TILE && p && p->icn_type == ICN_MINIHERO)
            place_hero(w, i, p->index);
    }
    /* On the unchanged map: it takes the heroes' marker parts out itself. */
    pass_compute_ex(&w->map, w->pass, w->types);
    for (i = 0; i < w->nheroes; i++) {
        int at = world_index(w, w->heroes[i].x, w->heroes[i].y);
        w->heroes[i].under = w->types[at];
        w->types[at] = OBJ_HERO;
    }
    return 0;
}

void world_free(World *w)
{
    mp2_free(&w->map);
    free(w->hero_at);
    free(w->pass);
    free(w->types);
    memset(w, 0, sizeof *w);
}
