/* Map object part changes: see mapedit.h. Function names in comments are the fheroes2 originals. */
#include "mapedit.h"

#include <stdlib.h>
#include <string.h>

#include "objinfo.h"
#include "pass.h"

#define OBJ_HERO_TILE 183 /* MP2 OBJ_HERO: the editor's hero sprites, which pass.c strips itself */

static int is_water(const Map *m, int i)
{
    return m->tiles[i].terrain < 30;
}

void map_update_object_type(Map *m, int tile)
{
    MapTile *t = &m->tiles[tile];
    const MapPart *mainp = mp2_main_part(m, t), *parts = m->parts + t->first_part;
    unsigned ot, ty;
    int k, x, y, dx, dy;

    if (t->object_type == OBJ_EVENT || t->object_type == OBJ_HERO_TILE)
        return; /* events keep their type; hero start tiles are pass.c's business */
    ot = mainp ? obj_type_by_icn(mainp->icn_type, mainp->index) : OBJ_NONE;
    if (obj_is_action(ot))
        goto set;
    /* The other ground parts, latest first. */
    for (k = t->num_parts - 1; k >= 0; k--) {
        const MapPart *p = &parts[k];
        if (p->layer == L_TOP || p == mainp)
            continue;
        ty = obj_type_by_icn(p->icn_type, p->index);
        if (ty == OBJ_NONE)
            continue;
        if (obj_is_action(ty)) {
            ot = ty;
            goto set;
        }
        if (ot == OBJ_NONE)
            ot = ty;
    }
    /* Top parts, latest first. */
    for (k = t->num_parts - 1; k >= 0; k--) {
        const MapPart *p = &parts[k];
        if (p->layer != L_TOP)
            continue;
        ty = obj_type_by_icn(p->icn_type, p->index);
        if (ty != OBJ_NONE) {
            ot = ty;
            goto set;
        }
    }
    if (ot != OBJ_NONE || is_water(m, tile))
        goto set;
    /* An empty land tile next to water is coast. */
    x = tile % m->w, y = tile / m->w;
    for (dy = -1; dy <= 1; dy++)
        for (dx = -1; dx <= 1; dx++) {
            int xx = x + dx, yy = y + dy;
            if ((dx || dy) && xx >= 0 && yy >= 0 && xx < m->w && yy < m->h && is_water(m, yy * m->w + xx)) {
                ot = OBJ_COAST;
                goto set;
            }
        }
set:
    t->object_type = (uint8_t)(ot < 256 ? ot : OBJ_NONE);
}

/* Tile::removeObjectPartsByUID on the Map: the parts go; the main part is implicitly the last
 * non-flag ground part, which is what sortObjectParts picks from the layer-sorted ground parts. */
static int remove_parts(Map *m, int tile, uint32_t uid)
{
    MapTile *t = &m->tiles[tile];
    MapPart *p = m->parts + t->first_part;
    int k, n = 0;
    for (k = 0; k < t->num_parts; k++)
        if (p[k].uid != uid)
            p[n++] = p[k];
    if (n == t->num_parts)
        return 0;
    t->num_parts = (uint16_t)n;
    map_update_object_type(m, tile);
    return 1;
}

int map_remove_object(Map *m, uint32_t uid, int around_tile, int32_t *changed, int max)
{
    int32_t queue[256], done[256];
    int nq = 0, nd = 0, head, nchanged = 0, k;

    if (!uid || around_tile < 0 || around_tile >= m->w * m->h)
        return 0;
    queue[nq++] = around_tile;
    for (head = 0; head < nq; head++) {
        int c = queue[head], x, y, dx, dy;
        for (k = 0; k < nd && done[k] != c; k++)
            ;
        if (k < nd)
            continue;
        if (nd < 256)
            done[nd++] = c;
        if (!remove_parts(m, c, uid))
            continue;
        if (nchanged < max)
            changed[nchanged] = c;
        nchanged++;
        x = c % m->w, y = c / m->w;
        for (dy = -1; dy <= 1; dy++)
            for (dx = -1; dx <= 1; dx++) {
                int xx = x + dx, yy = y + dy;
                if ((dx || dy) && xx >= 0 && yy >= 0 && xx < m->w && yy < m->h && nq < 256)
                    queue[nq++] = yy * m->w + xx;
            }
    }
    return nchanged < max ? nchanged : max;
}

