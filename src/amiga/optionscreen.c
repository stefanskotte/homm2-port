/* System Options (see optionscreen.h). The window as the original game and fheroes2's older
 * releases placed it: SPANBKG centred (its frame 1 the shadow), the icons in a 3 x 3 grid at
 * (36, 47) of the window, 92 and 110 pixels apart, the Okay button at (113, 362). */
#include "optionscreen.h"

#ifdef H2_RTG /* (the screen mode's name) */
#include <graphics/displayinfo.h>
#include <intuition/intuition.h>
#include <proto/graphics.h>
#endif
#include <stdio.h>
#include <string.h>

#include "../common/layout.h"
#include "audio.h"
#include "display.h"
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
    { SET_MUSIC_SOURCE, "Music Source", "Where the music comes from. Amiga: Protracker modules from the music pack (MOD), the game CD's music copied to the hard disk (CD Copy), or the CD played by the drive (CD Drive)." },
    { SET_HERO_SPEED, "Hero Speed", "Change the speed at which your heroes move on the main screen." },
    { SET_ENEMY_SPEED, "Enemy Speed", "Sets the speed that computer heroes move at. You can also elect not to view computer movement at all." },
    { SET_SCROLL_SPEED, "Scroll Speed", "Change the speed at which you scroll the main screen." },
    { -1, "Amiga Settings", "The Amiga's own settings: the FPS counter, the panel at the start, the music source, the screen mode, the sound effects' memory." },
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
    case -1: *index = 16; break; /* fheroes2's Interface Settings icon */
    case SET_BATTLES: *bank = v ? "CSPANEL" : "SPANEL", *index = v ? 7 : 18; break;
    default: *bank = "CSPANEL", *index = v ? 9 : 8; break; /* the grid */
    }
}

