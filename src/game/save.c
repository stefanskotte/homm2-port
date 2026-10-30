/* Saved games: see save.h.
 *
 * Section layouts (after the header; integers big-endian, v = variable-length unsigned):
 *   'G'  u32 seed, u32 world_seed, u8 race[6], u8 human, u8 difficulty, u32 day,
 *        u8 week name, u8 week monster, u8 HERO_COUNT, u8 taken[HERO_COUNT]
 *   'K'  6 x kingdom: u8 color race control difficulty playing lost_town_days, visited_tents
 *        (u16 from version 7, u8 before), (version 2:) u8 recruit[2], u32 res[7], (version 3:) i16 focus,
 *        (version 8:) u8 handicap
 *   'C'  u8 ncastles, per castle: i16 x y, u8 color race flags, u32 buildings disabled,
 *        u32 dwelling[6], army, 14 name bytes
 *   'H'  u8 nheroes, per hero: i16 x y, u8 color race portrait dir sprite moving gone,
 *        u16 under, 14 name bytes, u32 move_points, stats, path
 *        stats: u8 id portrait race modes attack defense power knowledge level patrol_radius
 *        visited_stables, u32 experience, u16 spell_points, u8 sec_skill[8] sec_level[8]
 *        artifacts[14], u32 spells[3], army, 14 name bytes
 *        path: i16 len done, i32 dest, len x (u8 dir, u16 penalty)
 *        army: 5 x (u8 monster, u16 count)
 *   'T'  v records, v parts in them; per record: v gap (tile - previous tile - 1, previous
 *        starts at -1), u8 what (1 map tile, 2 pass, 4 types, 8 hero_at), then as present:
 *        map tile: u8 changed (1 terrain, 2 object type, 4 quantity), then u16 terrain +
 *          u8 terrain_flags, u8 object_type, u16 quantity as changed; v num_parts, per part
 *          v k: k > 0 = the fresh map's part k - 1 of this tile, 0 = a new part follows:
 *          u8 icn_type index layer animated, u32 uid;
 *        pass: u16; types: u16; hero_at: u16 (as int16)
 *   'M'  v meta count (must match the map's), v records; per record v gap (as 'T', by entry
 *        index), u8 changed (1 type, 2 color, 4 m2, 8 m0, 16 m1), then v type, u8 color,
 *        u8 m2, v m0, v m1 as changed
 *   'V'  RT_ARTIFACTS as u8 then art_status bytes, then HERO_COUNT hero lists and 6 kingdom
 *        lists: v n, n x (v tile, v type)
 *   'F'  (only with flag 1) u16 w h, u8 view, runs (v length, u8 bits) covering w * h tiles
 *   'A'  (version 4:) the advmap.h state: 6 x (u8 modes, 6 puzzle bytes), i32 ultimate tile,
 *        u8 ultimate artifact found, i8 dx dy, v nboats, per boat v tile u8 color, v nguards,
 *        per guard v tile u8 spell v count; (version 5:) 6 x (v n, n x v tile): the monsters
 *        under the Visions spell
 *   'E'  end.
 * (version 6:) with flag 8 (a campaign scenario) the header ends with u8 n and n bytes of the
 * campaign's state (campaign.h campaign_write), read before the map is loaded again. */
#include "save.h"

#include <stdlib.h>
#include <string.h>

#include "ai.h"
#include "campaign.h"
#include "gameover.h"
#include "rnd.h"
#include "tilestate.h"

#define TAG_GLOBALS 'G'
#define TAG_KINGDOMS 'K'
#define TAG_CASTLES 'C'
#define TAG_HEROES 'H'
#define TAG_TILES 'T'
#define TAG_META 'M'
#define TAG_VISITS 'V'
#define TAG_FOG 'F'
#define TAG_ADV 'A'
#define TAG_END 'E'

#define FLAG_FOG 1
#define FLAG_EXPANSION 2
#define FLAG_HOT_SEAT 4
#define FLAG_CAMPAIGN 8

#define T_MAP 1
#define T_PASS 2
#define T_TYPES 4
#define T_HERO_AT 8

#define M_TERRAIN 1
#define M_OBJTYPE 2
#define M_QUANTITY 4

#define MT_TYPE 1
#define MT_COLOR 2
#define MT_M2 4
#define MT_M0 8
#define MT_M1 16

/* ------------------------------------------------------------------ CRC-32 */

static uint32_t crc_table[256];
static int crc_ready;