int map_add_part(Map *m, int tile, const MapPart *np)
{
    MapTile *t = &m->tiles[tile];
    int n = t->num_parts, pos, k;
    MapPart *a;
    uint32_t first;

    if (t->first_part + (uint32_t)n == (uint32_t)m->num_parts) {
        /* The tile's parts are the last ones: grow in place. */
        a = realloc(m->parts, (size_t)(m->num_parts + 1) * sizeof(MapPart));
        if (!a)
            return 0;
        first = t->first_part;
        m->num_parts += 1;
    } else {
        /* Move the tile's parts to the end of the array (the old slots stay unused). */
        a = realloc(m->parts, (size_t)(m->num_parts + n + 1) * sizeof(MapPart));
        if (!a)
            return 0;
        first = (uint32_t)m->num_parts;
        memcpy(a + first, a + t->first_part, (size_t)n * sizeof(MapPart));
        m->num_parts += n + 1;
    }
    m->parts = a;
    a += first;
    /* Position: top parts last; a ground part after the ground parts of a layer >= its own. */
    if (np->layer == L_TOP)
        pos = n;
    else
        for (pos = 0; pos < n && a[pos].layer != L_TOP && a[pos].layer >= np->layer; pos++)
            ;
    for (k = n; k > pos; k--)
        a[k] = a[k - 1];
    a[pos] = *np;
    t->first_part = first;
    t->num_parts = (uint16_t)(n + 1);
    return 1;
}

MapPart *map_find_part(Map *m, int tile, unsigned icn, uint32_t uid)
{
    MapTile *t = &m->tiles[tile];
    int k;
    for (k = 0; k < t->num_parts; k++) {
        MapPart *p = &m->parts[t->first_part + k];
        if (p->icn_type == icn && p->uid == uid)
            return p;
    }
    return NULL;
}

int map_update_flag(Map *m, int tile, uint8_t color, unsigned index, uint32_t uid, int top)
{
    MapPart *p;
    if (color == C_NONE) {
        MapTile *t = &m->tiles[tile];
        MapPart *a = m->parts + t->first_part;
        int k, n = 0;
        for (k = 0; k < t->num_parts; k++)
            if (!(a[k].icn_type == ICN_FLAG32 && a[k].uid == uid))
                a[n++] = a[k];
        if (n == t->num_parts)
            return 0;
        t->num_parts = (uint16_t)n;
        return 1;
    }
    p = map_find_part(m, tile, ICN_FLAG32, uid);
    if (p) {
        if (p->index == index)
            return 0;
        p->index = (uint8_t)index;
        return 1;
    }
    {
        MapPart np;
        np.icn_type = ICN_FLAG32;
        np.index = (uint8_t)index;
        np.layer = (uint8_t)(top ? L_TOP : L_OBJECT);
        np.animated = 0;
        np.uid = uid;
        return map_add_part(m, tile, &np);
    }
}

static void note(int32_t *changed, int *n, int max, int tile)
{
    int k;
    for (k = 0; k < *n; k++)
        if (changed[k] == tile)
            return;
    if (*n < max)
        changed[(*n)++] = tile;
}

static void flag_at(Map *m, int tile, uint8_t color, unsigned index, uint32_t uid, int top, int32_t *changed, int *n, int max)
{
    if (tile >= 0 && map_update_flag(m, tile, color, index, uid, top))
        note(changed, n, max, tile);
}

void map_set_ownership_flag(Map *m, int tile, unsigned type, uint8_t color, int32_t *changed, int *n, int max)
{
    const MapPart *mp = mp2_main_part(m, &m->tiles[tile]);
    uint32_t uid = mp ? mp->uid : 0;
    int x = tile % m->w, y = tile / m->w;
    int left = x > 0 ? tile - 1 : -1, right = x < m->w - 1 ? tile + 1 : -1;
    int up = y > 0 ? tile - m->w : -1, upright = y > 0 && x < m->w - 1 ? tile - m->w + 1 : -1;
    unsigned base;

    if (!uid)
        return;
    if (type == OBJ_CASTLE && color == C_NONE)
        color = 6; /* neutral castles keep grey flags (PlayerColor::UNUSED) */
    base = color < 7 ? color : 6;
    switch (type) {
    case OBJ_MINE:
        flag_at(m, tile, color, base + 14, uid, 1, changed, n, max);
        break;
    case OBJ_LIGHTHOUSE:
        flag_at(m, left, color, base + 49, uid, 0, changed, n, max);
        flag_at(m, tile, color, base + 56, uid, 0, changed, n, max);
        break;
    case OBJ_ALCHEMIST_LAB:
        flag_at(m, up, color, base + 21, uid, 1, changed, n, max);
        break;
    case OBJ_SAWMILL:
        flag_at(m, upright, color, base + 28, uid, 1, changed, n, max);
        break;
    case OBJ_CASTLE:
        flag_at(m, left, color, base * 2, uid, 1, changed, n, max);
        flag_at(m, right, color, base * 2 + 1, uid, 1, changed, n, max);
        break;
    default:
        break;
    }
}

