#include "mp2.h"

#include <stdlib.h>
#include <string.h>

#include "io.h"

#define INFO_SIZE 428
#define TILE_SIZE 20
#define ADDON_SIZE 15

/* ObjectIcnType -> ICN, per fheroes2 (src/fheroes2/maps/mp2.h). */
static const char *const icn_names[64] = {
    NULL, NULL, NULL, NULL, NULL, NULL, "BOAT32", NULL,
    NULL, NULL, "OBJNHAUN", "OBJNARTI", "MONS32", NULL, "FLAG32", NULL,
    NULL, NULL, NULL, NULL, "MINIMON", "MINIHERO", "MTNSNOW", "MTNSWMP",
    "MTNLAVA", "MTNDSRT", "MTNDIRT", "MTNMULT", NULL, "EXTRAOVR", "ROAD", "MTNCRCK",
    "MTNGRAS", "TREJNGL", "TREEVIL", "OBJNTOWN", "OBJNTWBA", "OBJNTWSH", "OBJNTWRD", "OBJNXTRA",
    "OBJNWAT2", "OBJNMUL2", "TRESNOW", "TREFIR", "TREFALL", "STREAM", "OBJNRSRC", NULL,
    "OBJNGRA2", "TREDECI", "OBJNWATR", "OBJNGRAS", "OBJNSNOW", "OBJNSWMP", "OBJNLAVA", "OBJNDSRT",
    "OBJNDIRT", "OBJNCRCK", "OBJNLAV3", "OBJNMULT", "OBJNLAV2", "X_LOC1", "X_LOC2", "X_LOC3",
};

const char *mp2_icn_name(unsigned t)
{
    return t < 64 ? icn_names[t] : NULL;
}

/* Banks for the moving objects, numbered on from the map ICN types (see BANK_* in mp2.h). */
static const char *const extra_names[BANK_COUNT - 64] = {
    "KNGT32", "BARB32", "SORC32", "WRLK32", "WZRD32", "NECR32", "SHADOW32", "BOATSHAD",
    "B-FLAG32", "G-FLAG32", "R-FLAG32", "Y-FLAG32", "O-FLAG32", "P-FLAG32",
    "B-BFLG32", "G-BFLG32", "R-BFLG32", "Y-BFLG32", "O-BFLG32", "P-BFLG32",
    "FROTH", "ROUTE", "ROUTERED",
    "BUYBUILD", "SYSTEM", "RESOURCE", "ARTIFACT", "EXPMRL", "PRIMSKIL", "SECSKILL", "REQUESTS",
    "MINIPORT", "LOCATORS", "PORTXTRA", "MOBILITY", "MANA",
    "STONBACK", "HOURGLAS", "BRCREST", "XPRIMARY",
    "VIEWDDOR", "LGNDXTRA",
    "QWIKINFO", "QWIKHERO", "QWIKTOWN", "MINILKMR",
};

const char *bank_icn_name(unsigned t)
{
    return t < 64 ? icn_names[t] : t < BANK_COUNT ? extra_names[t - 64] : NULL;
}

const MapPart *mp2_main_part(const Map *m, const MapTile *t)
{
    int i;
    for (i = t->num_parts - 1; i >= 0; i--) {
        const MapPart *p = &m->parts[t->first_part + i];
        if (p->layer != L_TOP && p->icn_type != ICN_FLAG32)
            return p;
    }
    return NULL;
}

void mp2_free(Map *m)
{
    free(m->tiles);
    free(m->parts);
    free(m->blocks);
    free(m->blob);
    memset(m, 0, sizeof(*m));
}

/* Castles, capturable objects, then the info blocks (layout per fheroes2 World::LoadMapMP2). */
static int mp2_load_tail(const uint8_t *d, size_t len, size_t pos, Map *m)
{
    unsigned count = 0, i;
    size_t start, total = 0;

    if (pos + sizeof(m->castles) + sizeof(m->captures) + 1 > len)
        return -1;
    for (i = 0; i < 72; i++, pos += 3)
        m->castles[i].x = d[pos], m->castles[i].y = d[pos + 1], m->castles[i].type = d[pos + 2];
    for (i = 0; i < 144; i++, pos += 3)
        m->captures[i].x = d[pos], m->captures[i].y = d[pos + 1], m->captures[i].type = d[pos + 2];
    pos++; /* obelisk count */
    /* Block count: pairs (lo, hi) until a zero pair; the last non-zero one counts. */
    for (;;) {
        unsigned lo, hi;
        if (pos + 2 > len)
            return -1;
        lo = d[pos], hi = d[pos + 1];
        pos += 2;
        if (!lo && !hi)
            break;
        count = 256 * hi + lo - 1;
    }
    start = pos;
    for (i = 0; i < count; i++) {
        unsigned sz;
        if (pos + 2 > len)
            return -1;
        sz = rd_le16(d + pos);
        if (pos + 2 + sz > len)
            return -1;
        pos += 2 + sz;
        total += sz;
    }
    m->num_blocks = (int)count;
    m->blocks = xcalloc(count ? count : 1, sizeof(MapBlock));
    m->blob = xcalloc(total ? total : 1, 1);
    total = 0;
    pos = start;
    for (i = 0; i < count; i++) {
        unsigned sz = rd_le16(d + pos);
        memcpy(m->blob + total, d + pos + 2, sz);
        m->blocks[i].offset = (uint32_t)total;
        m->blocks[i].size = (uint16_t)sz;
        total += sz;
        pos += 2 + sz;
    }
    return 0;
}

