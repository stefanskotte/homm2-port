/* Fog of war (fog.h), ported from fheroes2 (GPL-2.0-or-later). */
#include "fog.h"

#include "ground.h"

#include <stdlib.h>
#include <string.h>

#include "action.h"
#include "objinfo.h"
#include "pass.h"

int fog_init(Fog *f, int w, int h, uint8_t view_colour)
{
    size_t n = (size_t)w * h, i;
    if (w > FOG_MAX_W)
        return -1;
    f->w = w;
    f->h = h;
    f->view = view_colour < 6 ? FOG_BIT(view_colour) : 0;
    f->bits = malloc(n);
    f->dir = malloc(n * sizeof(uint16_t));
    if (!f->bits || !f->dir) {
        fog_free(f);
        return -1;
    }
    memset(f->bits, FOG_ALL_COLOURS, n);
    for (i = 0; i < n; i++)
        f->dir[i] = DIRECTION_ALL;
    for (i = 0; i < 6; i++)
        f->friends[i] = FOG_BIT(i);
    return 0;
}

void fog_set_friends(Fog *f, const World *w)
{
    int c;
    for (c = 0; c < 6; c++)
        f->friends[c] = (uint8_t)((w->cond.friends[c] | FOG_BIT(c)) & FOG_ALL_COLOURS);
}

void fog_free(Fog *f)
{
    free(f->bits);
    free(f->dir);
    f->bits = NULL;
    f->dir = NULL;
}

/* getSquaredScoutingRadiusLimit (maps/maps.cpp). */
static int32_t radius_limit(int32_t d)
{
    int32_t l;
    if (d == 7)
        return 66; /* the original game: anything in [66, 72] */
    if (d == 8)
        return 90; /* [90, 98] */
    l = (d + 1) * (d + 1);
    return d < 6 ? l - d : l;
}

/* Tile::isFog(PlayerColorsSet): fogged for all colours of the mask. */
static inline int fogged_all(uint8_t bits, uint8_t mask) { return (bits & mask) == mask; }

int fog_clear_mask(Fog *f, int x, int y, int radius, uint8_t mask)
{
    int32_t lim, x0, x1, y0, y1, xx, yy, rx0, ry0, rx1, ry1;
    int revealed = 0;
    if (radius <= 0 || x < 0 || y < 0 || x >= f->w || y >= f->h || !mask)
        return 0;
    lim = radius_limit(radius);
    y0 = y - radius < 0 ? 0 : y - radius;
    y1 = y + radius > f->h - 1 ? f->h - 1 : y + radius;
    x0 = x - radius < 0 ? 0 : x - radius;
    x1 = x + radius > f->w - 1 ? f->w - 1 : x + radius;
    rx0 = f->w, ry0 = f->h, rx1 = ry1 = -1;
    for (yy = y0; yy <= y1; yy++) {
        int32_t dy2 = (yy - y) * (yy - y);
        uint8_t *row = f->bits + (size_t)yy * f->w;
        for (xx = x0; xx <= x1; xx++) {
            int32_t dx = xx - x;
            /* TODO AI: fheroes2 tells the AI planner here (AI::Planner::revealFog) about tiles
             * newly revealed for an AI colour. */
            if (dx * dx + dy2 < lim && fogged_all(row[xx], mask)) {
                row[xx] &= (uint8_t)~mask;
                revealed++;
                if (xx < rx0)
                    rx0 = xx;
                if (xx > rx1)
                    rx1 = xx;
                if (yy < ry0)
                    ry0 = yy;
                if (yy > ry1)
                    ry1 = yy;
            }
        }
    }
    /* fheroes2 updates directions only for the human player and his allies. */
    if (revealed && (mask & f->view))
        fog_update_dirs(f, rx0 - 1, ry0 - 1, rx1 + 1, ry1 + 1);
    return revealed;
}

