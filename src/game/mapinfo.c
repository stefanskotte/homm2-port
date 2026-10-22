/* Map headers for the scenario list (see mapinfo.h). */
#include "mapinfo.h"

#include <string.h>

#include "castle.h"
#include "gamedefs.h"

static unsigned le16(const uint8_t *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }

/* fheroes2 StreamBase::getString: up to n bytes, ends at the first NUL. */
static void get_string(char *out, const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n && p[i]; i++)
        out[i] = (char)p[i];
    out[i] = 0;
}

int mapinfo_read(const uint8_t *hdr, size_t len, MapInfo *mi)
{
    int c;
    memset(mi, 0, sizeof *mi);
    if (len < MAPINFO_HEADER || hdr[0] != 0x5C || hdr[1] || hdr[2] || hdr[3])
        return -1;
    if (le16(hdr + 4) > DIFF_EXPERT)
        return -1; /* fheroes2: most likely a corrupted or hacked map */
    mi->difficulty = (uint8_t)le16(hdr + 4);
    mi->w = hdr[6];
    mi->h = hdr[7];
    for (c = 0; c < 6; c++) {
        if (hdr[8 + c])
            mi->kingdoms |= (uint8_t)(1u << c);
        if (hdr[14 + c])
            mi->humans |= (uint8_t)(1u << c);
        if (hdr[20 + c])
            mi->computers |= (uint8_t)(1u << c);
        mi->race[c] = hdr[38 + c] <= MAP_RACE_RANDOM ? hdr[38 + c] : MAP_RACE_RANDOM;
    }
    mi->victory = hdr[29];
    mi->loss = hdr[34];
    get_string(mi->name, hdr + 58, 16);
    get_string(mi->desc, hdr + 118, 200);
    if (!mi->humans || !mi->name[0] || !mi->w || mi->w != mi->h)
        return -1;
    return 0;
}

int mapinfo_count(uint8_t mask)
{
    int n = 0;
    for (; mask; mask >>= 1)
        n += mask & 1;
    return n;
}

int mapinfo_size_class(const MapInfo *mi)
{
    switch (mi->w) {
    case 36: return 0;
    case 72: return 1;
    case 108: return 2;
    case 144: return 3;
    default: return -1;
    }
}

unsigned mapinfo_race(const MapInfo *mi, unsigned c)
{
    unsigned r = c < 6 ? mi->race[c] : MAP_RACE_RANDOM;
    return r < 6 ? r : r == MAP_RACE_MULTI ? RACE_MULTI : R_RANDOM;
}

int mapinfo_race_choosable(const MapInfo *mi, unsigned c)
{
    return c < 6 && mi->race[c] == MAP_RACE_RANDOM;
}

const char *difficulty_name(unsigned d)
{
    static const char *const n[5] = { "Easy", "Normal", "Hard", "Expert", "Impossible" };
    return d < 5 ? n[d] : "Unknown";
}

const char *race_name(unsigned r)
{
    static const char *const n[8] = { "Knight", "Barbarian", "Sorceress", "Warlock", "Wizard", "Necromancer", "Random", "Multi" };
    return r < 8 ? n[r] : "Neutral";
}

static int lower(int ch) { return ch >= 'A' && ch <= 'Z' ? ch + 32 : ch; }

static int casecmp(const char *a, const char *b)
{
    for (; *a && lower((unsigned char)*a) == lower((unsigned char)*b); a++, b++)
        ;
    return lower((unsigned char)*a) - lower((unsigned char)*b);
}

int mapinfo_compare(const MapListEntry *a, const MapListEntry *b)
{
    int d = casecmp(a->mi.name, b->mi.name);
    return d ? d : casecmp(a->file, b->file);
}

int mapinfo_hot_seat_ok(const MapInfo *mi, int n)
{
    int only = mapinfo_count((uint8_t)(mi->humans & ~mi->computers & mi->kingdoms));
    return n >= 2 && n <= 6 && only <= n && n <= only + mapinfo_count(mapinfo_comp_human(mi));
}

uint8_t mapinfo_hot_seat_humans(const MapInfo *mi, int n)
{
    uint8_t m = (uint8_t)(mi->humans & ~mi->computers & mi->kingdoms), both = mapinfo_comp_human(mi);
    int c;
    for (c = 0; c < 6 && mapinfo_count(m) < n; c++)
        if (both & (1u << c))
            m |= (uint8_t)(1u << c);
    return m;
}
