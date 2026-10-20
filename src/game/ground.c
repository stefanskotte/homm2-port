#include "ground.h"

#include "objinfo.h"

unsigned ground_of_terrain(unsigned t)
{
    /* Start indices of each ground in GROUND32.TIL (Maps::Ground::GroundImageStartIndex). */
    if (t < 30)
        return G_WATER;
    if (t < 92)
        return G_GRASS;
    if (t < 146)
        return G_SNOW;
    if (t < 208)
        return G_SWAMP;
    if (t < 262)
        return G_LAVA;
    if (t < 321)
        return G_DESERT;
    if (t < 361)
        return G_DIRT;
    if (t < 415)
        return G_WASTELAND;
    if (t < 432)
        return G_BEACH;
    return G_UNKNOWN;
}

unsigned ground_penalty(unsigned ground, unsigned level)
{
    unsigned r = GROUND_DEFAULT_PENALTY;
    switch (ground) {
    case G_DESERT:
        r += level == SKILL_EXPERT ? 0 : level == SKILL_ADVANCED ? 50 : level == SKILL_BASIC ? 75 : 100;
        break;
    case G_SWAMP:
        r += level == SKILL_EXPERT ? 0 : level == SKILL_ADVANCED ? 25 : level == SKILL_BASIC ? 50 : 75;
        break;
    case G_SNOW:
        r += (level == SKILL_EXPERT || level == SKILL_ADVANCED) ? 0 : level == SKILL_BASIC ? 25 : 50;
        break;
    case G_WASTELAND:
    case G_BEACH:
        r += level == SKILL_NONE ? 25 : 0;
        break;
    default:
        break;
    }
    return r;
}

unsigned ground_tile_penalty(const Map *m, int index, unsigned level)
{
    return ground_penalty(ground_of_terrain(m->tiles[index].terrain), level);
}

int tile_is_water(const Map *m, int index)
{
    return m->tiles[index].terrain < 30;
}

int tile_has_road(const Map *m, int index)
{
    const MapTile *t = &m->tiles[index];
    int i;
    for (i = 0; i < t->num_parts; i++) {
        const MapPart *p = &m->parts[t->first_part + i];
        if (p->layer != L_TOP && obj_part_is_road(p->icn_type, p->index))
            return 1;
    }
    return 0;
}

unsigned ground_move_cost(const Map *m, int from, int to, unsigned dir, unsigned level)
{
    unsigned c = (tile_has_road(m, from) && tile_has_road(m, to)) ? GROUND_ROAD_PENALTY : ground_tile_penalty(m, from, level);
    if (dir & (0x01 | 0x04 | 0x10 | 0x40)) /* Direction::isDiagonal: any corner */
        c = c * 3 / 2;
    return c;
}
