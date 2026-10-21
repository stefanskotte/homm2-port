/* System Options (see optionscreen.h). The window as the original game and fheroes2's older
 * releases placed it: SPANBKG centred (its frame 1 the shadow), the icons in a 3 x 3 grid at
 * (36, 47) of the window, 92 and 110 pixels apart, the Okay button at (113, 362). */
#include "optionscreen.h"

#include <stdio.h>
#include <string.h>

#include "../common/layout.h"
#include "settings.h"
#include "text.h"

#define SLOT_X 36
#define SLOT_Y 47
#define SLOT_DX 92
#define SLOT_DY 110
#define SLOT_W 65
#define OK_X 113
#define OK_Y 362

static FsSurf *C, *B;
static WORD wx, wy, ww, wh; /* the window (without its shadow) */

/* The nine options: the setting, its name, its right-click text. */
static const struct {
    int id;
    const char *name, *tip;
} slots[9] = {
    { SET_MUSIC, "Music", "Change the volume of the music." },
    { SET_EFFECTS, "Effects", "Change the volume of the sound effects." },
    { SET_MUSIC_SOURCE, "Music Source", "Where the music comes from. Amiga: Protracker modules from the music pack (CD audio and MIDI are not in this version yet)." },
    { SET_HERO_SPEED, "Hero Speed", "Change the speed at which your heroes move on the main screen." },
    { SET_ENEMY_SPEED, "Enemy Speed", "Sets the speed that computer heroes move at. You can also elect not to view computer movement at all." },
    { SET_SCROLL_SPEED, "Scroll Speed", "Change the speed at which you scroll the main screen." },
    { SET_PANEL, "Panel", "Amiga: the adventure screen's panel when a game starts, the full panel or the mini strip (the toggle button switches it in the game)." },
    { SET_BATTLES, "Battles", "Toggle instant battle mode: the computer fights your battles." },
    { SET_BATTLE_GRID, "Battle Grid", "Toggle the hex grid on the battlefield." },
};

static void slot_pos(int i, WORD *x, WORD *y)
{
    *x = (WORD)(wx + SLOT_X + (i % 3) * SLOT_DX);
    *y = (WORD)(wy + SLOT_Y + (i / 3) * SLOT_DY);
}

/* fheroes2 drawHeroSpeed / drawEnemySpeed: SPANEL 9 for "don't show", 4 for 1..3, 3 + speed / 2
 * above; the scroll speed as the old dialog drew it (4 slow .. 7 very fast). */
static void slot_icon(int i, const char **bank, unsigned *index)
{
    int v = settings_get(slots[i].id);
    *bank = "SPANEL";
    switch (slots[i].id) {
    case SET_MUSIC: *index = v ? 1 : 0; break;
    case SET_EFFECTS: *index = v ? 3 : 2; break;
    case SET_MUSIC_SOURCE: *index = 11; break;
    case SET_HERO_SPEED:
    case SET_ENEMY_SPEED: *index = v >= 4 ? (unsigned)(3 + v / 2) : v > 0 ? 4u : 9u; break;
    case SET_SCROLL_SPEED: *index = (unsigned)(3 + v); break;
    case SET_PANEL: *index = v == PANEL_MINI ? 15 : 16; break;
    case SET_BATTLES: *bank = v ? "CSPANEL" : "SPANEL", *index = v ? 7 : 18; break;
    default: *bank = "CSPANEL", *index = v ? 9 : 8; break; /* the grid */
    }
}

static void slot_value(int i, char *s, int n)
{
    static const char *const scroll[5] = { "", "Slow", "Normal", "Fast", "Very Fast" };
    int v = settings_get(slots[i].id);
    switch (slots[i].id) {
    case SET_MUSIC:
    case SET_EFFECTS:
        if (v)
            snprintf(s, (size_t)n, "%d", v);
        else
            snprintf(s, (size_t)n, "off");
        break;
    case SET_MUSIC_SOURCE: snprintf(s, (size_t)n, "MOD"); break;
    case SET_HERO_SPEED:
    case SET_ENEMY_SPEED:
        if (v == 0)
            snprintf(s, (size_t)n, "Don't Show");
        else if (v == 10)
            snprintf(s, (size_t)n, "Jump");
        else
            snprintf(s, (size_t)n, "%d", v);
        break;
    case SET_SCROLL_SPEED: snprintf(s, (size_t)n, "%s", scroll[v >= 1 && v <= 4 ? v : 2]); break;
    case SET_PANEL: snprintf(s, (size_t)n, v == PANEL_MINI ? "Mini" : "Full"); break;
    case SET_BATTLES: snprintf(s, (size_t)n, v ? "Auto Resolve" : "Manual"); break;
    default: snprintf(s, (size_t)n, v ? "On" : "Off"); break;
    }
}

