/* The player's settings (see settings.h). */
#include "settings.h"

#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

#include "gamefiles.h"

typedef struct {
    const char *section, *key, *comment;
    BYTE min, max, def;
    const char *const *names; /* names of min..max, NULL: numbers */
} Entry;

static const char *const on_off[2] = { "off", "on" };
static const char *const battles[2] = { "manual", "auto" };
static const char *const music_src[3] = { "mod", "cdcopy", "cddrive" };
static const char *const panel[2] = { "full", "mini" };
static const char *const screen[2] = { "aga", "dblpal" };
static const char *const anim[3] = { "full", "reduced", "low" };
static const char *const cache[5] = { "off", "100k", "200k", "300k", "400k" };
static const char *const display[3] = { "auto", "aga", "rtg" };

static const Entry table[SET_COUNT] = {
    { "game", "music", "music volume, 0 (off) .. 10", 0, 10, 10, NULL },
    { "game", "effects", "sound effects volume, 0 (off) .. 10", 0, 10, 10, NULL },
    { "game", "hero_speed", "1 .. 10 (10: jump from tile to tile)", 1, 10, 5, NULL },
    { "game", "enemy_speed", "0 (don't show the computer players' moves) .. 10 (jump)", 0, 10, 5, NULL },
    { "game", "scroll_speed", "1 (slow) .. 4 (very fast)", 1, 4, 2, NULL },
    { "game", "battles", "manual | auto (the computer fights your battles)", 0, 1, 0, battles },
    { "game", "battle_grid", "on | off", 0, 1, 1, on_off },
    { "game", "battle_speed", "1 (slow) .. 10 (fast)", 1, 10, 4, NULL },
    { "game", "battle_auto_spells", "auto combat casts your heroes' spells: on | off", 0, 1, 1, on_off },
    { "game", "battle_shadow_move", "the cells the unit can reach shaded: on | off", 0, 1, 1, on_off },
    { "game", "battle_shadow_cursor", "the cell under the pointer shaded: on | off", 0, 1, 1, on_off },
    { "amiga", "music_source", "mod (Protracker modules) | cdcopy (the CD's music copied to the hard disk) | cddrive (the CD played by the drive)", 0, 2, 0, music_src },
    { "amiga", "panel", "the adventure screen at the start: full | mini", 0, 1, 0, panel },
    { "amiga", "screen", "aga (PAL 640x480 interlaced) | dblpal (AGA DblPAL, no flicker: needs a 27 kHz monitor or a scandoubler; at the next start)", 0, 1, 0, screen },
    { "amiga", "fps", "frames per second over the adventure map: off | on", 0, 1, 0, on_off },
    { "amiga", "animation", "animated map, castle and battle details: full | reduced | low (faster on slow Amigas)", 0, 2, 0, anim },
    { "amiga", "sfx_cache", "chip RAM for the sound effects: off | 100k .. 400k (at the next start)", 0, 4, 2, cache },
    { "amiga", "intro", "the videos at the start (the logos and the intro): on | off", 0, 1, 1, on_off },
    { "amiga", "log", "the game's messages to log.txt in its drawer, for reports: off | on (at the next start)", 0, 1, 0, on_off },
    { "amiga", "display", "the version the launcher starts: auto (RTG when it is installed and the card has a mode) | aga | rtg (HoMM2-Prefs)", 0, 2, 0, display },
};

static BYTE value[SET_COUNT];
static char file_path[256];
/* [amiga] rtg_mode: the RTG screen mode's display ID (HoMM2-Prefs), RTG_MODE_AUTO: none chosen */
static ULONG rtg_mode = RTG_MODE_AUTO;

ULONG settings_rtg_mode(void) { return rtg_mode; }
void settings_set_rtg_mode(ULONG id) { rtg_mode = id; }

static void defaults(void)
{
    int i;
    rtg_mode = RTG_MODE_AUTO;
    for (i = 0; i < SET_COUNT; i++)
        value[i] = table[i].def;
}

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }

static BOOL same(const char *a, const char *b, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (lower(a[i]) != lower(b[i]) || !b[i])
            return FALSE;
    return b[n] == 0;
}

/* One "key = value" line of section sec (pointer and length of each part). */
static void parse(const char *sec, int sl, const char *key, int kl, const char *val, int vl)
{
    int i, v, k;
    if (same(sec, "amiga", sl) && same(key, "rtg_mode", kl)) { /* a display ID: 0x and hex digits, or auto */
        ULONG m = 0;
        if (vl > 2 && val[0] == '0' && (val[1] | 0x20) == 'x' && vl <= 10) {
            for (k = 2; k < vl; k++) {
                char c = (char)(val[k] | 0x20);
                if (c >= '0' && c <= '9')
                    m = m << 4 | (ULONG)(c - '0');
                else if (c >= 'a' && c <= 'f')
                    m = m << 4 | (ULONG)(c - 'a' + 10);
                else
                    return;
            }
            rtg_mode = m;
        } else if (same(val, "auto", vl))
            rtg_mode = RTG_MODE_AUTO;
        return;
    }
    for (i = 0; i < SET_COUNT; i++) {
        const Entry *e = &table[i];
        if (!same(sec, e->section, sl) || !same(key, e->key, kl))
            continue;
        if (e->names) {
            for (k = 0; k <= e->max - e->min; k++)
                if (same(val, e->names[k], vl))
                    value[i] = (BYTE)(e->min + k);
            return;
        }
        if (vl <= 0 || vl > 4)
            return;
        for (v = 0, k = 0; k < vl; k++) {
            if (val[k] < '0' || val[k] > '9')
                return;
            v = v * 10 + val[k] - '0';
        }
        if (v >= e->min && v <= e->max)
            value[i] = (BYTE)v;
        return;
    }
}