int fog_clear_water(Fog *f, const Map *m, uint8_t colour)
{
    int i, n = f->w * f->h, revealed = 0;
    uint8_t bit;
    if (colour >= 6 || m->w != f->w || m->h != f->h)
        return 0;
    bit = f->friends[colour]; /* Tile::ClearFog( alliedColors ) */
    for (i = 0; i < n; i++)
        if ((f->bits[i] & bit) && tile_is_water(m, i)) {
            revealed += (f->bits[i] & FOG_BIT(colour)) != 0;
            f->bits[i] &= (uint8_t)~bit;
        }
    /* Interface::GameArea::updateMapFogDirections */
    if (revealed && (bit & f->view))
        fog_update_all_dirs(f);
    return revealed;
}

int fog_clear_radius(Fog *f, int x, int y, int radius, uint8_t colour)
{
    if (colour >= 6)
        return 0; /* fheroes2 asserts: no scouting for the NONE colour */
    return fog_clear_mask(f, x, y, radius, f->friends[colour]); /* GetPlayerFriends */
}

int fog_count_to_reveal(const Fog *f, int x, int y, int radius, uint8_t colour)
{
    int32_t lim, x0, x1, y0, y1, xx, yy;
    int n = 0;
    if (radius <= 0 || x < 0 || y < 0 || x >= f->w || y >= f->h || colour >= 6)
        return 0;
    lim = radius_limit(radius);
    y0 = y - radius < 0 ? 0 : y - radius;
    y1 = y + radius > f->h - 1 ? f->h - 1 : y + radius;
    x0 = x - radius < 0 ? 0 : x - radius;
    x1 = x + radius > f->w - 1 ? f->w - 1 : x + radius;
    for (yy = y0; yy <= y1; yy++)
        for (xx = x0; xx <= x1; xx++)
            if ((xx - x) * (xx - x) + (yy - y) * (yy - y) < lim && fog_is(f, yy * f->w + xx, colour))
                n++;
    return n;
}

/* The direction of one tile for mask, off-map neighbours fogged (updateFogDirectionsInArea
 * fills its cache with 1 outside the world). */
