#include "heroview.h"

#include "../game/ground.h"
#include "assets.h"

#define OBJ_CASTLE_TILE (35 + 128)

/* First frame of the 9 for a direction; left directions use the right ones mirrored. */
static UWORD dir_base(UBYTE d)
{
    switch (d) {
    case D_TOP: return 0;
    case D_TOP_RIGHT: case D_TOP_LEFT: return 9;
    case D_RIGHT: case D_LEFT: return 18;
    case D_BOTTOM_RIGHT: case D_BOTTOM_LEFT: return 27;
    default: return 36;
    }
}

static UWORD shadow_base(UBYTE d)
{
    switch (d) {
    case D_TOP: return 0;
    case D_TOP_RIGHT: return 9;
    case D_RIGHT: return 18;
    case D_BOTTOM_RIGHT: return 27;
    case D_BOTTOM: return 36;
    case D_BOTTOM_LEFT: return 77;
    case D_LEFT: return 68;
    default: return 59;
    }
}

/* getShadowSpriteInfo on a boat: the left directions have shadows of their own */
static UWORD boat_shadow_base(UBYTE d)
{
    switch (d) {
    case D_TOP: return 0;
    case D_TOP_RIGHT: return 9;
    case D_RIGHT: return 18;
    case D_BOTTOM_RIGHT: return 27;
    case D_BOTTOM: return 36;
    case D_BOTTOM_LEFT: return 45;
    case D_LEFT: return 54;
    default: return 63;
    }
}

static BOOL is_left(UBYTE d)
{
    return d == D_TOP_LEFT || d == D_LEFT || d == D_BOTTOM_LEFT;
}

static UWORD id_or_none(LONG id)
{
    return id < 0 ? MV_NONE : (UWORD)id;
}

/* The flag bobs with the frames of a standing hero (fheroes2 getFlagSpriteInfo). */
static const BYTE flag_dy_top[9] = { 0, 2, 3, 2, 0, 1, 3, 2, 1 };
static const BYTE flag_dy_bottom[9] = { 0, -1, -2, 0, -1, -2, -3, 0, -1 };
static const BYTE flag_side[9][2] = { { 0, 0 }, { -1, 0 }, { 0, 0 }, { 1, 0 }, { 1, -1 }, { 2, -1 }, { 1, 0 }, { 0, 0 }, { 1, 0 } };
static const BYTE flag_top_side[9][2] = { { 0, 0 }, { -1, 0 }, { 0, 0 }, { -1, -1 }, { -2, -1 }, { -2, 0 }, { -1, 0 }, { 0, 0 }, { 1, 0 } };
static const BYTE flag_bottom_side[9][2] = { { 0, 0 }, { -1, 0 }, { 0, -1 }, { 2, -2 }, { 0, -2 }, { -1, -3 }, { -1, -2 }, { -1, -1 }, { 1, 0 } };