#define MARGIN 4

void map_refresh_tiles(World *w, const int32_t *tiles, int n)
{
    const Map *m = &w->map;
    int32_t ring[9 * 64];
    int nr = 0, i, k, x0 = m->w, y0 = m->h, x1 = -1, y1 = -1, ww, wh, y;
    Map sub;
    uint16_t *pass, *types;

    for (i = 0; i < n && i < 64; i++) {
        int x = tiles[i] % m->w, yy = tiles[i] / m->w, dx, dy;
        for (dy = -1; dy <= 1; dy++)
            for (dx = -1; dx <= 1; dx++) {
                int xx = x + dx, ty = yy + dy, j;
                if (xx < 0 || ty < 0 || xx >= m->w || ty >= m->h)
                    continue;
                j = ty * m->w + xx;
                for (k = 0; k < nr && ring[k] != j; k++)
                    ;
                if (k < nr)
                    continue;
                ring[nr++] = j;
                if (xx < x0) x0 = xx;
                if (xx > x1) x1 = xx;
                if (ty < y0) y0 = ty;
                if (ty > y1) y1 = ty;
            }
    }
    if (!nr)
        return;
    x0 = x0 - MARGIN < 0 ? 0 : x0 - MARGIN;
    y0 = y0 - MARGIN < 0 ? 0 : y0 - MARGIN;
    x1 = x1 + MARGIN >= m->w ? m->w - 1 : x1 + MARGIN;
    y1 = y1 + MARGIN >= m->h ? m->h - 1 : y1 + MARGIN;
    ww = x1 - x0 + 1;
    wh = y1 - y0 + 1;

    /* A window of the map that shares its parts; no castles or info blocks (the random castles
     * pass.c resolves were resolved at load). */
    memset(&sub, 0, sizeof sub);
    memset(sub.castles, 0xFF, sizeof sub.castles);
    memset(sub.captures, 0xFF, sizeof sub.captures);
    sub.w = ww;
    sub.h = wh;
    sub.parts = m->parts;
    sub.num_parts = m->num_parts;
    sub.tiles = malloc((size_t)ww * wh * sizeof(MapTile));
    pass = malloc((size_t)ww * wh * sizeof(uint16_t));
    types = malloc((size_t)ww * wh * sizeof(uint16_t));
    if (!sub.tiles || !pass || !types) {
        free(sub.tiles);
        free(pass);
        free(types);
        return;
    }
    for (y = 0; y < wh; y++)
        memcpy(sub.tiles + (size_t)y * ww, m->tiles + (size_t)(y0 + y) * m->w + x0, (size_t)ww * sizeof(MapTile));
    pass_compute_ex(&sub, pass, types);
    for (k = 0; k < nr; k++) {
        int j = ring[k], l = (j / m->w - y0) * ww + (j % m->w - x0), h = w->hero_at ? w->hero_at[j] : 0;
        /* Deviation from fheroes2: a hero's own tile keeps its exits. Removing an object can
         * close a tile the hero stands on (Ludicrou.mx2: a chest picked up below-right of a
         * jungle tree), and fheroes2 leaves the hero stranded there for good. */
        if (h && !PASS_DIRS(pass[l]) && PASS_DIRS(w->pass[j]))
            pass[l] = (uint16_t)((pass[l] & ~DIRECTION_ALL) | PASS_DIRS(w->pass[j]));
        w->pass[j] = pass[l];
        if (h)
            w->heroes[h - 1].under = types[l];
        else
            w->types[j] = types[l];
    }
    free(sub.tiles);
    free(pass);
    free(types);
}