static uint16_t dir_of(const Fog *f, int x, int y, uint8_t mask)
{
    static const int8_t dx[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
    static const int8_t dy[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
    static const uint16_t bit[8] = { D_TOP_LEFT, D_TOP, D_TOP_RIGHT, D_LEFT, D_RIGHT,
                                     D_BOTTOM_LEFT, D_BOTTOM, D_BOTTOM_RIGHT };
    uint16_t d = D_CENTER;
    int k;
    if (!fogged_all(f->bits[y * f->w + x], mask))
        return 0;
    for (k = 0; k < 8; k++) {
        int nx = x + dx[k], ny = y + dy[k];
        if (nx < 0 || ny < 0 || nx >= f->w || ny >= f->h || fogged_all(f->bits[ny * f->w + nx], mask))
            d |= bit[k];
    }
    return d;
}

uint16_t fog_direction(const Fog *f, int index, uint8_t colour)
{
    if (colour < 6 && FOG_BIT(colour) == f->view)
        return f->dir[index];
    return colour < 6 ? dir_of(f, index % f->w, index / f->w, FOG_BIT(colour)) : 0;
}

void fog_update_dirs(Fog *f, int x0, int y0, int x1, int y1)
{
    uint8_t m = f->view;
    int x, y;
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > f->w - 1)
        x1 = f->w - 1;
    if (y1 > f->h - 1)
        y1 = f->h - 1;
    /* dir_of row by row (the whole map at a hot seat player's change). Per column a 3-bit code
     * (bit 0 the tile above fogged, 1 the tile, 2 the one below; off the map counts as fogged),
     * then each tile's direction from its own and its two neighbours' codes by table. No view
     * colour: every tile fogged (all of no colours' bits are set). */
    {
        static const uint16_t tl[8] = { 0, D_TOP_LEFT, D_LEFT, D_TOP_LEFT | D_LEFT, D_BOTTOM_LEFT, D_TOP_LEFT | D_BOTTOM_LEFT,
                                        D_LEFT | D_BOTTOM_LEFT, D_TOP_LEFT | D_LEFT | D_BOTTOM_LEFT };
        static const uint16_t tm[8] = { 0, D_TOP, 0, D_TOP, D_BOTTOM, D_TOP | D_BOTTOM, D_BOTTOM, D_TOP | D_BOTTOM };
        static const uint16_t tr[8] = { 0, D_TOP_RIGHT, D_RIGHT, D_TOP_RIGHT | D_RIGHT, D_BOTTOM_RIGHT, D_TOP_RIGHT | D_BOTTOM_RIGHT,
                                        D_RIGHT | D_BOTTOM_RIGHT, D_TOP_RIGHT | D_RIGHT | D_BOTTOM_RIGHT };
        uint8_t code[FOG_MAX_W + 2], *c = code + 1;
        if (x0 > x1)
            return;
        for (y = y0; y <= y1; y++) {
            const uint8_t *row = f->bits + (size_t)y * f->w;
            const uint8_t *up = y > 0 ? row - f->w : NULL, *dn = y < f->h - 1 ? row + f->w : NULL;
            uint16_t *d = f->dir + (size_t)y * f->w;
            int xa = x0 > 0 ? x0 - 1 : 0, xb = x1 < f->w - 1 ? x1 + 1 : f->w - 1;
            if (!m) {
                for (x = x0; x <= x1; x++)
                    d[x] = DIRECTION_ALL;
                continue;
            }
            c[xa - 1] = c[xb + 1] = 7; /* (only read when off the map) */
            for (x = xa; x <= xb; x++)
                c[x] = (uint8_t)((up ? fogged_all(up[x], m) : 1) | (fogged_all(row[x], m) << 1) | ((dn ? fogged_all(dn[x], m) : 1) << 2));
            for (x = x0; x <= x1; x++)
                d[x] = (c[x] & 2) ? (uint16_t)(D_CENTER | tl[c[x - 1]] | tm[c[x]] | tr[c[x + 1]]) : 0;
        }
    }
}

void fog_update_all_dirs(Fog *f) { fog_update_dirs(f, 0, 0, f->w - 1, f->h - 1); }

void fog_set_view(Fog *f, uint8_t view_colour)
{
    fog_set_view_mask(f, view_colour < 6 ? FOG_BIT(view_colour) : 0);
}

void fog_set_view_mask(Fog *f, uint8_t mask)
{
    f->view = (uint8_t)(mask & FOG_ALL_COLOURS);
    fog_update_all_dirs(f);
}

unsigned fog_hero_scout_radius(const HeroStats *s)
{
    /* GameStatic secondary skill values: scouting { 1, 2, 3 } = the level. */
    return FOG_DIST_HEROES + herostats_skill_level(s, SK_SCOUTING) + (herostats_has_artifact(s, ART_TELESCOPE) ? 1u : 0u);
}

void fog_game_start(Fog *f, const World *w)
{
    int c, i;
    fog_set_friends(f, w);
    /* Players are sorted by colour (SortPlayers); the result does not depend on the order. */
    for (c = 0; c < 6; c++) {
        if (!w->kingdoms[c].playing)
            continue;
        for (i = 0; i < w->ncastles; i++) /* AllCastles::Scout */
            if (w->castles[i].color == c)
                fog_clear_radius(f, w->castles[i].x, w->castles[i].y, FOG_DIST_CASTLE, (uint8_t)c);
        for (i = 0; i < w->nheroes; i++) /* AllHeroes::Scout */
            if (w->heroes[i].color == c)
                fog_clear_radius(f, w->heroes[i].x, w->heroes[i].y, (int)fog_hero_scout_radius(&w->heroes[i].st), (uint8_t)c);
    }
    for (i = 0; i < w->map.w * w->map.h; i++) { /* CapturedObjects::ClearFog */
        unsigned t = w->hero_at[i] ? w->heroes[w->hero_at[i] - 1].under : w->types[i];
        uint8_t o;
        if (t != OBJ_MINE && t != OBJ_ALCHEMIST_LAB && t != OBJ_SAWMILL && t != OBJ_LIGHTHOUSE)
            continue;
        o = action_owner(w, i);
        if (o < 6 && w->kingdoms[o].playing)
            fog_clear_radius(f, i % w->map.w, i / w->map.w, FOG_DIST_CAPTURED, o);
    }
    fog_update_all_dirs(f);
}