void hero_mover(const World *w, const Hero *h, ULONG anim_index, Mover *m)
{
    UWORD frame = h->sprite % 9, step = frame > 0 ? frame - 1 : 0;
    UWORD flag_frame = h->moving ? frame : (UWORD)(anim_index % 9);
    WORD px = 0, py = 0, fdx = 0, fdy = 0, lift = 1;
    BOOL flip = is_left(h->dir), boat;
    const SpriteRec *r;

    m->tx = m->nx = h->x;
    m->ty = m->ny = h->y;
    if (h->gone) {
        m->body = m->flag = m->shadow = MV_NONE;
        return;
    }
    if (h->moving && h->path.done < h->path.len) {
        UBYTE d = h->path.steps[h->path.done].dir;
        m->nx += (d & (D_TOP_RIGHT | D_RIGHT | D_BOTTOM_RIGHT)) ? 1 : (d & (D_TOP_LEFT | D_LEFT | D_BOTTOM_LEFT)) ? -1 : 0;
        m->ny += (d & (D_BOTTOM_LEFT | D_BOTTOM | D_BOTTOM_RIGHT)) ? 1 : (d & (D_TOP_LEFT | D_TOP | D_TOP_RIGHT)) ? -1 : 0;
    }
    /* fheroes2 Heroes::getCurrentPixelOffset: 4 pixels per frame after the first. */
    if (h->sprite < 45 && step) {
        if (h->dir & (D_TOP_LEFT | D_LEFT | D_BOTTOM_LEFT))
            px = (WORD)(-4 * step);
        else if (h->dir & (D_TOP_RIGHT | D_RIGHT | D_BOTTOM_RIGHT))
            px = (WORD)(4 * step);
        if (h->dir & (D_TOP_LEFT | D_TOP | D_TOP_RIGHT))
            py = (WORD)(-4 * step);
        else if (h->dir & (D_BOTTOM_LEFT | D_BOTTOM | D_BOTTOM_RIGHT))
            py = (WORD)(4 * step);
    }
    /* Heroes::isShipMaster: on the water the hero is drawn as its boat (fheroes2
     * getHeroSpritesPerTile: BOAT32, the boat flags, BOATSHAD, 11 pixels up; the flag does not
     * bob). TODO: the froth of a moving boat in deep water (FROTH). */
    boat = tile_is_water(&w->map, world_index(w, h->x, h->y));
    if (boat) {
        flag_frame = h->moving ? frame : 0;
        lift = 11;
    }
    if (!h->moving && !boat) {
        switch (h->dir) {
        case D_TOP: fdy = flag_dy_top[flag_frame]; break;
        case D_BOTTOM: fdy = flag_dy_bottom[flag_frame]; break;
        case D_LEFT: case D_RIGHT: fdx = flag_side[flag_frame][0], fdy = flag_side[flag_frame][1]; break;
        case D_TOP_LEFT: case D_TOP_RIGHT: fdx = flag_top_side[flag_frame][0], fdy = flag_top_side[flag_frame][1]; break;
        default: fdx = flag_bottom_side[flag_frame][0], fdy = flag_bottom_side[flag_frame][1]; break;
        }
    }

    m->flip = flip;
    m->in_castle = w->map.tiles[world_index(w, h->x, h->y)].object_type == OBJ_CASTLE_TILE;
    m->body = id_or_none(sprite_id(boat ? ICN_BOAT32 : BANK_HERO + (h->race < 6 ? h->race : 0), dir_base(h->dir) + frame));
    m->flag = id_or_none(sprite_id((boat ? BANK_BOATFLAG : BANK_FLAG) + (h->color < 6 ? h->color : 0), dir_base(h->dir) + flag_frame));
    m->shadow = id_or_none(boat ? sprite_id(BANK_BOATSHAD, boat_shadow_base(h->dir) + frame) : sprite_id(BANK_SHADOW, shadow_base(h->dir) + frame));

    /* Placement as in fheroes2 getHeroSpritesPerTile: one pixel up (a boat 11), mirrored
     * sprites one pixel right; shadows are not mirrored and not raised (a boat's are). */
    if (m->body != MV_NONE) {
        r = &sprites[m->body];
        m->bx = (WORD)(px + (flip ? TILE + 1 - r->ox - (WORD)r->w : r->ox));
        m->by = (WORD)(py - lift + r->oy + TILE);
    }
    if (m->flag != MV_NONE) {
        r = &sprites[m->flag];
        m->fx = (WORD)(px + (flip ? TILE + 1 - r->ox - fdx - (WORD)r->w : r->ox + fdx));
        m->fy = (WORD)(py - lift + r->oy + fdy + TILE);
    }
    if (m->shadow != MV_NONE) {
        r = &sprites[m->shadow];
        m->sx = (WORD)(px + r->ox);
        m->sy = (WORD)(py - (boat ? 11 : 0) + r->oy + TILE);
    }
}
