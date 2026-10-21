/* The high scores (see hiscore.h). Coordinates are fheroes2's for HSBKG at (0, 0): the entries
 * 40 lines apart from 72, the columns at 88 (player), 244 (scenario), 403 (days), 484
 * (rating), the creature at (554, 91) plus its sprite's offsets. */
#include "hiscore.h"

#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

#include "../common/layout.h"
#include "../game/gameover.h"
#include "../game/monster.h"
#include "gamefiles.h"
#include "text.h"

#define ENTRIES 10
#define ROW_Y 72
#define ROW_DY 40
#define NAME_MAX 15 /* Dialog::inputString's limit */
#define ANIM_VBL 12 /* MAPS_DELAY */

typedef struct {
    char player[NAME_MAX + 1];
    char scenario[17];
    unsigned days, rating;
} Entry;

static Entry list[ENTRIES];
static int nlist;
static char file_path[256];
static FsSurf *C, *B;

void hiscore_set_file(const char *path)
{
    strncpy(file_path, path ? path : HISCORE_FILE, sizeof file_path - 1);
}

/* saveHighscoreEntry: in by rating, best first, at most ten; the place it got (-1: none). */
static int add(const Entry *e)
{
    int i, k;
    for (i = 0; i < nlist && list[i].rating >= e->rating; i++)
        ;
    if (i >= ENTRIES)
        return -1;
    for (k = nlist < ENTRIES ? nlist : ENTRIES - 1; k > i; k--)
        list[k] = list[k - 1];
    list[i] = *e;
    if (nlist < ENTRIES)
        nlist++;
    return i;
}

/* populateStandardDefaultHighScores */
static void defaults(void)
{
    static const struct {
        const char *p, *s;
        UWORD days, rating;
    } d[ENTRIES] = {
        { "Lord Kilburn", "Beltway", 70, 150 }, { "Tsabu", "Deathgate", 80, 140 }, { "Sir Galant", "Enroth", 90, 130 },
        { "Thundax", "Lost Continent", 100, 120 }, { "Lord Haart", "Mountain King", 120, 110 }, { "Ariel", "Pandemonium", 140, 100 },
        { "Rebecca", "Terra Firma", 160, 90 }, { "Sandro", "The Clearing", 180, 80 }, { "Crodo", "Vikings!", 200, 70 },
        { "Barock", "Wastelands", 240, 60 },
    };
    int i;
    nlist = 0;
    for (i = 0; i < ENTRIES; i++) {
        Entry e;
        memset(&e, 0, sizeof e);
        strcpy(e.player, d[i].p);
        strcpy(e.scenario, d[i].s);
        e.days = d[i].days, e.rating = d[i].rating;
        add(&e);
    }
}

static void load(void)
{
    ULONG len, p = 0;
    UBYTE *d;
    int got = 0;
    if (!file_path[0])
        hiscore_set_file(NULL);
    nlist = 0;
    if (gf_exists(file_path) && (d = gf_read(file_path, &len))) {
        while (p < len) {
            ULONG e = p, k;
            char line[96];
            Entry en;
            unsigned r, dd;
            int n = 0;
            while (e < len && d[e] != '\n')
                e++;
            for (k = p; k < e && n < (int)sizeof line - 1; k++)
                if (d[k] != '\r')
                    line[n++] = (char)d[k];
            line[n] = 0;
            p = e + 1;
            memset(&en, 0, sizeof en);
            if (line[0] == '#' || sscanf(line, "%u %u %n", &r, &dd, &n) < 2)
                continue;
            {
                const char *name = line + n, *bar = strchr(name, '|');
                int nl = bar ? (int)(bar - name) : (int)strlen(name);
                if (nl > NAME_MAX)
                    nl = NAME_MAX;
                memcpy(en.player, name, (size_t)nl);
                if (bar)
                    strncpy(en.scenario, bar + 1, sizeof en.scenario - 1);
            }
            en.rating = r, en.days = dd;
            add(&en);
            got++;
        }
        FreeVec(d);
    }
    if (!got)
        defaults(); /* fheroes2: no file (or not readable), the defaults */
}

static BOOL save(void)
{
    static char line[96];
    BPTR f;
    BOOL ok;
    int i;
    if (!(f = Open((STRPTR)file_path, MODE_NEWFILE)))
        return FALSE;
    ok = FPuts(f, (STRPTR)"# Heroes of Might and Magic II for the Amiga: the high scores (rating days player|scenario).\n") == 0;
    for (i = 0; i < nlist && ok; i++) {
        snprintf(line, sizeof line, "%u %u %s|%s\n", list[i].rating, list[i].days, list[i].player, list[i].scenario);
        ok = FPuts(f, (STRPTR)line) == 0;
    }
    Close(f);
    return ok;
}

/* fheroes2 Text::fitToOneRow: cut to w pixels with "..." */
static void fit(char *s, WORD w)
{
    size_t n = strlen(s);
    if (text_width(s, UI_FONT_NORMAL) <= (UWORD)w)
        return;
    while (n > 0) {
        s[--n] = 0;
        strcat(s, "...");
        if (text_width(s, UI_FONT_NORMAL) <= (UWORD)w)
            return;
        s[n] = 0;
    }
}

static unsigned monster_sprite(unsigned rating)
{
    return (gameover_score_monster(rating) - 1) * 9; /* GetSpriteIndex() * 9: MINIMON's static frame */
}