uint32_t save_crc32(uint32_t crc, const uint8_t *data, uint32_t len)
{
    uint32_t i;
    if (!crc_ready) {
        uint32_t n, c;
        int k;
        for (n = 0; n < 256; n++) {
            c = n;
            for (k = 0; k < 8; k++)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            crc_table[n] = c;
        }
        crc_ready = 1;
    }
    crc = ~crc;
    for (i = 0; i < len; i++)
        crc = crc_table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

/* ------------------------------------------------------------------ seed */

static uint32_t unshift_left(uint32_t y, int k)
{
    uint32_t x = y;
    int s;
    for (s = k; s < 32; s += k)
        x ^= y << s;
    return x;
}

static uint32_t unshift_right(uint32_t y, int k)
{
    uint32_t x = y;
    int s;
    for (s = k; s < 32; s += k)
        x ^= y >> s;
    return x;
}

uint32_t save_load_seed(const World *w)
{
    /* world_load: world_seed = rnd_next(seed), and rnd_next is an invertible xorshift. */
    uint32_t x = w->world_seed, check;
    x = unshift_left(x, 5);
    x = unshift_right(x, 17);
    x = unshift_left(x, 13);
    check = x;
    if (rnd_next(&check) != w->world_seed || !x)
        return 1; /* not reached: a zero state is never produced */
    return x;
}

/* ------------------------------------------------------------------ writer */

typedef struct {
    SaveWriteFn fn;
    void *user;
    uint32_t crc;
    int err;
    uint32_t n;
    uint8_t buf[512];
} Wr;

static void wr_flush(Wr *o)
{
    if (o->n && !o->err) {
        o->crc = save_crc32(o->crc, o->buf, o->n);
        if (o->fn(o->user, o->buf, o->n) != 0)
            o->err = SAVE_ERR_IO;
    }
    o->n = 0;
}

static void w8(Wr *o, unsigned v)
{
    if (o->n == sizeof o->buf)
        wr_flush(o);
    o->buf[o->n++] = (uint8_t)v;
}

static void w16(Wr *o, unsigned v)
{
    w8(o, (v >> 8) & 0xFF);
    w8(o, v & 0xFF);
}

static void w32(Wr *o, uint32_t v)
{
    w8(o, (unsigned)(v >> 24) & 0xFF);
    w8(o, (unsigned)(v >> 16) & 0xFF);
    w8(o, (unsigned)(v >> 8) & 0xFF);
    w8(o, (unsigned)v & 0xFF);
}

static void wv(Wr *o, uint32_t v)
{
    int s = 28;
    while (s > 0 && !(v >> s))
        s -= 7;
    for (; s > 0; s -= 7)
        w8(o, 0x80 | ((unsigned)(v >> s) & 0x7F));
    w8(o, (unsigned)v & 0x7F);
}

static void wbytes(Wr *o, const void *p, unsigned n)
{
    const uint8_t *b = p;
    unsigned i;
    for (i = 0; i < n; i++)
        w8(o, b[i]);
}

/* ------------------------------------------------------------------ reader */

typedef struct {
    const uint8_t *p, *end;
    int err;
    unsigned version; /* of the save being read */
} Rd;

static unsigned r8(Rd *r)
{
    if (r->p >= r->end) {
        r->err = 1;
        return 0;
    }
    return *r->p++;
}

static unsigned r16(Rd *r)
{
    unsigned a = r8(r);
    return a << 8 | r8(r);
}

static uint32_t r32(Rd *r)
{
    uint32_t a = r16(r);
    return a << 16 | r16(r);
}

static uint32_t rv(Rd *r)
{
    uint32_t v = 0;
    unsigned b;
    int k = 0;
    do {
        b = r8(r);
        v = v << 7 | (b & 0x7F);
        if (++k > 5) {
            r->err = 1;
            return 0;
        }
    } while ((b & 0x80) && !r->err);
    return v;
}

static void rbytes(Rd *r, void *p, unsigned n)
{
    uint8_t *b = p;
    unsigned i;
    for (i = 0; i < n; i++)
        b[i] = (uint8_t)r8(r);
}

/* ------------------------------------------------------------------ structures */

static void w_army(Wr *o, const Army *a)
{
    int k;
    for (k = 0; k < ARMY_SLOTS; k++) {
        w8(o, a->t[k].monster);
        w16(o, a->t[k].count);
    }
}

static void r_army(Rd *r, Army *a)
{
    int k;
    for (k = 0; k < ARMY_SLOTS; k++) {
        a->t[k].monster = (uint8_t)r8(r);
        a->t[k].count = (uint16_t)r16(r);
    }
}

static void w_kingdom(Wr *o, const Kingdom *k)
{
    int i;
    w8(o, k->color), w8(o, k->race), w8(o, k->control), w8(o, k->difficulty);
    w8(o, k->playing), w8(o, k->lost_town_days), w16(o, k->visited_tents);
    w8(o, k->recruit[0]), w8(o, k->recruit[1]);
    for (i = 0; i < RS_COUNT; i++)
        w32(o, (uint32_t)k->res[i]);
    w16(o, (uint16_t)k->focus);
    w8(o, k->handicap);
}

static void r_kingdom(Rd *r, Kingdom *k)
{
    int i;
    k->color = (uint8_t)r8(r), k->race = (uint8_t)r8(r), k->control = (uint8_t)r8(r), k->difficulty = (uint8_t)r8(r);
    k->playing = (uint8_t)r8(r), k->lost_town_days = (uint8_t)r8(r);
    k->visited_tents = (uint16_t)(r->version >= 7 ? r16(r) : r8(r));
    if (r->version >= 2)
        k->recruit[0] = (uint8_t)r8(r), k->recruit[1] = (uint8_t)r8(r);
    else
        k->recruit[0] = k->recruit[1] = 0; /* chosen again when asked */
    for (i = 0; i < RS_COUNT; i++)
        k->res[i] = (int32_t)r32(r);
    k->focus = r->version >= 3 ? (int16_t)r16(r) : 0; /* before: the first hero or castle */
    k->handicap = (uint8_t)(r->version >= 8 ? r8(r) : HANDICAP_NONE);
}

static void w_castle(Wr *o, const Castle *c)
{
    int i;
    w16(o, (uint16_t)c->x), w16(o, (uint16_t)c->y);
    w8(o, c->color), w8(o, c->race), w8(o, c->flags);
    w32(o, c->buildings), w32(o, c->disabled);
    for (i = 0; i < CASTLE_DWELLINGS; i++)
        w32(o, c->dwelling[i]);
    w_army(o, &c->army);
    wbytes(o, c->name, sizeof c->name);
}

static void r_castle(Rd *r, Castle *c)
{
    int i;
    c->x = (int16_t)r16(r), c->y = (int16_t)r16(r);
    c->color = (uint8_t)r8(r), c->race = (uint8_t)r8(r), c->flags = (uint8_t)r8(r);
    c->buildings = r32(r), c->disabled = r32(r);
    for (i = 0; i < CASTLE_DWELLINGS; i++)
        c->dwelling[i] = r32(r);
    r_army(r, &c->army);
    rbytes(r, c->name, sizeof c->name);
}

static void w_stats(Wr *o, const HeroStats *s)
{
    int i;
    w8(o, s->id), w8(o, s->portrait), w8(o, s->race), w8(o, s->modes);
    w8(o, s->attack), w8(o, s->defense), w8(o, s->power), w8(o, s->knowledge);
    w8(o, s->level), w8(o, s->patrol_radius), w8(o, s->visited_stables);
    w32(o, s->experience);
    w16(o, s->spell_points);
    wbytes(o, s->sec_skill, HERO_SEC_SKILLS);
    wbytes(o, s->sec_level, HERO_SEC_SKILLS);
    wbytes(o, s->artifacts, HERO_ARTIFACTS);
    for (i = 0; i < HERO_SPELL_WORDS; i++)
        w32(o, s->spells[i]);
    w_army(o, &s->army);
    wbytes(o, s->name, sizeof s->name);
}

static void r_stats(Rd *r, HeroStats *s)
{
    int i;
    s->id = (uint8_t)r8(r), s->portrait = (uint8_t)r8(r), s->race = (uint8_t)r8(r), s->modes = (uint8_t)r8(r);
    s->attack = (uint8_t)r8(r), s->defense = (uint8_t)r8(r), s->power = (uint8_t)r8(r), s->knowledge = (uint8_t)r8(r);
    s->level = (uint8_t)r8(r), s->patrol_radius = (uint8_t)r8(r), s->visited_stables = (uint8_t)r8(r);
    s->experience = r32(r);
    s->spell_points = (uint16_t)r16(r);
    rbytes(r, s->sec_skill, HERO_SEC_SKILLS);
    rbytes(r, s->sec_level, HERO_SEC_SKILLS);
    rbytes(r, s->artifacts, HERO_ARTIFACTS);
    for (i = 0; i < HERO_SPELL_WORDS; i++)
        s->spells[i] = r32(r);
    r_army(r, &s->army);
    rbytes(r, s->name, sizeof s->name);
    if (s->id >= HERO_COUNT)
        r->err = 1;
}

static void w_hero(Wr *o, const Hero *h)
{
    int i;
    w16(o, (uint16_t)h->x), w16(o, (uint16_t)h->y);
    w8(o, h->color), w8(o, h->race), w8(o, h->portrait), w8(o, h->dir), w8(o, h->sprite), w8(o, h->moving), w8(o, h->gone);
    w16(o, h->under);
    wbytes(o, h->name, sizeof h->name);
    w32(o, h->move_points);
    w_stats(o, &h->st);
    w16(o, (uint16_t)h->path.len), w16(o, (uint16_t)h->path.done);
    w32(o, (uint32_t)h->path.dest);
    for (i = 0; i < h->path.len && i < MAX_PATH; i++) {
        w8(o, h->path.steps[i].dir);
        w16(o, h->path.steps[i].penalty);
    }
}

static void r_hero(Rd *r, Hero *h)
{
    int i;
    memset(h, 0, sizeof *h);
    h->x = (int16_t)r16(r), h->y = (int16_t)r16(r);
    h->color = (uint8_t)r8(r), h->race = (uint8_t)r8(r), h->portrait = (uint8_t)r8(r), h->dir = (uint8_t)r8(r);
    h->sprite = (uint8_t)r8(r), h->moving = (uint8_t)r8(r), h->gone = (uint8_t)r8(r);
    h->under = (uint16_t)r16(r);
    rbytes(r, h->name, sizeof h->name);
    h->move_points = r32(r);
    r_stats(r, &h->st);
    h->path.len = (int16_t)r16(r), h->path.done = (int16_t)r16(r);
    h->path.dest = (int32_t)r32(r);
    if (h->path.len < 0 || h->path.len > MAX_PATH) {
        r->err = 1;
        return;
    }
    for (i = 0; i < h->path.len; i++) {
        h->path.steps[i].dir = (uint8_t)r8(r);
        h->path.steps[i].penalty = (uint16_t)r16(r);
    }
}

/* ------------------------------------------------------------------ tiles */

static int part_eq(const MapPart *a, const MapPart *b)
{
    return a->icn_type == b->icn_type && a->index == b->index && a->layer == b->layer && a->animated == b->animated && a->uid == b->uid;
}

static int maptile_changed(const Map *m, const Map *ref, int i)
{
    const MapTile *a = &m->tiles[i], *b = &ref->tiles[i];
    int k;
    if (a->terrain != b->terrain || a->terrain_flags != b->terrain_flags || a->object_type != b->object_type || a->quantity != b->quantity ||
        a->num_parts != b->num_parts)
        return 1;
    for (k = 0; k < a->num_parts; k++)
        if (!part_eq(&m->parts[a->first_part + k], &ref->parts[b->first_part + k]))
            return 1;
    return 0;
}

static unsigned tile_what(const World *w, const World *ref, int i)
{
    unsigned what = 0;
    if (maptile_changed(&w->map, &ref->map, i))
        what |= T_MAP;
    if (w->pass[i] != ref->pass[i])
        what |= T_PASS;
    if (w->types[i] != ref->types[i])
        what |= T_TYPES;
    if (w->hero_at[i] != ref->hero_at[i])
        what |= T_HERO_AT;
    return what;
}

static void w_tiles(Wr *o, const World *w, const World *ref)
{
    int n = w->map.w * w->map.h, i, prev = -1;
    uint32_t records = 0, parts = 0;
    for (i = 0; i < n; i++) {
        unsigned what = tile_what(w, ref, i);
        if (what)
            records++;
        if (what & T_MAP)
            parts += w->map.tiles[i].num_parts;
    }
    w8(o, TAG_TILES);
    wv(o, records);
    wv(o, parts);
    for (i = 0; i < n; i++) {
        unsigned what = tile_what(w, ref, i);
        if (!what)
            continue;
        wv(o, (uint32_t)(i - prev - 1));
        prev = i;
        w8(o, what);
        if (what & T_MAP) {
            const MapTile *t = &w->map.tiles[i], *rt = &ref->map.tiles[i];
            const MapPart *rp = ref->map.parts + rt->first_part;
            unsigned sub = (t->terrain != rt->terrain || t->terrain_flags != rt->terrain_flags ? M_TERRAIN : 0) |
                           (t->object_type != rt->object_type ? M_OBJTYPE : 0) | (t->quantity != rt->quantity ? M_QUANTITY : 0);
            int k, q;
            w8(o, sub);
            if (sub & M_TERRAIN)
                w16(o, t->terrain), w8(o, t->terrain_flags);
            if (sub & M_OBJTYPE)
                w8(o, t->object_type);
            if (sub & M_QUANTITY)
                w16(o, t->quantity);
            wv(o, t->num_parts);
            for (k = 0; k < t->num_parts; k++) {
                const MapPart *p = &w->map.parts[t->first_part + k];
                for (q = 0; q < rt->num_parts && !part_eq(p, &rp[q]); q++)
                    ;
                if (q < rt->num_parts) { /* a part the fresh map has there */
                    wv(o, (uint32_t)q + 1);
                    continue;
                }
                wv(o, 0);
                w8(o, p->icn_type), w8(o, p->index), w8(o, p->layer), w8(o, p->animated);
                w32(o, p->uid);
            }
        }
        if (what & T_PASS)
            w16(o, w->pass[i]);
        if (what & T_TYPES)
            w16(o, w->types[i]);
        if (what & T_HERO_AT)
            w16(o, (uint16_t)w->hero_at[i]);
    }
}

static int r_tiles(Rd *r, World *w)
{
    int n = w->map.w * w->map.h, i = -1;
    uint32_t records = rv(r), parts = rv(r), k, used = 0;
    MapPart *np;
    if (r->err || records > (uint32_t)n || parts > 0xFFFFFFu)
        return SAVE_ERR_FORMAT;
    np = realloc(w->map.parts, (size_t)(w->map.num_parts + parts + 1) * sizeof(MapPart));
    if (!np)
        return SAVE_ERR_MEM;
    w->map.parts = np;
    for (k = 0; k < records; k++) {
        unsigned what;
        i += (int)rv(r) + 1;
        what = r8(r);
        if (r->err || i < 0 || i >= n)
            return SAVE_ERR_FORMAT;
        if (what & T_MAP) {
            MapTile *t = &w->map.tiles[i];
            /* w is the freshly loaded map: the tile's parts are still the reference ones. */
            uint32_t rfirst = t->first_part, rn = t->num_parts, nparts, q;
            unsigned sub = r8(r);
            if (sub & M_TERRAIN)
                t->terrain = (uint16_t)r16(r), t->terrain_flags = (uint8_t)r8(r);
            if (sub & M_OBJTYPE)
                t->object_type = (uint8_t)r8(r);
            if (sub & M_QUANTITY)
                t->quantity = (uint16_t)r16(r);
            nparts = rv(r);
            if (r->err || nparts > 0xFFFFu || used + nparts > parts)
                return SAVE_ERR_FORMAT;
            t->first_part = (uint32_t)w->map.num_parts + used;
            t->num_parts = (uint16_t)nparts;
            for (q = 0; q < nparts; q++) {
                MapPart *p = &w->map.parts[t->first_part + q];
                uint32_t from = rv(r);
                if (from) {
                    if (from > rn)
                        return SAVE_ERR_FORMAT;
                    *p = w->map.parts[rfirst + from - 1];
                    continue;
                }
                p->icn_type = (uint8_t)r8(r), p->index = (uint8_t)r8(r), p->layer = (uint8_t)r8(r), p->animated = (uint8_t)r8(r);
                p->uid = r32(r);
            }
            used += nparts;
        }
        if (what & T_PASS)
            w->pass[i] = (uint16_t)r16(r);
        if (what & T_TYPES)
            w->types[i] = (uint16_t)r16(r);
        if (what & T_HERO_AT)
            w->hero_at[i] = (int16_t)r16(r);
    }
    if (r->err || used != parts)
        return SAVE_ERR_FORMAT;
    w->map.num_parts += (int)parts;
    return SAVE_OK;
}

/* ------------------------------------------------------------------ tile state */

static int meta_eq(const TileMeta *a, const TileMeta *b)
{
    return a->tile == b->tile && a->type == b->type && a->color == b->color && a->m2 == b->m2 && a->m0 == b->m0 && a->m1 == b->m1;
}

static int w_meta(Wr *o, const TileState *s, const TileState *rs)
{
    int k, prev = -1;
    uint32_t records = 0;
    if (s->n != rs->n)
        return SAVE_ERR_FORMAT;
    for (k = 0; k < s->n; k++) {
        if (s->meta[k].tile != rs->meta[k].tile)
            return SAVE_ERR_FORMAT;
        records += !meta_eq(&s->meta[k], &rs->meta[k]);
    }
    w8(o, TAG_META);
    wv(o, (uint32_t)s->n);
    wv(o, records);
    for (k = 0; k < s->n; k++) {
        const TileMeta *t = &s->meta[k];
        if (meta_eq(t, &rs->meta[k]))
            continue;
        wv(o, (uint32_t)(k - prev - 1));
        prev = k;
        {
            const TileMeta *u = &rs->meta[k];
            unsigned what = (t->type != u->type ? MT_TYPE : 0) | (t->color != u->color ? MT_COLOR : 0) | (t->m2 != u->m2 ? MT_M2 : 0) |
                            (t->m0 != u->m0 ? MT_M0 : 0) | (t->m1 != u->m1 ? MT_M1 : 0);
            w8(o, what);
            if (what & MT_TYPE)
                wv(o, t->type);
            if (what & MT_COLOR)
                w8(o, t->color);
            if (what & MT_M2)
                w8(o, t->m2);
            if (what & MT_M0)
                wv(o, t->m0);
            if (what & MT_M1)
                wv(o, t->m1);
        }
    }
    return SAVE_OK;
}

static int r_meta(Rd *r, TileState *s)
{
    uint32_t n = rv(r), records = rv(r), j;
    unsigned what;
    int k = -1;
    if (r->err || n != (uint32_t)s->n || records > n)
        return SAVE_ERR_FORMAT;
    for (j = 0; j < records; j++) {
        TileMeta *t;
        k += (int)rv(r) + 1;
        if (r->err || k < 0 || k >= s->n)
            return SAVE_ERR_FORMAT;
        t = &s->meta[k];
        what = r8(r);
        if (what & MT_TYPE)
            t->type = (uint16_t)rv(r);
        if (what & MT_COLOR)
            t->color = (uint8_t)r8(r);
        if (what & MT_M2)
            t->m2 = (uint8_t)r8(r);
        if (what & MT_M0)
            t->m0 = rv(r);
        if (what & MT_M1)
            t->m1 = rv(r);
    }
    return r->err ? SAVE_ERR_FORMAT : SAVE_OK;
}

static void w_list(Wr *o, const VisitList *l)
{
    int i;
    wv(o, (uint32_t)l->n);
    for (i = 0; i < l->n; i++) {
        wv(o, (uint32_t)l->v[i].tile);
        wv(o, l->v[i].type);
    }
}

static int r_list(Rd *r, VisitList *l)
{
    uint32_t n = rv(r), i;
    if (r->err || n > 0x100000u)
        return SAVE_ERR_FORMAT;
    free(l->v);
    l->v = NULL;
    l->n = l->cap = 0;
    if (!n)
        return SAVE_OK;
    l->v = malloc((size_t)n * sizeof *l->v);
    if (!l->v)
        return SAVE_ERR_MEM;
    l->cap = (int)n;
    for (i = 0; i < n; i++) {
        l->v[i].tile = (int32_t)rv(r);
        l->v[i].type = (uint16_t)rv(r);
    }
    l->n = (int)n;
    return r->err ? SAVE_ERR_FORMAT : SAVE_OK;
}

static void w_visits(Wr *o, const TileState *s)
{
    int k;
    w8(o, TAG_VISITS);
    w8(o, RT_ARTIFACTS);
    wbytes(o, s->art_status, RT_ARTIFACTS);
    for (k = 0; k < HERO_COUNT; k++)
        w_list(o, &s->hero_visits[k]);
    for (k = 0; k < 6; k++)
        w_list(o, &s->kingdom_visits[k]);
}

static int r_visits(Rd *r, TileState *s)
{
    int k, e;
    if (r8(r) != RT_ARTIFACTS)
        return SAVE_ERR_FORMAT;
    rbytes(r, s->art_status, RT_ARTIFACTS);
    for (k = 0; k < HERO_COUNT; k++)
        if ((e = r_list(r, &s->hero_visits[k])) != SAVE_OK)
            return e;
    for (k = 0; k < 6; k++)
        if ((e = r_list(r, &s->kingdom_visits[k])) != SAVE_OK)
            return e;
    return SAVE_OK;
}

/* ------------------------------------------------------------------ fog */

/* ------------------------------------------------------------------ the adventure map state */

static void w_adv(Wr *o, const AdvState *a)
{
    int i;
    w8(o, TAG_ADV);
    for (i = 0; i < 6; i++) {
        w8(o, a->modes[i]);
        wbytes(o, a->puzzle[i], PUZZLE_PIECES / 8);
    }
    w32(o, (uint32_t)a->ultimate_tile);
    w8(o, a->ultimate_art);
    w8(o, a->ultimate_found);
    w8(o, (uint8_t)a->ultimate_dx), w8(o, (uint8_t)a->ultimate_dy);
    wv(o, (uint32_t)a->nboats);
    for (i = 0; i < a->nboats; i++) {
        wv(o, (uint32_t)a->boats[i].tile);
        w8(o, a->boats[i].color);
    }
    wv(o, (uint32_t)a->nguards);
    for (i = 0; i < a->nguards; i++) {
        wv(o, (uint32_t)a->guards[i].tile);
        w8(o, a->guards[i].spell);
        wv(o, a->guards[i].count);
    }
    for (i = 0; i < 6; i++) {
        int k;
        wv(o, a->nvision[i]);
        for (k = 0; k < a->nvision[i]; k++)
            wv(o, (uint32_t)a->vision[i][k]);
    }
}

static int r_adv(Rd *r, AdvState *a, const World *w)
{
    int i, n = w->map.w * w->map.h;
    uint32_t k;
    for (i = 0; i < 6; i++) {
        a->modes[i] = (uint8_t)r8(r);
        rbytes(r, a->puzzle[i], PUZZLE_PIECES / 8);
    }
    a->ultimate_tile = (int32_t)r32(r);
    a->ultimate_art = (uint8_t)r8(r);
    a->ultimate_found = (uint8_t)r8(r);
    a->ultimate_dx = (int8_t)r8(r), a->ultimate_dy = (int8_t)r8(r);
    k = rv(r);
    if (k > ADV_BOATS || a->ultimate_tile < -1 || a->ultimate_tile >= n)
        return SAVE_ERR_FORMAT;
    a->nboats = (int)k;
    for (i = 0; i < a->nboats; i++) {
        a->boats[i].tile = (int32_t)rv(r);
        a->boats[i].color = (uint8_t)r8(r);
    }
    k = rv(r);
    if (k > ADV_GUARDS)
        return SAVE_ERR_FORMAT;
    a->nguards = (int)k;
    for (i = 0; i < a->nguards; i++) {
        a->guards[i].tile = (int32_t)rv(r);
        a->guards[i].spell = (uint8_t)r8(r);
        a->guards[i].count = (uint16_t)rv(r);
    }
    for (i = 0; i < 6; i++) {
        uint32_t j;
        a->nvision[i] = 0;
        if (r->version < 5)
            continue; /* before: none (they last a day) */
        k = rv(r);
        if (k > ADV_VISION)
            return SAVE_ERR_FORMAT;
        a->nvision[i] = (uint8_t)k;
        for (j = 0; j < k; j++) {
            a->vision[i][j] = (int32_t)rv(r);
            if (a->vision[i][j] >= n)
                return SAVE_ERR_FORMAT;
        }
    }
    return r->err ? SAVE_ERR_FORMAT : SAVE_OK;
}

static void w_fog(Wr *o, const Fog *f)
{
    uint32_t n = (uint32_t)f->w * (uint32_t)f->h, i = 0;
    w8(o, TAG_FOG);
    w16(o, (unsigned)f->w);
    w16(o, (unsigned)f->h);
    w8(o, f->view);
    while (i < n) {
        uint32_t j = i + 1;
        while (j < n && f->bits[j] == f->bits[i])
            j++;
        wv(o, j - i);
        w8(o, f->bits[i]);
        i = j;
    }
}

static int r_fog(Rd *r, Fog *f, const World *w)
{
    uint32_t n, i = 0;
    unsigned fw = r16(r), fh = r16(r), view = r8(r);
    if (r->err || fw != (unsigned)w->map.w || fh != (unsigned)w->map.h)
        return SAVE_ERR_FORMAT;
    if (!f) { /* skip it */
        n = fw * fh;
        while (i < n && !r->err) {
            uint32_t run = rv(r);
            r8(r);
            if (!run)
                return SAVE_ERR_FORMAT;
            i += run;
        }
        return r->err || i != n ? SAVE_ERR_FORMAT : SAVE_OK;
    }
    if (fog_init(f, (int)fw, (int)fh, C_NONE) != 0)
        return SAVE_ERR_MEM;
    fog_set_friends(f, w); /* (the map's alliances) */
    f->view = (uint8_t)view;
    n = fw * fh;
    while (i < n) {
        uint32_t run = rv(r);
        unsigned v = r8(r);
        if (r->err || !run || run > n - i)
            return SAVE_ERR_FORMAT;
        memset(f->bits + i, (int)v, run);
        i += run;
    }
    fog_update_all_dirs(f);
    return SAVE_OK;
}

/* ------------------------------------------------------------------ save */

int save_write_ref(const World *w, const Fog *fog, const SaveMapFile *map, const World *ref, SaveWriteFn fn, void *user)
{
    Wr *o;
    const TileState *s = tilestate_of(w), *rs = tilestate_of(ref);
    size_t namelen = map->name ? strlen(map->name) : 0;
    int i, e;
    uint32_t crc;

    if (!s || !rs || ref->map.w != w->map.w || ref->map.h != w->map.h || ref->world_seed != w->world_seed ||
        ref->nheroes > w->nheroes || (fog && (fog->w != w->map.w || fog->h != w->map.h)))
        return SAVE_ERR_FORMAT;
    o = malloc(sizeof *o);
    if (!o)
        return SAVE_ERR_MEM;
    o->fn = fn;
    o->user = user;
    o->crc = 0;
    o->err = 0;
    o->n = 0;
    if (namelen > 255)
        namelen = 255;

    wbytes(o, "H2SV", 4);
    w16(o, SAVE_VERSION);
    w8(o, (fog ? FLAG_FOG : 0) | (map->expansion ? FLAG_EXPANSION : 0) | (world_hot_seat(w) ? FLAG_HOT_SEAT : 0) |
              (campaign.active ? FLAG_CAMPAIGN : 0));
    w8(o, (unsigned)namelen);
    wbytes(o, map->name, (unsigned)namelen);
    w32(o, save_crc32(0, map->mp2, map->len));
    w32(o, map->len);
    w32(o, save_load_seed(w));
    w16(o, (unsigned)w->map.w);
    w16(o, (unsigned)w->map.h);
    w32(o, w->day);
    if (campaign.active) {
        uint8_t cb[CAMPAIGN_SAVE_MAX];
        int cn = campaign_write(&campaign, cb);
        w8(o, (unsigned)cn);
        wbytes(o, cb, (unsigned)cn);
    }

    w8(o, TAG_GLOBALS);
    w32(o, w->seed);
    w32(o, w->world_seed);
    wbytes(o, w->race, 6);
    w8(o, w->human);
    w8(o, w->difficulty);
    w32(o, w->day);
    w8(o, w->week.name);
    w8(o, w->week.monster);
    w8(o, HERO_COUNT);
    wbytes(o, w->taken, HERO_COUNT);

    w8(o, TAG_KINGDOMS);
    for (i = 0; i < 6; i++)
        w_kingdom(o, &w->kingdoms[i]);

    w8(o, TAG_CASTLES);
    w8(o, (unsigned)w->ncastles);
    for (i = 0; i < w->ncastles; i++)
        w_castle(o, &w->castles[i]);

    w8(o, TAG_HEROES);
    w8(o, (unsigned)w->nheroes);
    for (i = 0; i < w->nheroes; i++)
        w_hero(o, &w->heroes[i]);

    w_tiles(o, w, ref);
    e = w_meta(o, s, rs);
    w_visits(o, s);
    if (fog)
        w_fog(o, fog);
    w_adv(o, &s->adv);
    w8(o, TAG_END);

    wr_flush(o);
    crc = o->crc;
    o->buf[0] = (uint8_t)(crc >> 24), o->buf[1] = (uint8_t)(crc >> 16), o->buf[2] = (uint8_t)(crc >> 8), o->buf[3] = (uint8_t)crc;
    if (!o->err && fn(user, o->buf, 4) != 0)
        o->err = SAVE_ERR_IO;
    e = e ? e : o->err;
    free(o);
    return e;
}

int save_write(const World *w, const Fog *fog, const SaveMapFile *map, SaveWriteFn fn, void *user)
{
    World *ref = malloc(sizeof *ref);
    int e;
    if (!ref)
        return SAVE_ERR_MEM;
    if (world_load(ref, map->mp2, map->len, map->expansion, save_load_seed(w)) != 0) {
        free(ref);
        return SAVE_ERR_MAP;
    }
    e = save_write_ref(w, fog, map, ref, fn, user);
    world_free(ref);
    free(ref);
    return e;
}

typedef struct {
    uint8_t *d;
    uint32_t n, cap;
} MemOut;

static int mem_write(void *user, const uint8_t *data, uint32_t len)
{
    MemOut *m = user;
    if (m->n + len > m->cap) {
        uint32_t cap = m->cap ? m->cap * 2 : 16384;
        uint8_t *d;
        while (cap < m->n + len)
            cap *= 2;
        d = realloc(m->d, cap);
        if (!d)
            return 1;
        m->d = d;
        m->cap = cap;
    }
    memcpy(m->d + m->n, data, len);
    m->n += len;
    return 0;
}

int save_write_mem(const World *w, const Fog *fog, const SaveMapFile *map, uint8_t **out, uint32_t *len)
{
    MemOut m;
    int e;
    memset(&m, 0, sizeof m);
    e = save_write(w, fog, map, mem_write, &m);
    if (e) {
        free(m.d);
        *out = NULL;
        *len = 0;
        return e == SAVE_ERR_IO ? SAVE_ERR_MEM : e;
    }
    *out = m.d;
    *len = m.n;
    return SAVE_OK;
}

/* ------------------------------------------------------------------ load */

static int read_header(Rd *r, const uint8_t *data, uint32_t len, SaveInfo *info)
{
    uint32_t stored;
    unsigned flags, n;
    if (len < 4 + 2 + 2 + 4 * 3 + 4 + 4 + 4 + 1 || memcmp(data, "H2SV", 4) != 0)
        return SAVE_ERR_FORMAT;
    stored = (uint32_t)data[len - 4] << 24 | (uint32_t)data[len - 3] << 16 | (uint32_t)data[len - 2] << 8 | data[len - 1];
    r->p = data + 4;
    r->end = data + len - 4;
    r->err = 0;
    r->version = r16(r);
    if (r->version < 1 || r->version > SAVE_VERSION)
        return SAVE_ERR_VERSION;
    if (save_crc32(0, data, len - 4) != stored)
        return SAVE_ERR_CRC;
    memset(info, 0, sizeof *info);
    flags = r8(r);
    n = r8(r);
    rbytes(r, info->name, n);
    info->name[n] = 0;
    info->map_crc = r32(r);
    info->map_len = r32(r);
    info->seed = r32(r);
    info->w = r16(r);
    info->h = r16(r);
    info->day = r32(r);
    info->has_fog = (flags & FLAG_FOG) != 0;
    info->expansion = (flags & FLAG_EXPANSION) != 0;
    info->hot_seat = (flags & FLAG_HOT_SEAT) != 0;
    info->campaign = r->version >= 6 && (flags & FLAG_CAMPAIGN) != 0;
    if (info->campaign) {
        info->campaign_len = (uint8_t)r8(r);
        if (info->campaign_len > CAMPAIGN_SAVE_MAX)
            return SAVE_ERR_FORMAT;
        rbytes(r, info->campaign_data, info->campaign_len);
    }
    return r->err ? SAVE_ERR_FORMAT : SAVE_OK;
}

int save_peek(const uint8_t *data, uint32_t len, SaveInfo *info)
{
    Rd r;
    return read_header(&r, data, len, info);
}

static int expect(Rd *r, unsigned tag)
{
    return r8(r) == tag && !r->err;
}

static int read_body(Rd *r, World *w, Fog *fog, const SaveInfo *info, int *fog_inited)
{
    TileState *s = tilestate_of(w);
    int i, n, e;

    if (!s || (unsigned)w->map.w != info->w || (unsigned)w->map.h != info->h)
        return SAVE_ERR_MAP;

    if (!expect(r, TAG_GLOBALS))
        return SAVE_ERR_FORMAT;
    w->seed = r32(r);
    if (r32(r) != w->world_seed)
        return SAVE_ERR_MAP;
    rbytes(r, w->race, 6);
    w->human = (uint8_t)r8(r);
    w->difficulty = (uint8_t)r8(r);
    w->day = r32(r);
    w->week.name = (uint8_t)r8(r);
    w->week.monster = (uint8_t)r8(r);
    if (r8(r) != HERO_COUNT)
        return SAVE_ERR_FORMAT;
    rbytes(r, w->taken, HERO_COUNT);

    if (!expect(r, TAG_KINGDOMS))
        return SAVE_ERR_FORMAT;
    for (i = 0; i < 6; i++)
        r_kingdom(r, &w->kingdoms[i]);

    if (!expect(r, TAG_CASTLES))
        return SAVE_ERR_FORMAT;
    n = (int)r8(r);
    if (n != w->ncastles) /* castles are fixed by the map */
        return SAVE_ERR_FORMAT;
    for (i = 0; i < n; i++)
        r_castle(r, &w->castles[i]);

    if (!expect(r, TAG_HEROES))
        return SAVE_ERR_FORMAT;
    n = (int)r8(r);
    if (n > MAX_HEROES || n < w->nheroes)
        return SAVE_ERR_FORMAT;
    for (i = 0; i < n; i++)
        r_hero(r, &w->heroes[i]);
    for (; i < MAX_HEROES; i++)
        memset(&w->heroes[i], 0, sizeof w->heroes[i]);
    w->nheroes = n;
    if (r->err)
        return SAVE_ERR_FORMAT;

    if (!expect(r, TAG_TILES))
        return SAVE_ERR_FORMAT;
    if ((e = r_tiles(r, w)) != SAVE_OK)
        return e;
    if (!expect(r, TAG_META))
        return SAVE_ERR_FORMAT;
    if ((e = r_meta(r, s)) != SAVE_OK)
        return e;
    if (!expect(r, TAG_VISITS))
        return SAVE_ERR_FORMAT;
    if ((e = r_visits(r, s)) != SAVE_OK)
        return e;
    if (info->has_fog) {
        if (!expect(r, TAG_FOG))
            return SAVE_ERR_FORMAT;
        *fog_inited = fog != NULL;
        if ((e = r_fog(r, fog, w)) != SAVE_OK)
            return e;
    }
    if (r->version >= 4) {
        if (!expect(r, TAG_ADV))
            return SAVE_ERR_FORMAT;
        if ((e = r_adv(r, &s->adv, w)) != SAVE_OK)
            return e;
    } /* before: the state world_load set up (no puzzle pieces, neutral boats, no guardians) */
    if (!expect(r, TAG_END) || r->p != r->end)
        return SAVE_ERR_FORMAT;
    /* Sanity: heroes stand where hero_at says. */
    for (i = 0; i < w->nheroes; i++) {
        const Hero *h = &w->heroes[i];
        if (h->gone)
            continue;
        if (h->x < 0 || h->y < 0 || h->x >= w->map.w || h->y >= w->map.h || w->hero_at[world_index(w, h->x, h->y)] != i + 1)
            return SAVE_ERR_FORMAT;
    }
    /* The end-of-game state is the map's (world_load) but for the kingdoms already out. */
    gameover_after_load(w);
    return SAVE_OK;
}

int save_read(World *w, Fog *fog, const uint8_t *data, uint32_t len, const uint8_t *mp2, uint32_t mp2_len)
{
    return save_read_ex(w, fog, data, len, mp2, mp2_len, 0);
}

int save_read_ex(World *w, Fog *fog, const uint8_t *data, uint32_t len, const uint8_t *mp2, uint32_t mp2_len, int map_checked)
{
    SaveInfo info;
    Rd r;
    int e, fog_inited = 0;

    if (fog) {
        fog->bits = NULL;
        fog->dir = NULL;
    }
    memset(w, 0, sizeof *w);
    if ((e = read_header(&r, data, len, &info)) != SAVE_OK)
        return e;
    if (mp2_len != info.map_len || (!map_checked && save_crc32(0, mp2, mp2_len) != info.map_crc))
        return SAVE_ERR_MAP;
    /* a campaign scenario: its state first, the map loads as it did (the Ultimate Artifact,
     * the alliances) */
    if (info.campaign) {
        if (campaign_read(&campaign, info.campaign_data, info.campaign_len) != 0)
            return SAVE_ERR_FORMAT;
        campaign.active = 1;
    } else
        campaign.active = 0;
    ai_release(); /* the AI's caches may belong to a World at this address */
    if (world_load(w, mp2, mp2_len, info.expansion, info.seed) != 0) {
        world_free(w);
        return SAVE_ERR_MEM;
    }
    e = read_body(&r, w, fog, &info, &fog_inited);
    if (e != SAVE_OK) {
        world_free(w);
        if (fog_inited)
            fog_free(fog);
        return e;
    }
    return SAVE_OK;
}