int mp2_load(const uint8_t *d, size_t len, Map *m)
{
    uint32_t w, h, naddons, i;
    const uint8_t *tiles, *addons;
    int cap = 0;

    memset(m, 0, sizeof(*m));
    if (len < INFO_SIZE + 4)
        return -1;
    w = rd_le32(d + INFO_SIZE - 8);
    h = rd_le32(d + INFO_SIZE - 4);
    if (w != h || (w != 36 && w != 72 && w != 108 && w != 144))
        return -1;
    if (len < INFO_SIZE + (size_t)w * h * TILE_SIZE + 4)
        return -1;
    tiles = d + INFO_SIZE;
    naddons = rd_le32(tiles + (size_t)w * h * TILE_SIZE);
    addons = tiles + (size_t)w * h * TILE_SIZE + 4;
    if ((size_t)(addons - d) + (size_t)naddons * ADDON_SIZE > len)
        return -1;

    m->w = (int)w;
    m->h = (int)h;
    memcpy(m->info, d, INFO_SIZE);
    m->tiles = malloc((size_t)w * h * sizeof(MapTile)); /* every field is set below */
    /* At most two parts per tile and per addon (an addon in several chains: more, then PUSH
     * grows the array); one allocation, cut to size at the end. */
    cap = (int)(2 * (w * h + naddons));
    m->parts = malloc((size_t)cap * sizeof(MapPart));
    if (!m->tiles || !m->parts)
        die("out of memory reading map");

    {
        /* the parts array and its count in locals (the stores into it cannot change them) */
        MapPart *parts = m->parts, *pp;
        int np = 0;
        const uint8_t *t = tiles;
        MapTile *mt = m->tiles;
#define PUSH(nm, ix, lay, uidp)                                                                  \
    do {                                                                                              \
        if (np == cap) {                                                                              \
            cap *= 2;                                                                                 \
            if (!(parts = realloc(parts, (size_t)cap * sizeof(MapPart))))                             \
                die("out of memory reading map");                                                     \
        }                                                                                             \
        pp = &parts[np++];                                                                            \
        pp->icn_type = (uint8_t)((nm) >> 2);                                                          \
        pp->index = (uint8_t)(ix);                                                                    \
        pp->layer = (uint8_t)(lay);                                                                   \
        pp->animated = (uint8_t)((nm) & 1);                                                           \
        pp->uid = rd_le32(uidp);                                                                      \
    } while (0)
        /* (a part only for a name and an index: most tiles have none, the UIDs are not read then) */
#define PUSHES(name, index) (((name) >> 2) != 0 && (index) != 255)
        for (i = 0; i < w * h; i++, t += TILE_SIZE, mt++) {
            unsigned next0 = rd_le16(t + 10), next, guard;
            int first = np, a, b, ng;

            mt->terrain = rd_le16(t);
            mt->terrain_flags = t[8] & 3;
            mt->object_type = t[9];
            mt->quantity = (uint16_t)(((t[5] << 8) + t[4]) >> 3);
            /* Ground part of the tile itself; its layer lives in quantity1's low 2 bits. */
            if (PUSHES(t[2], t[3]))
                PUSH(t[2], t[3], t[4] & 3, t + 12);
            /* Addon chain. Addon ground names are stored halved. */
            for (next = next0, guard = 0; next && next < naddons && guard++ < 256;) {
                const uint8_t *ad = addons + (size_t)next * ADDON_SIZE;
                if (PUSHES(ad[2] * 2u, ad[3]))
                    PUSH(ad[2] * 2u, ad[3], ad[4] & 3, ad + 7);
                next = rd_le16(ad);
            }
            ng = np - first;
            /* Top parts: tile's own, then the addon chain's. */
            if (PUSHES(t[6], t[7]))
                PUSH(t[6], t[7], L_TOP, t + 16);
            for (next = next0, guard = 0; next && next < naddons && guard++ < 256;) {
                const uint8_t *ad = addons + (size_t)next * ADDON_SIZE;
                if (PUSHES(ad[5], ad[6]))
                    PUSH(ad[5], ad[6], L_TOP, ad + 11);
                next = rd_le16(ad);
            }
            /* Stable sort of the ground parts (pushed before the top ones) by layer, highest
             * (terrain) first, as the game does. */
            if (ng > 1) {
                pp = parts + first;
                for (a = 1; a < ng; a++) {
                    MapPart v = pp[a];
                    for (b = a; b > 0 && pp[b - 1].layer < v.layer; b--)
                        pp[b] = pp[b - 1];
                    pp[b] = v;
                }
            }
            mt->first_part = (uint32_t)first;
            mt->num_parts = (uint16_t)(np - first);
        }
#undef PUSHES
#undef PUSH
        m->parts = parts;
        m->num_parts = np;
    }
    if (m->num_parts < cap) {
        MapPart *np = realloc(m->parts, (size_t)(m->num_parts ? m->num_parts : 1) * sizeof(MapPart));
        if (np)
            m->parts = np;
    }
    return mp2_load_tail(d, len, (size_t)(addons - d) + (size_t)naddons * ADDON_SIZE, m);
}