/* The music source, and where it falls back on the modules: no copy installed, no CD. */
static void music_source_name(char *s, int n)
{
    int v = settings_get(SET_MUSIC_SOURCE);
    if (v != MUSIC_SRC_MOD && audio_music_source() == MUSIC_FROM_MOD)
        snprintf(s, (size_t)n, v == MUSIC_SRC_CDCOPY ? "MOD (no copy)" : "MOD (no CD)");
    else
        snprintf(s, (size_t)n, v == MUSIC_SRC_CDCOPY ? "CD Copy" : v == MUSIC_SRC_CDDRIVE ? "CD Drive" : "MOD");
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
    case SET_MUSIC_SOURCE: music_source_name(s, n); break;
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
    case -1: snprintf(s, (size_t)n, "Settings"); break;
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
                else if (h == down && h >= 0 && slots[h].id < 0) {
                    /* the Amiga settings over System Options, then this window again */
                    if (options_amiga(apply))
                        changed = TRUE;
                    fs_set_phase(OPT_PHASE);
                    fs_copy(C, B, 0, 0, FS_W, FS_H);
                    for (i = 0; i < 9; i++)
                        draw_slot(i);
                    fs_mark_all();
                    fs_flush_input();
                } else if (h == down && h >= 0) {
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

/* ---------------------------------------------------------------- the Amiga settings */

/* A list in the save / load window of the original game (REQBKG with its shadow, the REQUEST
 * buttons and arrows, ESCROLL's slider; menuscreen.c's file list): one row per entry of
 * am_entries[] below, its name on the left and its value on the right, the selected entry's line
 * in the field under the list. A click on a row selects it and takes the next value; a
 * right-click explains it. Okay keeps the changes, Cancel (Esc) takes them back. A new
 * entry is one line in am_entries[] (and its settings.c entry); more than AM_ROWS scroll. */
#define AM_X 131 /* (640 - 377) / 2 */
#define AM_Y 58  /* (480 - 364) / 2 */
#define AM_ROWS 11
#define AM_ROW_H 19
#define AM_LIST_X (AM_X + 40)
#define AM_LIST_Y (AM_Y + 55)
#define AM_LIST_W 265
#define AM_FIELD_X (AM_X + 42)
#define AM_FIELD_Y (AM_Y + 286)

static const struct {
    int id;
    const char *name, *line, *tip;
    const char *only; /* a setting with one value for now: why (the message of a click) */
} am_entries[] = {
    { SET_FPS, "FPS Counter", "Frames per second on the adventure map",
      "Amiga: show the frames drawn per second in the top left corner of the adventure map, with the frames that came "
      "late in that second (the display runs at 50 frames, a late one waits for the next).", NULL },
    { SET_PANEL, "Panel at Start", "The panel when a game starts",
      "Amiga: the adventure screen's panel when a game starts, the full panel or the mini strip (the arrow button on it "
      "switches between them in the game, F hides it).", NULL },
    { SET_MUSIC_SOURCE, "Music Source", "MOD, CD copied to disk or the CD drive",
      "Where the music comes from: the Protracker modules of the music pack (MOD); the game CD's music copied to the hard "
      "disk by the installer (CD Copy, played by Paula); or the game CD in the drive (CD Drive: the drive plays it through "
      "its own audio output, which must be connected). Without the copy or the CD the modules play.", NULL },
#ifdef H2_RTG
    { SET_SCREEN, "Screen Mode", "The graphics card's mode (HoMM2-Prefs)",
      "The graphics card's screen mode, 256 colours and at least 640 x 480 (a bigger one shows the game in its middle). "
      "HoMM2-Prefs in the game's drawer chooses it, from the modes the card's driver offers; it takes effect at the next "
      "start of the game.",
      "The graphics card's screen mode is chosen with HoMM2-Prefs, in the game's drawer. It takes effect at the next start "
      "of the game." },
#else
    { SET_SCREEN, "Screen Mode", "PAL interlaced or DblPAL (next start)",
      "The AGA display, 640 x 480 in 256 colours: PAL interlaced (any Amiga monitor or TV; it flickers) or DblPAL (no "
      "flicker, 48 frames a second; needs a monitor that takes 27 kHz, or a scandoubler or flicker fixer, and the DblPAL "
      "monitor in DEVS:Monitors). Takes effect at the next start of the game. HoMM2-Prefs chooses it too.", NULL },
#endif
    { SET_SFX_CACHE, "Effects Memory", "Chip RAM for sound effects (next start)",
      "Amiga: the chip RAM kept for the sound effects, off or 100 to 400 KB. More keeps more effects loaded; less leaves "
      "more room for the battle and castle screens. Takes effect at the next start of the game.", NULL },
    { SET_INTRO, "Intro Videos", "The logos and the intro at the start",
      "Amiga: play the videos at the start of the game, the New World Computing and Cyberlore logos and the intro "
      "(a click or a key skips each one). Off: the game starts in the main menu.", NULL },
    { SET_ANIMATION, "Animation", "Less animation: faster on slow Amigas",
      "Amiga: how much moves on the adventure map, in the castle and on the battlefield. Full: as the original. "
      "Reduced: the map's objects, the castle's buildings, the battle flags and the units' idle moves half as often. "
      "Low: they all stand still, as do the main menu's lantern and the computer players' hourglass (water and lava "
      "still cycle their colours). The map takes effect at once, the castle and the battle the next time.", NULL },
    { SET_LOG, "Log File", "Messages to log.txt (next start)",
      "Amiga: the game writes what it does to log.txt in its drawer: the Amiga's processor and memory, load times, the "
      "computer players' turns, slow frames, errors. The one of the game before is kept as log-old.txt. For reports of "
      "problems; takes effect at the next start of the game.", NULL },
};
#define AM_N ((int)(sizeof am_entries / sizeof *am_entries))

static int am_top, am_cur;
static BOOL am_down[4]; /* Okay, Cancel, up, down: drawn pressed */

static const struct {
    UWORD released, pressed;
    WORD x, y;
} am_buttons[4] = {
    { 1, 2, AM_X + 34, AM_Y + 315 },  /* Okay */
    { 3, 4, AM_X + 244, AM_Y + 315 }, /* Cancel */
    { 5, 6, AM_X + 327, AM_Y + 55 },  /* up */
    { 7, 8, AM_X + 327, AM_Y + 257 }, /* down */
};

static void am_value(int i, char *s, int n)
{
    int id = am_entries[i].id, v = settings_get(id);
    switch (id) {
    case SET_FPS:
    case SET_INTRO:
    case SET_LOG: snprintf(s, (size_t)n, v ? "On" : "Off"); break;
    case SET_PANEL: snprintf(s, (size_t)n, v == PANEL_MINI ? "Mini" : "Full"); break;
    case SET_ANIMATION: snprintf(s, (size_t)n, v == ANIMD_LOW ? "Low" : v == ANIMD_REDUCED ? "Reduced" : "Full"); break;
    case SET_MUSIC_SOURCE: music_source_name(s, n); break;
    case SET_SCREEN:
#ifdef H2_RTG
    {
        struct NameInfo ni;
        struct Screen *sc = display_window() ? display_window()->WScreen : NULL;
        ULONG id = sc ? GetVPModeID(&sc->ViewPort) : INVALID_ID;
        (void)v;
        if (id != INVALID_ID && GetDisplayInfoData(NULL, (UBYTE *)&ni, sizeof ni, DTAG_NAME, id))
            snprintf(s, (size_t)n, "%s", (const char *)ni.Name);
        else
            snprintf(s, (size_t)n, "RTG");
        break;
    }
#else
        snprintf(s, (size_t)n, v != SCREEN_DBLPAL ? "PAL Interlaced" : display_dblpal_available() ? "DblPAL" : "DblPAL (none)");
        break;
#endif
    case SET_SFX_CACHE:
        if (v)
            snprintf(s, (size_t)n, "%d KB", v * (int)(SFX_CACHE_STEP / 1024));
        else
            snprintf(s, (size_t)n, "Off");
        break;
    default: {
        const char *t = settings_value_name(id);
        if (t)
            snprintf(s, (size_t)n, "%s", t);
        else
            snprintf(s, (size_t)n, "%d", v);
    }
    }
}

/* The line under the list for entry i: what the setting does, or why it cannot be had. */
static const char *am_line(int i)
{
#ifdef H2_RTG
    return am_entries[i].line;
#endif
    if (am_entries[i].id == SET_SCREEN && settings_get(SET_SCREEN) == SCREEN_DBLPAL && !display_dblpal_available())
        return "No DblPAL monitor: PAL interlaced is used";
    if (am_entries[i].id == SET_SCREEN && settings_get(SET_SCREEN) != (disp.mode == DISP_MODE_DBLPAL ? SCREEN_DBLPAL : SCREEN_AGA))
        return "Takes effect at the next start";
    return am_entries[i].line;
}

static BOOL am_button_hit(int b, WORD x, WORD y)
{
    const SpriteRec *r = fs_sprite("REQUEST", am_buttons[b].released);
    return r && in_box(x, y, am_buttons[b].x, am_buttons[b].y, (WORD)r->w, (WORD)r->h);
}

static void am_draw(void)
{
    int i, b;
    FsRect cl = { AM_LIST_X, AM_LIST_Y, AM_LIST_X + AM_LIST_W, AM_LIST_Y + AM_ROWS * AM_ROW_H };
    fs_copy(C, B, AM_X - 16, AM_Y, 377 + 32, 364 + 16);
    fs_draw(C, "REQBKG", 1, AM_X - 16, AM_Y + 16, FALSE); /* the shadow */
    fs_draw(C, "REQBKG", 0, AM_X, AM_Y, FALSE);
    for (b = 0; b < 4; b++)
        fs_draw(C, "REQUEST", am_down[b] ? am_buttons[b].pressed : am_buttons[b].released, am_buttons[b].x, am_buttons[b].y, FALSE);
    fs_text_centre(C, AM_X, 377, AM_Y + 28, "Amiga Settings", UI_FONT_NORMAL, UI_TEXT_YELLOW);
    for (i = 0; i < AM_ROWS && am_top + i < AM_N; i++) {
        int k = am_top + i, col = k == am_cur ? UI_TEXT_YELLOW : UI_TEXT_WHITE;
        WORD y = (WORD)(AM_LIST_Y + i * AM_ROW_H + 2);
        char v[24];
        fs_text_clip(C, &cl, AM_LIST_X + 5, y, am_entries[k].name, UI_FONT_NORMAL, col);
        am_value(k, v, sizeof v);
        fs_text_clip(C, &cl, (WORD)(AM_LIST_X + AM_LIST_W - 3 - (WORD)text_width(v, UI_FONT_NORMAL)), y, v, UI_FONT_NORMAL, col);
    }
    fs_draw(C, "ESCROLL", 3, AM_X + 330, (WORD)(AM_Y + 73 + (AM_N > AM_ROWS ? (LONG)am_top * (180 - 17) / (AM_N - AM_ROWS) : 0)), FALSE);
    if (am_cur >= 0 && am_cur < AM_N) {
        FsRect fc = { AM_FIELD_X, AM_FIELD_Y, AM_FIELD_X + 260, AM_FIELD_Y + 16 };
        const char *line = am_line(am_cur);
        WORD tw = (WORD)text_width(line, UI_FONT_SMALL);
        fs_text_clip(C, &fc, (WORD)(AM_FIELD_X + 4 + (252 > tw ? (252 - tw) / 2 : 0)), AM_FIELD_Y + 4, line, UI_FONT_SMALL, UI_TEXT_WHITE);
    }
    fs_mark(AM_X - 16, AM_Y, 377 + 32, 364 + 16);
}

static int am_row_at(WORD x, WORD y)
{
    int r;
    if (!in_box(x, y, AM_LIST_X, AM_LIST_Y, AM_LIST_W, AM_ROWS * AM_ROW_H))
        return -1;
    r = am_top + (y - AM_LIST_Y) / AM_ROW_H;
    return r < AM_N ? r : -1;
}

static void am_message(const char *title, const char *body, int buttons)
{
    static DlgSpec s;
    memset(&s, 0, sizeof s);
    s.title = title;
    s.body = body;
    s.buttons = buttons;
    fs_dialog(&s, OPT_AMIGA_PHASE);
}

BOOL options_amiga_pos(int what, WORD *x, WORD *y)
{
    if (what >= 0 && what < AM_N) {
        if (what < am_top || what >= am_top + AM_ROWS)
            return FALSE;
        *x = AM_LIST_X + AM_LIST_W / 2, *y = (WORD)(AM_LIST_Y + (what - am_top) * AM_ROW_H + AM_ROW_H / 2);
    } else if (what == OPT_AMIGA_OK || what == OPT_AMIGA_CANCEL) {
        int b = what == OPT_AMIGA_OK ? 0 : 1;
        *x = (WORD)(am_buttons[b].x + 48), *y = (WORD)(am_buttons[b].y + 12);
    } else
        return FALSE;
    return TRUE;
}

BOOL options_amiga(void (*apply)(void))
{
    BYTE before[SET_COUNT];
    FsInput in;
    BOOL done = FALSE, ok = FALSE, changed = FALSE;
    int down = -1, i;
    C = fs_comp();
    B = fs_back();
    for (i = 0; i < SET_COUNT; i++)
        before[i] = (BYTE)settings_get(i);
    am_top = 0;
    am_cur = 0;
    memset(am_down, 0, sizeof am_down);
    fs_set_phase(OPT_AMIGA_PHASE);
    am_draw();
    fs_flush_input();
    while (!done) {
        BOOL redraw = FALSE;
        fs_frame();
        if (down >= 0 && down < 4 && am_down[down] != (fs_lmb() && am_button_hit(down, fs_mouse_x(), fs_mouse_y()))) {
            am_down[down] ^= 1;
            redraw = TRUE;
        }
        while (!done && fs_pop(&in)) {
            int b, r = am_row_at(in.x, in.y);
            if (in.kind == FS_IN_KEY) {
                UWORD k = in.code & 0x7F;
                if (k == FS_K_RETURN || k == FS_K_ENTER)
                    done = ok = TRUE;
                else if (k == FS_K_ESC)
                    done = TRUE;
                else if (k == FS_K_UP && am_cur > 0)
                    am_cur--, redraw = TRUE;
                else if (k == FS_K_DOWN && am_cur < AM_N - 1)
                    am_cur++, redraw = TRUE;
                if (am_cur < am_top)
                    am_top = am_cur;
                if (am_cur >= am_top + AM_ROWS)
                    am_top = am_cur - AM_ROWS + 1;
            } else if (in.kind == FS_IN_DOWN) {
                down = -1;
                for (b = 0; b < 4; b++)
                    if (am_button_hit(b, in.x, in.y))
                        down = b, am_down[b] = TRUE, redraw = TRUE;
                if (down < 0 && r >= 0)
                    down = 10 + r;
            } else if (in.kind == FS_IN_UP) {
                if (down >= 0 && down < 4) {
                    am_down[down] = FALSE;
                    redraw = TRUE;
                    if (am_button_hit(down, in.x, in.y)) {
                        if (down == 0)
                            done = ok = TRUE;
                        else if (down == 1)
                            done = TRUE;
                        else if (down == 2 && am_top > 0)
                            am_top--;
                        else if (down == 3 && am_top < AM_N - AM_ROWS)
                            am_top++;
                    }
                } else if (down >= 10 && r == down - 10) {
                    am_cur = r;
                    if (am_entries[r].only)
                        am_message(am_entries[r].name, am_entries[r].only, DLG_OK);
                    else {
                        settings_cycle(am_entries[r].id);
                        changed = TRUE;
                        if (apply)
                            apply();
                        if (am_entries[r].id == SET_SCREEN && settings_get(SET_SCREEN) == SCREEN_DBLPAL && !display_dblpal_available()) {
                            am_draw();
                            am_message(am_entries[r].name,
                                       "The DblPAL monitor is not available (DEVS:Monitors/DblPAL is not installed or not loaded at "
                                       "boot), so the game will use PAL interlaced.",
                                       DLG_OK);
                        }
                    }
                    redraw = TRUE;
                }
                down = -1;
            } else if (in.kind == FS_IN_RIGHT) {
                if (r >= 0)
                    am_message(am_entries[r].name, am_entries[r].tip, DLG_NO_BUTTONS);
                else if (am_button_hit(0, in.x, in.y))
                    am_message("Okay", "Keep the changes.", DLG_NO_BUTTONS);
                else if (am_button_hit(1, in.x, in.y))
                    am_message("Cancel", "Take the changes back.", DLG_NO_BUTTONS);
            }
        }
        if (redraw && !done)
            am_draw();
    }
    if (!ok && changed) { /* Cancel: as it was */
        for (i = 0; i < SET_COUNT; i++)
            settings_set(i, before[i]);
        if (apply)
            apply();
    }
    fs_set_phase(0);
    return ok && changed;
}