static BOOL space(char c) { return c == ' ' || c == '\t' || c == '\r'; }

BOOL settings_load(const char *path)
{
    ULONG len, p = 0;
    UBYTE *d;
    const char *sec = "", *s;
    int sl = 0;
    defaults();
    strncpy(file_path, path ? path : SETTINGS_FILE, sizeof file_path - 1);
    if (!gf_exists(file_path) || !(d = gf_read(file_path, &len)))
        return FALSE;
    while (p < len) {
        ULONG e = p, a, b;
        while (e < len && d[e] != '\n')
            e++;
        s = (const char *)d + p;
        /* the line without its comment and outer blanks */
        for (b = p; b < e && d[b] != '#'; b++)
            ;
        while (p < b && space(d[p]))
            p++;
        while (b > p && space(d[b - 1]))
            b--;
        s = (const char *)d + p;
        if (b > p && d[p] == '[' && d[b - 1] == ']') {
            sec = s + 1;
            sl = (int)(b - p - 2);
        } else if (b > p) {
            for (a = p; a < b && d[a] != '='; a++)
                ;
            if (a < b) {
                ULONG ke = a, vs = a + 1;
                while (ke > p && space(d[ke - 1]))
                    ke--;
                while (vs < b && space(d[vs]))
                    vs++;
                parse(sec, sl, s, (int)(ke - p), (const char *)d + vs, (int)(b - vs));
            }
        }
        p = e + 1;
    }
    FreeVec(d);
    return TRUE;
}

BOOL settings_save(void)
{
    static char line[160];
    const char *sec = NULL;
    BPTR f;
    BOOL ok = TRUE;
    int i;
    if (!file_path[0] || !(f = Open((STRPTR)file_path, MODE_NEWFILE)))
        return FALSE;
    strcpy(line, "# Heroes of Might and Magic II for the Amiga: the settings (written by System Options).\n");
    ok = FPuts(f, (STRPTR)line) == 0;
    for (i = 0; i < SET_COUNT && ok; i++) {
        const Entry *e = &table[i];
        char v[16];
        int n;
        if (!sec || strcmp(sec, e->section)) {
            sec = e->section;
            snprintf(line, sizeof line, "[%s]\n", sec);
            ok = FPuts(f, (STRPTR)line) == 0;
        }
        if (e->names)
            snprintf(v, sizeof v, "%s", e->names[value[i] - e->min]);
        else
            snprintf(v, sizeof v, "%d", value[i]);
        n = snprintf(line, sizeof line, "%s = %s", e->key, v);
        do /* the comments in a column, at least a blank before them */
            line[n++] = ' ';
        while (n < 20 && n < (int)sizeof line - 1);
        snprintf(line + n, sizeof line - (size_t)n, "# %s\n", e->comment);
        ok = ok && FPuts(f, (STRPTR)line) == 0;
    }
    if (rtg_mode == RTG_MODE_AUTO)
        snprintf(line, sizeof line, "rtg_mode = auto     # RTG: the graphics card's screen mode, from HoMM2-Prefs (auto: the smallest of 640 x 480 or more with 256 colours)\n");
    else
        snprintf(line, sizeof line, "rtg_mode = 0x%08lx # RTG: the graphics card's screen mode, from HoMM2-Prefs (auto: the smallest of 640 x 480 or more with 256 colours)\n", (unsigned long)rtg_mode);
    ok = ok && FPuts(f, (STRPTR)line) == 0;
    Close(f);
    return ok;
}

int settings_get(int id)
{
    return id >= 0 && id < SET_COUNT ? value[id] : 0;
}

BOOL settings_set(int id, int v)
{
    if (id < 0 || id >= SET_COUNT)
        return FALSE;
    if (v < table[id].min)
        v = table[id].min;
    if (v > table[id].max)
        v = table[id].max;
    if (value[id] == v)
        return FALSE;
    value[id] = (BYTE)v;
    return TRUE;
}

void settings_cycle(int id)
{
    if (id >= 0 && id < SET_COUNT)
        value[id] = (BYTE)(value[id] >= table[id].max ? table[id].min : value[id] + 1);
}

int settings_min(int id) { return id >= 0 && id < SET_COUNT ? table[id].min : 0; }
int settings_max(int id) { return id >= 0 && id < SET_COUNT ? table[id].max : 0; }

const char *settings_value_name(int id)
{
    if (id < 0 || id >= SET_COUNT || !table[id].names)
        return NULL;
    return table[id].names[value[id] - table[id].min];
}

const char *settings_key(int id)
{
    return id >= 0 && id < SET_COUNT ? table[id].key : "";
}