static void draw_slot(int i)
{
    const char *bank;
    unsigned index;
    char v[24];
    WORD x, y, cx;
    slot_pos(i, &x, &y);
    /* the slot and the two text lines under it: the window from the background copy */
    fs_copy(C, B, (WORD)(x - 14), y, SLOT_W + 28, SLOT_W + 32);
    slot_icon(i, &bank, &index);
    fs_draw(C, bank, index, x, y, FALSE);
    cx = (WORD)(x + SLOT_W / 2);
    fs_text_centre(C, (WORD)(cx - 46), 92, (WORD)(y + SLOT_W + 4), slots[i].name, UI_FONT_SMALL, UI_TEXT_YELLOW);
    slot_value(i, v, sizeof v);
    fs_text_centre(C, (WORD)(cx - 46), 92, (WORD)(y + SLOT_W + 16), v, UI_FONT_SMALL, UI_TEXT_WHITE);
    fs_mark((WORD)(x - 14), y, SLOT_W + 28, SLOT_W + 32);
}

static void draw_ok(BOOL pressed)
{
    if (pressed)
        fs_draw(C, "SPANBTN", 1, (WORD)(wx + OK_X), (WORD)(wy + OK_Y), FALSE);
    else
        fs_copy(C, B, (WORD)(wx + OK_X), (WORD)(wy + OK_Y), 96, 25);
    fs_mark((WORD)(wx + OK_X), (WORD)(wy + OK_Y), 96, 25);
}

static BOOL in_box(WORD x, WORD y, WORD bx, WORD by, WORD bw, WORD bh)
{
    return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

static int hit(WORD x, WORD y)
{
    int i;
    for (i = 0; i < 9; i++) {
        WORD sx, sy;
        slot_pos(i, &sx, &sy);
        if (in_box(x, y, sx, sy, SLOT_W, SLOT_W))
            return i;
    }
    return in_box(x, y, (WORD)(wx + OK_X), (WORD)(wy + OK_Y), 96, 25) ? 9 : -1;
}

static void place(void)
{
    const SpriteRec *box = fs_sprite("SPANBKG", 0);
    ww = box ? (WORD)box->w : 321;
    wh = box ? (WORD)box->h : 414;
    wx = (WORD)((FS_W - ww - 16) / 2 + 16);
    wy = (WORD)((FS_H - wh) / 2);
}

BOOL options_pos(int what, WORD *x, WORD *y)
{
    place();
    if (what >= 0 && what < 9) {
        slot_pos(what, x, y);
        *x += SLOT_W / 2, *y += SLOT_W / 2;
    } else if (what == 9)
        *x = (WORD)(wx + OK_X + 48), *y = (WORD)(wy + OK_Y + 12);
    else
        return FALSE;
    return TRUE;
}

BOOL options_system(void (*apply)(void))
{
    FsInput in;
    BOOL done = FALSE, changed = FALSE;
    int down = -1, i;
    C = fs_comp();
    B = fs_back();
    place();
    fs_set_phase(OPT_PHASE);
    /* the window into the background copy too: the slots are restored from it */
    fs_draw(B, "SPANBKG", 1, (WORD)(wx - 16), (WORD)(wy + 16), FALSE); /* the shadow */
    fs_draw(B, "SPANBKG", 0, wx, wy, FALSE);
    fs_copy(C, B, 0, 0, FS_W, FS_H);
    for (i = 0; i < 9; i++)
        draw_slot(i);
    fs_mark_all();
    fs_flush_input();
    while (!done) {
        fs_frame();
        if (down == 9)
            draw_ok(fs_lmb() && hit(fs_mouse_x(), fs_mouse_y()) == 9);
        while (!done && fs_pop(&in)) {
            int h = hit(in.x, in.y);
            if (in.kind == FS_IN_DOWN) {
                down = h;
                if (h == 9)
                    draw_ok(TRUE);
            } else if (in.kind == FS_IN_UP) {
                if (down == 9)
                    draw_ok(FALSE);
                if (h == down && h == 9)
                    done = TRUE;
                else if (h == down && h >= 0) {
                    int id = slots[h].id;
                    if (id == SET_HERO_SPEED) /* fheroes2: HeroesMoveSpeed() % 10 + 1 */
                        settings_set(id, settings_get(id) % 10 + 1);
                    else
                        settings_cycle(id);
                    changed = TRUE;
                    draw_slot(h);
                    if (apply)
                        apply();
                }
                down = -1;
            } else if (in.kind == FS_IN_RIGHT) {
                static DlgSpec s;
                if (h < 0)
                    continue;
                memset(&s, 0, sizeof s);
                s.title = h == 9 ? "Okay" : slots[h].name;
                s.body = h == 9 ? "Exit this menu." : slots[h].tip;
                s.buttons = DLG_NO_BUTTONS;
                fs_dialog(&s, OPT_PHASE);
            } else if (in.kind == FS_IN_KEY) {
                UWORD k = in.code & 0x7F;
                if (k == FS_K_ESC || k == FS_K_RETURN || k == FS_K_ENTER)
                    done = TRUE;
            }
        }
    }
    fs_set_phase(0);
    return changed;
}