static void draw_row(int i, int selected, BOOL cursor)
{
    const Entry *e = &list[i];
    WORD y = (WORD)(ROW_Y + i * ROW_DY);
    int col = i == selected ? UI_TEXT_YELLOW : UI_TEXT_WHITE;
    char s[40];
    fs_copy(C, B, 80, y, 470, 16);
    snprintf(s, sizeof s, "%s%s", e->player, cursor ? "_" : "");
    fit(s, 244 - 88);
    fs_text(C, 88, y, s, UI_FONT_NORMAL, col);
    snprintf(s, sizeof s, "%s", e->scenario);
    fit(s, 403 - 244);
    fs_text(C, 244, y, s, UI_FONT_NORMAL, col);
    snprintf(s, sizeof s, "%u", e->days);
    fs_text(C, 403, y, s, UI_FONT_NORMAL, col);
    snprintf(s, sizeof s, "%u", e->rating);
    fs_text(C, 484, y, s, UI_FONT_NORMAL, col);
    fs_mark(80, y, 470, 16);
}

/* The creatures: frame 0 is the static part, 1..6 the animation drawn over it
 * (redrawMonstersAnimation, with fheroes2's monster animation sequence). */
static void draw_monsters(ULONG tick)
{
    static const UBYTE seq[15] = { 1, 2, 3, 4, 5, 6, 5, 4, 3, 2, 1, 2, 3, 4, 5 };
    int i;
    fs_copy(C, B, 520, ROW_Y - 20, 640 - 520 - 36, ENTRIES * ROW_DY + 10);
    for (i = 0; i < nlist; i++) {
        unsigned base = monster_sprite(list[i].rating);
        WORD y = (WORD)(i * ROW_DY);
        const SpriteRec *r = fs_sprite("MINIMON", base);
        if (r)
            fs_put(C, r, 554, (WORD)(91 + y), TRUE);
        if ((r = fs_sprite("MINIMON", base + seq[(554 + y + list[i].days + tick) % 15])))
            fs_put(C, r, 554, (WORD)(91 + y), TRUE);
    }
    fs_mark(520, ROW_Y - 20, 640 - 520 - 36, ENTRIES * ROW_DY + 10);
}

void hiscore_show(const HiscoreGame *won)
{
    FsInput in;
    int sel = -1, i;
    BOOL done = FALSE, typing = FALSE;
    ULONG tick = 0, anim_at;
    load();
    if (won) {
        Entry e;
        if (nlist >= ENTRIES && list[ENTRIES - 1].rating > won->rating)
            return; /* not among the ten */
        memset(&e, 0, sizeof e);
        strncpy(e.scenario, won->scenario, sizeof e.scenario - 1);
        e.days = won->days, e.rating = won->rating;
        sel = add(&e);
        typing = sel >= 0;
    }
    C = fs_comp();
    B = fs_back();
    fs_set_phase(HS_PHASE);
    fs_fill(B, 0, 0, FS_W, FS_H, 0);
    fs_blit_opaque(B, fs_sprite("HSBKG", 0), 0, 0);
    fs_draw(B, "HISCORE", 6, 50, 31, FALSE); /* "standard" */
    fs_copy(C, B, 0, 0, FS_W, FS_H);
    for (i = 0; i < nlist; i++)
        draw_row(i, sel, typing && i == sel);
    draw_monsters(0);
    fs_mark_all();
    fs_flush_input();
    anim_at = fs_frames();
    while (!done) {
        fs_frame();
        if (fs_frames() - anim_at >= ANIM_VBL) {
            anim_at = fs_frames();
            draw_monsters(++tick);
        }
        while (!done && fs_pop(&in)) {
            if (typing && in.kind == FS_IN_KEY) {
                Entry *e = &list[sel];
                UWORD k = in.code & 0x7F;
                size_t l = strlen(e->player);
                if (k == FS_K_RETURN || k == FS_K_ENTER) {
                    if (!l)
                        strcpy(e->player, "Unknown Hero");
                    typing = FALSE;
                    save();
                } else if (k == FS_K_BACKSPACE && l)
                    e->player[l - 1] = 0;
                else if (k != FS_K_ESC) {
                    int ch = fs_key_char(in.code, in.qual);
                    if (ch >= 32 && ch < 127 && ch != '|' && l < NAME_MAX) {
                        e->player[l] = (char)ch;
                        e->player[l + 1] = 0;
                    }
                }
                draw_row(sel, sel, typing);
            } else if (in.kind == FS_IN_KEY && ((in.code & 0x7F) == FS_K_ESC || (in.code & 0x7F) == FS_K_RETURN))
                done = !typing;
            else if (in.kind == FS_IN_UP && !typing && in.x >= 604 && in.y >= 315 && in.y < 448)
                done = TRUE; /* EXIT */
            else if (in.kind == FS_IN_DOWN && !typing && in.x >= 604 && in.y >= 315 && in.y < 448) {
                fs_draw(C, "HISCORE", 5, 640 - 36, 315, FALSE);
                fs_mark(640 - 36, 315, 27, 133);
            } else if (in.kind == FS_IN_RIGHT && in.y >= 315 && in.y < 448 && (in.x < 36 || in.x >= 604)) {
                static DlgSpec s;
                memset(&s, 0, sizeof s);
                s.title = in.x < 36 ? "Campaign" : "Exit";
                s.body = in.x < 36 ? "View High Scores for Campaigns. (There are no campaigns in this version yet.)" : "Exit this menu.";
                s.buttons = DLG_NO_BUTTONS;
                fs_dialog(&s, HS_PHASE);
            }
        }
    }
    if (typing) /* left without a name: keep the entry */
        save();
    fs_bank_drop("MINIMON");
    fs_bank_drop("HSBKG"); /* 300 KB: only this screen shows it */
    fs_set_phase(0);
}
