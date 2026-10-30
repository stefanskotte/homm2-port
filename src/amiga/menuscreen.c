/* The front end's screens (see menuscreen.h). Ported from fheroes2 (GPL-2.0-or-later); the
 * coordinates are those of fheroes2's code for the original art (its older releases drew the
 * same ICNs), relative to each window as fheroes2 places it on a 640x480 screen. */
#include "menuscreen.h"

#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "../game/castle.h"
#include "../game/gamedefs.h"
#include "hiscore.h"
#include "settings.h"
#include "text.h"

#define ANIM_VBL 12      /* MAIN_MENU_DELAY: 250 ms */
#define DOUBLE_CLICK 25  /* frames between the clicks of a double click */

static FsSurf *C, *B; /* the composite (what is shown) and the background behind the windows */
static int current = -1;
static char file_name[40];

static const char *const colour_names[6] = { "Blue", "Green", "Red", "Yellow", "Orange", "Purple" };

/* ---------------------------------------------------------------- helpers */

static void surfaces(void)
{
    C = fs_comp();
    B = fs_back();
}

static void restore(WORD x, WORD y, WORD w, WORD h)
{
    fs_copy(C, B, x, y, w, h);
    fs_mark(x, y, w, h);
}

static void restore_all(void)
{
    restore(0, 0, FS_W, FS_H);
}

/* Sprite (bank, index) at (x, y), marked. */
static void put(const char *bank, unsigned index, WORD x, WORD y, BOOL offsets)
{
    const SpriteRec *r = fs_sprite(bank, index);
    if (!r)
        return;
    fs_put(C, r, x, y, offsets);
    if (offsets)
        x = (WORD)(x + r->ox), y = (WORD)(y + r->oy);
    fs_mark(x, y, (WORD)r->w, (WORD)r->h);
}

static BOOL in_box(WORD x, WORD y, WORD bx, WORD by, WORD bw, WORD bh)
{
    return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

static void num(char *s, unsigned long v)
{
    char t[12];
    int n = 0;
    do
        t[n++] = (char)('0' + v % 10);
    while ((v /= 10) && n < 11);
    while (n)
        *s++ = t[--n];
    *s = 0;
}

int menu_message(const char *title, const char *body, int buttons)
{
    static DlgSpec s;
    memset(&s, 0, sizeof s);
    s.title = title;
    s.body = body;
    s.buttons = buttons;
    return fs_dialog(&s, MS_PHASE_DIALOG);
}

/* A right-click's information (fheroes2 Dialog::ZERO: shown while the button is held; here
 * until the next click). */
static void tip(const char *title, const char *body)
{
    menu_message(title, body, DLG_NO_BUTTONS);
}

/* Push buttons: a released and a pressed sprite at a place (fheroes2::Button). */
typedef struct {
    const char *bank;
    UWORD released, pressed;
    WORD x, y;
} Button;

typedef struct {
    const Button *b;
    int n;
    int down;       /* pressed with the mouse, -1 none */
    BOOL shown;     /* it is drawn pressed */
    int latched;    /* drawn pressed for good (the scenario list's size filter), -1 none */
} Buttons;

static BOOL button_hit(const Button *b, WORD x, WORD y)
{
    const SpriteRec *r = fs_sprite(b->bank, b->released);
    return r && in_box(x, y, b->x, b->y, (WORD)r->w, (WORD)r->h);
}

static void button_draw(const Button *b, BOOL pressed)
{
    put(b->bank, pressed ? b->pressed : b->released, b->x, b->y, FALSE);
}

static void buttons_draw(Buttons *bs)
{
    int i;
    for (i = 0; i < bs->n; i++)
        button_draw(&bs->b[i], i == bs->latched || (i == bs->down && bs->shown));
}

/* The pressed look follows the mouse while the button is held. */
static void buttons_update(Buttons *bs)
{
    BOOL want = bs->down >= 0 && fs_lmb() && button_hit(&bs->b[bs->down], fs_mouse_x(), fs_mouse_y());
    if (bs->down >= 0 && want != bs->shown) {
        bs->shown = want;
        button_draw(&bs->b[bs->down], want || bs->down == bs->latched);
    }
}

/* Feed an input: the index of the button clicked (fheroes2 MouseClickLeft: pressed and
 * released on it), -1 if none; *used tells whether a button took the input. */
static int buttons_input(Buttons *bs, const FsInput *in, BOOL *used)
{
    int i;
    *used = FALSE;
    if (in->kind == FS_IN_DOWN) {
        for (i = 0; i < bs->n; i++)
            if (button_hit(&bs->b[i], in->x, in->y)) {
                bs->down = i;
                bs->shown = TRUE;
                button_draw(&bs->b[i], TRUE);
                *used = TRUE;
                return -1;
            }
    } else if (in->kind == FS_IN_UP && bs->down >= 0) {
        int k = bs->down;
        bs->down = -1;
        bs->shown = FALSE;
        button_draw(&bs->b[k], k == bs->latched);
        *used = TRUE;
        return button_hit(&bs->b[k], in->x, in->y) ? k : -1;
    }
    return -1;
}

static BOOL key_is(const FsInput *in, char ch)
{
    return in->kind == FS_IN_KEY && fs_key_char(in->code, 0) == ch;
}

static BOOL key_code(const FsInput *in, UWORD code)
{
    return in->kind == FS_IN_KEY && (in->code & 0x7F) == code;
}

/* The words of s wrapped into lines of at most w pixels in font; returns the line count. */
static int wrap(const char *s, int font, WORD w, char lines[][96], int max)
{
    int n = 0;
    while (*s && n < max) {
        char line[96];
        int len = 0, last_space = -1, k;
        while (*s == ' ')
            s++;
        while (s[len] && s[len] != '\n' && len < 95) {
            line[len] = s[len];
            line[len + 1] = 0;
            if (s[len] == ' ')
                last_space = len;
            if ((WORD)text_width(line, font) > w) {
                if (last_space > 0)
                    len = last_space;
                break;
            }
            len++;
        }
        for (k = 0; k < len; k++)
            lines[n][k] = s[k];
        lines[n][len] = 0;
        n++;
        s += len;
        if (*s == '\n')
            s++;
        if (!len && *s) /* a word wider than the box */
            s++;
    }
    return n;
}

/* ---------------------------------------------------------------- the main menu */

/* BTNSHNGL: per button the default frame (+1 the mouse over it, +2 pressed), placed by the
 * sprites' own offsets (fheroes2 NEWGAME_DEFAULT ...). */
static const UBYTE shingle_frame[5] = { 1, 5, 9, 13, 17 };
static const char shingle_key[5] = { 'n', 'l', 'h', 'c', 'q' };

void menu_background_main(void)
{
    int i;
    surfaces();
    fs_fill(B, 0, 0, FS_W, FS_H, 0);
    fs_blit_opaque(B, fs_sprite("HEROES", 0), 0, 0);
    for (i = 0; i < 5; i++)
        fs_draw(B, "BTNSHNGL", shingle_frame[i], 0, 0, TRUE);
}

static BOOL shingle_hit(int i, WORD x, WORD y)
{
    const SpriteRec *r = fs_sprite("BTNSHNGL", shingle_frame[i]);
    return r && in_box(x, y, r->ox, r->oy, (WORD)r->w, (WORD)r->h);
}

static void shingle_draw(int i, int state)
{
    const SpriteRec *r = fs_sprite("BTNSHNGL", shingle_frame[i]);
    if (!r)
        return;
    restore(r->ox, r->oy, (WORD)r->w, (WORD)r->h);
    put("BTNSHNGL", (unsigned)(shingle_frame[i] + state), 0, 0, TRUE);
}

static BOOL confirm_quit(void)
{
    return menu_message(NULL, "Are you sure you want to quit?", DLG_YES_NO) == DLG_BUTTON_YES;
}

/* fheroes2 Game::MainMenu's settingsArea: the door on the left of the picture. */
#define DOOR_X 63
#define DOOR_Y 202
#define DOOR_W 108
#define DOOR_H 160

int menu_main(void)
{
    int state[5] = { 0, 0, 0, 0, 0 }, down = -1, i, result = -1;
    ULONG lantern = 0, anim_at;
    FsInput in;
    surfaces();
    fs_set_phase(MS_PHASE_MAIN);
    restore_all();
    put("SHNGANIM", 0, 0, 0, TRUE);
    put("SHNGANIM", 1, 0, 0, TRUE); /* ICN::getAnimatedIcnIndex(SHNGANIM, 0, 0) */
    if (fs_fade_level() < 256)
        fs_fade_to(256, 16); /* after the credits: fadeInDisplay */
    anim_at = fs_frames();
    fs_flush_input();
    while (result < 0) {
        fs_frame();
        if (fs_frames() - anim_at >= ANIM_VBL) {
            anim_at = fs_frames();
            if (settings_get(SET_ANIMATION) != ANIMD_LOW) /* low: the lantern stands still */
                put("SHNGANIM", (unsigned)(1 + ++lantern % 39), 0, 0, TRUE);
        }
        for (i = 0; i < 5; i++) {
            int s = shingle_hit(i, fs_mouse_x(), fs_mouse_y()) ? (fs_lmb() && down == i ? 2 : 1) : 0;
            if (s != state[i])
                shingle_draw(i, state[i] = s);
        }
        while (result < 0 && fs_pop(&in)) {
            int hit = -1;
            for (i = 0; i < 5; i++)
                if (shingle_hit(i, in.x, in.y))
                    hit = i;
            if (hit < 0 && in_box(in.x, in.y, DOOR_X, DOOR_Y, DOOR_W, DOOR_H))
                hit = 5; /* the settings */
            if (in.kind == FS_IN_DOWN)
                down = hit;
            else if (in.kind == FS_IN_UP) {
                if (hit >= 0 && hit == down)
                    result = hit;
                down = -1;
            } else if (in.kind == FS_IN_RIGHT && hit == 5)
                tip("Game Settings", "Change the Amiga settings of the game: the FPS counter, the panel, the music source, the "
                                     "screen mode, the sound effects' memory, the intro, the animation, the log file.");
            else if (in.kind == FS_IN_RIGHT && hit >= 0) {
                static const char *const t[5][2] = {
                    { "New Game", "Start a single or multi-player game." },
                    { "Load Game", "Load a previously saved game." },
                    { "High Scores", "View the high scores screen." },
                    { "Credits", "View the credits screen." },
                    { "Quit", "Quit Heroes of Might and Magic II and return to the operating system." },
                };
                tip(t[hit][0], t[hit][1]);
            } else if (in.kind == FS_IN_KEY) {
                if (key_code(&in, FS_K_ESC))
                    result = 4;
                for (i = 0; i < 5; i++)
                    if (key_is(&in, shingle_key[i]))
                        result = i;
                if (key_is(&in, 't'))
                    result = 5;
            }
            if (result == 2) { /* Game::DisplayHighScores, then the main menu again */
                hiscore_show(NULL);
                menu_background_main();
                fs_set_phase(MS_PHASE_MAIN);
                restore_all();
                put("SHNGANIM", 0, 0, 0, TRUE);
                put("SHNGANIM", (unsigned)(1 + lantern % 39), 0, 0, TRUE);
                for (i = 0; i < 5; i++)
                    state[i] = 0;
                down = -1;
                fs_flush_input();
                result = -1;
            } else if (result == 4 && !confirm_quit())
                result = -1;
        }
    }
    fs_bank_drop("SHNGANIM"); /* 1.1 MB: only the main menu shows it */
    return result == 0 ? MM_NEW_GAME : result == 1 ? MM_LOAD_GAME : result == 3 ? MM_CREDITS : result == 5 ? MM_SETTINGS : MM_QUIT;
}

/* ---------------------------------------------------------------- new game / load game */

static const Button type_buttons[4] = {
    { "BTNNEWGM", 0, 1, 455, 45 },  /* Standard Game */
    { "BTNNEWGM", 2, 3, 455, 110 }, /* Campaign Game */
    { "BTNNEWGM", 4, 5, 455, 175 }, /* Multi-Player Game */
    { "BTNNEWGM", 6, 7, 455, 375 }, /* Cancel */
};

/* Game::NewMulti (BTNMP, the original's buttons: Hot Seat, Network; Cancel) and
 * Game::SelectCountPlayers (BTNHOTST: 2..6 players; Cancel), in the new game menu's place. */
static const Button multi_buttons[3] = {
    { "BTNMP", 0, 1, 455, 45 },  /* Hot Seat */
    { "BTNMP", 2, 3, 455, 110 }, /* Network */
    { "BTNMP", 8, 9, 455, 375 }, /* Cancel */
};
static const Button count_buttons[6] = {
    { "BTNHOTST", 0, 1, 455, 45 },   /* 2 Players */
    { "BTNHOTST", 2, 3, 455, 110 },  /* 3 */
    { "BTNHOTST", 4, 5, 455, 175 },  /* 4 */
    { "BTNHOTST", 6, 7, 455, 240 },  /* 5 */
    { "BTNHOTST", 8, 9, 455, 305 },  /* 6 */
    { "BTNHOTST", 10, 11, 455, 375 }, /* Cancel */
};
/* Original Campaign, Expansion Campaign, Cancel (X_LOADCM, in the menu's place: fheroes2's
 * buttons there are its own, the expansion's art is these) */
static const Button campaign_buttons[3] = {
    { "X_LOADCM", 0, 1, 455, 45 },  /* Original Campaign */
    { "X_LOADCM", 2, 3, 455, 110 }, /* Expansion Campaign */
    { "X_LOADCM", 4, 5, 455, 375 }, /* Cancel */
};
static BOOL have_sw_campaign, have_pol_campaign;

void menu_set_campaigns(BOOL original, BOOL expansion)
{
    have_sw_campaign = original;
    have_pol_campaign = expansion;
}
static const Button *menu_buttons = type_buttons; /* the column shown (menu_pos) */
static int menu_nbuttons = 4;

/* A column of buttons on REDBACK until one is clicked (keys: keys[i] for button i, Esc the
 * last); tips[i] their right-click texts. Returns the button. */
static int button_column(const Button *b, int n, const char *keys, const char *const tips[][2], int phase)
{
    Buttons bs = { b, n, -1, FALSE, -1 };
    FsInput in;
    int result = -1, i;
    BOOL used;
    menu_buttons = b, menu_nbuttons = n;
    fs_set_phase(phase);
    restore_all();
    put("REDBACK", 0, 405, 5, FALSE);
    buttons_draw(&bs);
    fs_flush_input();
    while (result < 0) {
        fs_frame();
        buttons_update(&bs);
        while (result < 0 && fs_pop(&in)) {
            int k = buttons_input(&bs, &in, &used);
            for (i = 0; keys[i]; i++)
                if (key_is(&in, keys[i]))
                    k = i;
            if (key_code(&in, FS_K_ESC))
                k = n - 1;
            if (in.kind == FS_IN_RIGHT)
                for (i = 0; i < n; i++)
                    if (button_hit(&b[i], in.x, in.y))
                        tip(tips[i][0], tips[i][1]);
            if (k >= 0)
                result = k;
        }
    }
    return result;
}

int menu_game_type(BOOL load)
{
    static const char *const t[4][2] = {
        { "Standard Game", "A single player game playing out a single map." },
        { "Campaign Game", "A single player game playing through a series of maps." },
        { "Multi-Player Game", "A multi-player game, with several human players competing against each other on a single map." },
        { "Cancel", "Cancel back to the main menu." },
    };
    static const char *const tm[3][2] = {
        { "Hot Seat", "Play a Hot Seat game, where 2 to 6 players play on the same computer, switching into the 'Hot Seat' when it is their turn." },
        { "Network", "Play a network game, where 2 players use their own computers connected through a LAN." },
        { "Cancel", "Cancel back to the main menu." },
    };
    static const char *const tc[6][2] = {
        { "2 Players", "Play with 2 human players, and optionally, up to 4 additional computer players." },
        { "3 Players", "Play with 3 human players, and optionally, up to 3 additional computer players." },
        { "4 Players", "Play with 4 human players, and optionally, up to 2 additional computer players." },
        { "5 Players", "Play with 5 human players, and optionally, up to 1 additional computer player." },
        { "6 Players", "Play with 6 human players." },
        { "Cancel", "Cancel back to the main menu." },
    };
    int k;
    surfaces();
    for (;;) {
        k = button_column(type_buttons, 4, "scm", t, MS_PHASE_GAME_TYPE);
        if (k == 1) {
            static const char *const tc2[3][2] = {
                { "Original Campaign", "Either Roland's or Archibald's campaign from the original Heroes of Might and Magic II." },
                { "Expansion Campaign", "One of the four new campaigns from the Price of Loyalty expansion set." },
                { "Cancel", "Cancel back to the main menu." },
            };
            if (!have_sw_campaign && !have_pol_campaign) {
                menu_message("Campaign Game", "The campaign maps are not in the maps drawer.", DLG_OK);
                continue;
            }
            if (load)
                return MENU_CAMPAIGN_ORIGINAL; /* the campaign saves */
            if (!have_pol_campaign)
                return MENU_CAMPAIGN_ORIGINAL;
            k = button_column(campaign_buttons, 3, "oe", tc2, MS_PHASE_CAMPAIGN_TYPE);
            if (k == 2)
                return 0;
            if (k == 0 && !have_sw_campaign) {
                menu_message("Campaign Game", "The original campaign's maps are not in the maps drawer.", DLG_OK);
                continue;
            }
            return k == 0 ? MENU_CAMPAIGN_ORIGINAL : MENU_CAMPAIGN_EXPANSION;
        }
        if (k != 2)
            return k == 0 ? 1 : 0;
        /* Game::NewMulti / LoadMulti */
        for (;;) {
            k = button_column(multi_buttons, 3, "hn", tm, MS_PHASE_MULTI);
            if (k != 1)
                break;
            menu_message("Network", "Network games are not available on the Amiga.", DLG_OK);
        }
        if (k == 2)
            return 0; /* fheroes2: back to the main menu */
        if (load)
            return 2; /* the hot seat saves */
        k = button_column(count_buttons, 6, "23456", tc, MS_PHASE_PLAYERS);
        return k < 5 ? k + 2 : 0;
    }
}

/* ---------------------------------------------------------------- the game setup */

/* NGHSBKG drawn by its offsets: the window at x 16; fheroes2's active area (roi) starts 16
 * further in. */
#define SET_ROI_X 32
#define SET_ROI_Y 16
#define SET_ROI_W 388
#define SET_OPP_Y (SET_ROI_Y + 181) /* pointOpponentInfo */
#define SET_CLASS_Y (SET_ROI_Y + 265) /* pointClassInfo */
#define SET_HCAP_Y (SET_CLASS_Y + 69)  /* PlayersInfo handicapRoi */
#define SET_INFO_X (SET_ROI_X + 8)
#define SET_DIFF_Y (SET_ROI_Y + 78)

static const WORD diff_x[5] = { SET_ROI_X + 8, SET_ROI_X + 85, SET_ROI_X + 161, SET_ROI_X + 238, SET_ROI_X + 315 };

static const Button setup_buttons[3] = {
    { "NGEXTRA", 64, 65, 325, 45 }, /* Select (the scenario list) */
    { "NGEXTRA", 66, 67, 47, 380 }, /* Okay */
    { "NGEXTRA", 68, 69, 303, 380 }, /* Cancel */
};

static const MapInfo *set_mi;
static WorldSetup *set_st;
static int set_players[6], set_nplayers;
static int set_humans;      /* 1: standard; 2..6: hot seat, setup->humans */
static int set_selected = -1; /* hot seat: the player clicked first (PlayersInfo currentSelectedPlayer) */

/* The setup's players for maps[k]: the defaults, and for hot seat its human colours. */
static void setup_for_map(WorldSetup *st)
{
    int c;
    menu_setup_default(set_mi, st);
    set_selected = -1;
    if (set_humans < 2)
        return;
    st->humans = mapinfo_hot_seat_humans(set_mi, set_humans);
    for (c = 5; c >= 0; c--)
        if (st->humans & (1u << c))
            st->human = (uint8_t)c;
}

static BOOL is_human(int c)
{
    return set_humans >= 2 ? (set_st->humans & (1u << c)) != 0 : c == set_st->human;
}

void menu_setup_default(const MapInfo *mi, WorldSetup *st)
{
    int c;
    memset(st, 0, sizeof *st);
    st->human = C_NONE;
    for (c = 0; c < 6; c++) {
        if (st->human == C_NONE && (mi->humans & (1u << c)))
            st->human = (uint8_t)c;
        st->race[c] = (uint8_t)(mapinfo_race(mi, c) < 6 ? mapinfo_race(mi, c) : R_RANDOM);
    }
    st->difficulty = DIFF_NORMAL;
}

unsigned menu_rating(const MapInfo *mi, unsigned d)
{
    static const UBYTE map_r[4] = { 0, 20, 40, 80 }, game_r[5] = { 0, 30, 50, 70, 90 };
    return 50u + (mi->difficulty < 4 ? map_r[mi->difficulty] : 80u) + (d < 5 ? game_r[d] : 0u);
}

/* Game::GetStep4Player */
static WORD step4player(int i, int w, int n)
{
    return (WORD)(i * w * 6 / n + w * (6 - n) / (2 * n));
}

/* the handicap icon of player i (NGEXTRA 0..2, 78 for a computer player): Game::GetStep4Player
 * by the icon's own width */
static WORD hcap_x(int i)
{
    const SpriteRec *r = fs_sprite("NGEXTRA", 0);
    return (WORD)(SET_INFO_X + step4player(i, r ? r->w : 62, set_nplayers));
}

static WORD hcap_w(void)
{
    const SpriteRec *r = fs_sprite("NGEXTRA", 0);
    return (WORD)(r ? r->w : 62);
}

static void setup_players(void)
{
    int c;
    set_nplayers = 0;
    for (c = 0; c < 6; c++)
        if (set_mi->kingdoms & (1u << c))
            set_players[set_nplayers++] = c;
}

static unsigned class_icon(int c)
{
    unsigned r = mapinfo_race(set_mi, (unsigned)c);
    BOOL active = mapinfo_race_choosable(set_mi, (unsigned)c);
    if (active)
        r = set_st->race[c];
    if (r == R_RANDOM)
        return 58;                                   /* Race::getRaceIcnIndex */
    if (r == RACE_MULTI)
        return active ? 57 : 76;
    return (active ? 51 : 70) + r;
}

static void setup_draw(void)
{
    const MapInfo *mi = set_mi;
    char s[32];
    int i, d;
    restore(0, 0, 448, 448);
    put("NGHSBKG", 1, 0, 0, TRUE); /* the shadow */
    put("NGHSBKG", 0, 0, 0, TRUE);
    /* DrawScenarioStaticInfo */
    fs_text_centre(C, SET_ROI_X, SET_ROI_W, SET_ROI_Y + 9, "Scenario:", UI_FONT_NORMAL, UI_TEXT_WHITE);
    fs_text_centre(C, SET_ROI_X, SET_ROI_W, SET_ROI_Y + 59, "Game Difficulty:", UI_FONT_NORMAL, UI_TEXT_WHITE);
    fs_text_centre(C, SET_ROI_X, SET_ROI_W, SET_ROI_Y + 164, "Opponents:", UI_FONT_NORMAL, UI_TEXT_WHITE);
    fs_text_centre(C, SET_ROI_X, SET_ROI_W, SET_ROI_Y + 248, "Class:", UI_FONT_NORMAL, UI_TEXT_WHITE);
    /* RedrawMapTitle: centred between the box's left edge and the Select button */
    {
        FsRect cl = { 46, 40, 322, 70 };
        WORD tw = (WORD)text_width(mi->name, UI_FONT_NORMAL);
        fs_text_clip(C, &cl, (WORD)(46 + (276 > tw ? (276 - tw) / 2 : 0)), 48, mi->name, UI_FONT_NORMAL, UI_TEXT_WHITE);
    }
    /* RedrawDifficultyInfo, the level cursor */
    for (d = 0; d < 5; d++) {
        const char *t = difficulty_name((unsigned)d);
        fs_text(C, (WORD)(SET_INFO_X + 31 + 77 * d + (d == 1) - (WORD)text_width(t, UI_FONT_SMALL) / 2), SET_ROI_Y + 79 + 69, t,
                UI_FONT_SMALL, UI_TEXT_WHITE);
    }
    put("NGEXTRA", 62, (WORD)(diff_x[set_st->difficulty] - 3), (WORD)(SET_DIFF_Y - 3), FALSE);
    /* PlayersInfo::RedrawInfo, right to left for the shadows */
    for (i = set_nplayers - 1; i >= 0; i--) {
        int c = set_players[i];
        WORD x = (WORD)(SET_INFO_X + step4player(i, 62, set_nplayers));
        unsigned icon = (is_human(c) ? 9 : (set_mi->computers & ~set_mi->humans & (1u << c)) ? 15 : 3) + c + 24;
        const char *rn;
        put("NGEXTRA", 60, (WORD)(x - 5), (WORD)(SET_OPP_Y + 3), FALSE);
        put("NGEXTRA", icon, x, SET_OPP_Y, FALSE);
        if (c == set_selected) { /* DrawBorder(selection, 214) */
            const SpriteRec *r = fs_sprite("NGEXTRA", icon);
            UBYTE col = fs_nearest(0xF8, 0xE0, 0x40);
            WORD w = r ? (WORD)r->w : 62, h = r ? (WORD)r->h : 45;
            fs_fill(C, x, SET_OPP_Y, w, 1, col);
            fs_fill(C, x, (WORD)(SET_OPP_Y + h - 1), w, 1, col);
            fs_fill(C, x, SET_OPP_Y, 1, h, col);
            fs_fill(C, (WORD)(x + w - 1), SET_OPP_Y, 1, h, col);
        }
        fs_text_centre(C, (WORD)(x + 2), 58, (WORD)(SET_OPP_Y + 45 + 1), colour_names[c], UI_FONT_SMALL, UI_TEXT_WHITE);
        put("NGEXTRA", 61, (WORD)(x - 5), (WORD)(SET_CLASS_Y + 3), FALSE);
        put("NGEXTRA", class_icon(c), x, SET_CLASS_Y, FALSE);
        rn = race_name(mapinfo_race_choosable(set_mi, (unsigned)c) ? set_st->race[c] : mapinfo_race(set_mi, (unsigned)c));
        fs_text_centre(C, (WORD)(x - 31), 124, (WORD)(SET_CLASS_Y + 45 + 4), rn, UI_FONT_SMALL, UI_TEXT_WHITE);
        put("NGEXTRA", 59, (WORD)(hcap_x(i) - 5), (WORD)(SET_HCAP_Y + 3), FALSE);
        put("NGEXTRA", is_human(c) && set_st->handicap[c] <= HANDICAP_SEVERE ? set_st->handicap[c] : 78, hcap_x(i), SET_HCAP_Y, FALSE);
    }
    /* RedrawRatingInfo */
    strcpy(s, "Rating ");
    num(s + strlen(s), menu_rating(mi, set_st->difficulty));
    strcat(s, "%");
    fs_text_centre(C, SET_ROI_X, SET_ROI_W, SET_ROI_Y + 372, s, UI_FONT_NORMAL, UI_TEXT_WHITE);
}

static BOOL menu_scenarios(const MapListEntry *maps, int nmaps, int *map);

/* PlayersInfo::SwapPlayers: two players of the same control swap their races (where both may
 * change), a human and a computer player their control where both colours allow either. */
static BOOL swap_players(int a, int b)
{
    uint8_t both = mapinfo_comp_human(set_mi);
    if (is_human(a) != is_human(b)) {
        if (!(both & (1u << a)) || !(both & (1u << b)))
            return FALSE;
        set_st->humans ^= (uint8_t)((1u << a) | (1u << b));
    }
    {
        uint8_t h = set_st->handicap[a];
        set_st->handicap[a] = set_st->handicap[b];
        set_st->handicap[b] = h;
    }
    if (mapinfo_race_choosable(set_mi, (unsigned)a) && mapinfo_race_choosable(set_mi, (unsigned)b)) {
        uint8_t r = set_st->race[a];
        set_st->race[a] = set_st->race[b];
        set_st->race[b] = r;
    }
    for (a = 5; a >= 0; a--)
        if (set_st->humans & (1u << a))
            set_st->human = (uint8_t)a;
    return TRUE;
}

BOOL menu_setup(const MapListEntry *maps, int nmaps, int *map, int players, WorldSetup *st)
{
    Buttons bs = { setup_buttons, 3, -1, FALSE, -1 };
    FsInput in;
    int result = -1, i;
    BOOL used;
    surfaces();
    if (*map < 0 || *map >= nmaps)
        *map = 0;
    set_mi = &maps[*map].mi;
    set_st = st;
    set_humans = players;
    setup_for_map(st);
    setup_players();
    current = *map;
    fs_set_phase(MS_PHASE_SETUP);
    restore_all();
    setup_draw();
    buttons_draw(&bs);
    fs_flush_input();
    while (result < 0) {
        BOOL redraw = FALSE;
        fs_frame();
        buttons_update(&bs);
        while (result < 0 && fs_pop(&in)) {
            int k = buttons_input(&bs, &in, &used);
            if (key_is(&in, 's'))
                k = 0;
            else if (key_code(&in, FS_K_RETURN) || key_code(&in, FS_K_ENTER))
                k = 1;
            else if (key_code(&in, FS_K_ESC))
                k = 2;
            if (k == 0) {
                int m = *map;
                if (menu_scenarios(maps, nmaps, &m) && m != *map) {
                    /* The map is changed: the players get their defaults again. */
                    *map = m;
                    set_mi = &maps[m].mi;
                    setup_for_map(st);
                    setup_players();
                }
                current = *map;
                fs_set_phase(MS_PHASE_SETUP);
                restore_all();
                setup_draw();
                buttons_draw(&bs);
                fs_flush_input();
                break;
            }
            if (k == 1 || k == 2) {
                result = k;
                break;
            }
            if (used || in.kind != FS_IN_UP) {
                if (in.kind == FS_IN_RIGHT) {
                    for (i = 0; i < 5; i++)
                        if (in_box(in.x, in.y, diff_x[i], SET_DIFF_Y, 71, 71))
                            tip("Game Difficulty", "This lets you change the starting difficulty at which you will play. Higher "
                                                   "difficulty levels start you off with fewer resources, and at the higher "
                                                   "settings, give extra resources to the computer.");
                    for (i = 0; i < set_nplayers; i++) {
                        WORD x = (WORD)(SET_INFO_X + step4player(i, 62, set_nplayers));
                        if (in_box(in.x, in.y, x, SET_OPP_Y, 62, 45))
                            tip("Opponents", "This lets you change player starting positions and colors. A particular color will "
                                             "always start in a particular location. Some positions may only be played by a "
                                             "computer player or only by a human player.");
                        else if (in_box(in.x, in.y, x, SET_CLASS_Y, 62, 45))
                            tip("Class", "This lets you change the class of a player. Classes are not always changeable. "
                                         "Depending on the scenario, a player may receive additional towns and/or heroes not "
                                         "of their primary alignment.");
                        else if (in_box(in.x, in.y, hcap_x(i), SET_HCAP_Y, hcap_w(), 31))
                            tip("Handicap", "This lets you change the handicap of a particular player. Only human players may "
                                            "have a handicap. Handicapped players start with fewer resources and earn 15 or 30% "
                                            "fewer resources per turn for mild and severe handicaps, respectively.");
                    }
                }
                continue;
            }
            /* a click on the window: a difficulty, an opponent, a class */
            for (i = 0; i < 5; i++)
                if (in_box(in.x, in.y, diff_x[i], SET_DIFF_Y, 71, 71) && st->difficulty != i) {
                    st->difficulty = (uint8_t)i; /* Game::saveDifficulty */
                    redraw = TRUE;
                }
            for (i = 0; i < set_nplayers; i++) {
                int c = set_players[i];
                WORD x = (WORD)(SET_INFO_X + step4player(i, 62, set_nplayers));
                if (in_box(in.x, in.y, x, SET_OPP_Y, 62, 45) && set_humans >= 2) {
                    /* multiplayer: select, unselect, or swap with the one selected */
                    if (set_selected < 0)
                        set_selected = c;
                    else if (set_selected == c || swap_players(c, set_selected))
                        set_selected = -1;
                    redraw = TRUE;
                } else if (in_box(in.x, in.y, x, SET_OPP_Y, 62, 45) && (set_mi->humans & (1u << c)) && st->human != c) {
                    if (st->human < 6) { /* the handicap goes with the human player */
                        st->handicap[c] = st->handicap[st->human];
                        st->handicap[st->human] = HANDICAP_NONE;
                    }
                    st->human = (uint8_t)c; /* single player: the clicked colour becomes the human */
                    redraw = TRUE;
                } else if (in_box(in.x, in.y, hcap_x(i), SET_HCAP_Y, hcap_w(), 31) && is_human(c)) {
                    st->handicap[c] = (uint8_t)(st->handicap[c] >= HANDICAP_SEVERE ? HANDICAP_NONE : st->handicap[c] + 1);
                    redraw = TRUE;
                } else if (in_box(in.x, in.y, x, SET_CLASS_Y, 62, 45) && mapinfo_race_choosable(set_mi, (unsigned)c)) {
                    /* Race::getNextRace: Knight .. Necromancer, Random */
                    st->race[c] = (uint8_t)(st->race[c] == R_RANDOM ? R_KNIGHT : st->race[c] == R_NECROMANCER ? R_RANDOM : st->race[c] + 1);
                    redraw = TRUE;
                }
            }
        }
        if (redraw) {
            setup_draw();
            buttons_draw(&bs);
        }
    }
    return result == 1;
}

/* ---------------------------------------------------------------- the scenario list */

#define SL_X 131 /* (640 - 377) / 2 */
#define SL_Y 11  /* (480 - 458) / 2 */
#define SL_ROWS 9
#define SL_ROW_H 19 /* 175 / 9 */
#define SL_LIST_Y (SL_Y + 55)
#define SL_INFO_Y (SL_Y + 265)

static const Button list_buttons[8] = {
    { "REQUESTS", 9, 10, SL_X + 37, SL_Y + 22 },   /* S */
    { "REQUESTS", 11, 12, SL_X + 99, SL_Y + 22 },  /* M */
    { "REQUESTS", 13, 14, SL_X + 161, SL_Y + 22 }, /* L */
    { "REQUESTS", 15, 16, SL_X + 223, SL_Y + 22 }, /* X-L */
    { "REQUESTS", 17, 18, SL_X + 285, SL_Y + 22 }, /* All */
    { "REQUESTS", 1, 2, SL_X + 140, SL_Y + 410 },  /* Okay */
    { "REQUESTS", 5, 6, SL_X + 327, SL_Y + 55 },   /* up */
    { "REQUESTS", 7, 8, SL_X + 327, SL_Y + 217 },  /* down */
};

static const MapListEntry *sl_maps;
static int sl_idx[GF_MAX_MAPS], sl_n, sl_top, sl_cur; /* the filtered list, its top row, the current entry */

static int sl_build(int nmaps, int size, int keep)
{
    int i;
    sl_n = 0;
    for (i = 0; i < nmaps; i++)
        if (size < 0 || mapinfo_size_class(&sl_maps[i].mi) == size)
            sl_idx[sl_n++] = i;
    sl_cur = 0;
    for (i = 0; i < sl_n; i++)
        if (sl_idx[i] == keep)
            sl_cur = i;
    return sl_n;
}

static void sl_visible(void)
{
    if (sl_cur < sl_top)
        sl_top = sl_cur;
    if (sl_cur >= sl_top + SL_ROWS)
        sl_top = sl_cur - SL_ROWS + 1;
    if (sl_top > sl_n - SL_ROWS)
        sl_top = sl_n - SL_ROWS;
    if (sl_top < 0)
        sl_top = 0;
}

static void map_icons(const MapInfo *mi, WORD x_players, WORD x_size, WORD x_victory, WORD x_loss, WORD y)
{
    int cls = mapinfo_size_class(mi);
    put("REQUESTS", (unsigned)(19 + mapinfo_count(mi->kingdoms)), x_players, y, FALSE);
    if (cls >= 0)
        put("REQUESTS", (unsigned)(26 + cls), x_size, y, FALSE);
    if (mi->victory <= VIC_COLLECT_GOLD)
        put("REQUESTS", 30u + mi->victory, x_victory, y, FALSE);
    if (mi->loss <= LOSS_OUT_OF_TIME)
        put("REQUESTS", 36u + mi->loss, x_loss, y, FALSE);
}

static void sl_draw(Buttons *bs)
{
    int i;
    restore(SL_X - 16, SL_Y, 377 + 16, 458 + 16);
    put("REQSBKG", 1, SL_X - 16, SL_Y + 16, FALSE); /* the shadow */
    put("REQSBKG", 0, SL_X, SL_Y, FALSE);
    buttons_draw(bs);
    for (i = 0; i < SL_ROWS && sl_top + i < sl_n; i++) {
        const MapInfo *mi = &sl_maps[sl_idx[sl_top + i]].mi;
        WORD y = (WORD)(SL_LIST_Y + i * SL_ROW_H + 4);
        FsRect cl = { SL_X + 104, SL_LIST_Y, SL_X + 264, SL_LIST_Y + SL_ROWS * SL_ROW_H };
        WORD tw = (WORD)text_width(mi->name, UI_FONT_NORMAL);
        map_icons(mi, SL_X + 48, SL_X + 67, SL_X + 266, SL_X + 285, y);
        fs_text_clip(C, &cl, (WORD)(SL_X + 104 + (160 > tw ? (160 - tw) / 2 : 0)), (WORD)(y - 1), mi->name, UI_FONT_NORMAL,
                     sl_top + i == sl_cur ? UI_TEXT_YELLOW : UI_TEXT_WHITE);
    }
    /* the scroll bar's slider */
    put("ESCROLL", 3, SL_X + 330, (WORD)(SL_Y + 73 + (sl_n > SL_ROWS ? (LONG)sl_top * (140 - 17) / (sl_n - SL_ROWS) : 0)), FALSE);
    if (sl_n) {
        const MapInfo *mi = &sl_maps[sl_idx[sl_cur]].mi;
        static char lines[6][96];
        int n, k;
        WORD tw = (WORD)text_width(mi->name, UI_FONT_NORMAL);
        map_icons(mi, SL_X + 45, SL_X + 64, SL_X + 276, SL_X + 295, SL_INFO_Y);
        fs_text(C, (WORD)(SL_X + 108 + (160 > tw ? (160 - tw) / 2 : 0)), SL_INFO_Y + 2, mi->name, UI_FONT_NORMAL, UI_TEXT_WHITE);
        fs_text(C, (WORD)(SL_X + 210 - (WORD)text_width("Map difficulty:", UI_FONT_NORMAL)), SL_Y + 293, "Map difficulty:",
                UI_FONT_NORMAL, UI_TEXT_WHITE);
        fs_text_centre(C, SL_X + 220, 114, SL_Y + 293, difficulty_name(mi->difficulty), UI_FONT_NORMAL, UI_TEXT_WHITE);
        n = wrap(mi->desc, UI_FONT_NORMAL, 284, lines, 5);
        for (k = 0; k < n; k++)
            fs_text_centre(C, SL_X + 46, 284, (WORD)(SL_Y + 321 + k * 17), lines[k], UI_FONT_NORMAL, UI_TEXT_WHITE);
    }
}

static BOOL menu_scenarios(const MapListEntry *maps, int nmaps, int *map)
{
    static int size_filter = -1; /* currentMapFilter: kept between calls */
    Buttons bs = { list_buttons, 8, -1, FALSE, -1 };
    FsInput in;
    int result = -1, last_row = -1;
    ULONG last_up = 0;
    BOOL used;
    sl_maps = maps;
    if (!sl_build(nmaps, size_filter, *map))
        sl_build(nmaps, size_filter = -1, *map);
    bs.latched = size_filter < 0 ? 4 : size_filter;
    sl_top = sl_cur - SL_ROWS / 2;
    sl_visible();
    current = sl_n ? sl_idx[sl_cur] : -1;
    fs_set_phase(MS_PHASE_SCENARIOS);
    sl_draw(&bs);
    fs_flush_input();
    while (result < 0) {
        BOOL redraw = FALSE;
        fs_frame();
        buttons_update(&bs);
        while (result < 0 && fs_pop(&in)) {
            int k = buttons_input(&bs, &in, &used), old = sl_cur;
            if (key_code(&in, FS_K_RETURN) || key_code(&in, FS_K_ENTER))
                k = 5;
            else if (key_code(&in, FS_K_ESC))
                result = 0;
            else if (key_code(&in, FS_K_UP) && sl_cur > 0)
                sl_cur--;
            else if (key_code(&in, FS_K_DOWN) && sl_cur < sl_n - 1)
                sl_cur++;
            if (k >= 0 && k < 5) {
                int size = k == 4 ? -1 : k, keep = sl_n ? sl_idx[sl_cur] : -1;
                if (!sl_build(nmaps, size, keep)) {
                    menu_message(NULL, "No maps exist at that size.", DLG_OK);
                    sl_build(nmaps, size_filter, keep);
                } else {
                    size_filter = size;
                    bs.latched = k;
                    sl_top = sl_cur - SL_ROWS / 2;
                }
                redraw = TRUE;
            } else if (k == 5 && sl_n)
                result = 1;
            else if (k == 6 && sl_top > 0)
                sl_top--, redraw = TRUE;
            else if (k == 7 && sl_top < sl_n - SL_ROWS)
                sl_top++, redraw = TRUE;
            else if (!used && in.kind == FS_IN_UP && in_box(in.x, in.y, SL_X + 55, SL_LIST_Y, 270, SL_ROWS * SL_ROW_H)) {
                int row = (in.y - SL_LIST_Y) / SL_ROW_H;
                if (sl_top + row < sl_n) {
                    sl_cur = sl_top + row;
                    if (row == last_row && fs_frames() - last_up < DOUBLE_CLICK)
                        result = 1; /* ActionListDoubleClick */
                    last_row = row;
                    last_up = fs_frames();
                    redraw = TRUE;
                }
            } else if (!used && in.kind == FS_IN_UP && in_box(in.x, in.y, SL_X + 328, SL_Y + 73, 12, 140) && sl_n > SL_ROWS) {
                sl_top = (int)((LONG)(in.y - SL_Y - 73) * (sl_n - SL_ROWS) / 140);
                redraw = TRUE;
            } else if (in.kind == FS_IN_RIGHT) {
                if (in_box(in.x, in.y, SL_X + 48, SL_LIST_Y, 18, SL_ROWS * SL_ROW_H) || in_box(in.x, in.y, SL_X + 45, SL_INFO_Y, 18, 18))
                    tip("Players Icon", "Indicates how many players total are in the scenario. Any positions not occupied by "
                                        "human players will be occupied by computer players.");
                else if (in_box(in.x, in.y, SL_X + 67, SL_LIST_Y, 18, SL_ROWS * SL_ROW_H) || in_box(in.x, in.y, SL_X + 64, SL_INFO_Y, 18, 18))
                    tip("Size Icon", "Indicates whether the map is small (36 x 36), medium (72 x 72), large (108 x 108), or "
                                     "extra large (144 x 144).");
                else if (in_box(in.x, in.y, SL_X + 46, SL_Y + 318, 292, 90) && sl_n)
                    tip("Selected Map Description", sl_maps[sl_idx[sl_cur]].mi.desc);
            }
            if (sl_cur != old) {
                sl_visible();
                redraw = TRUE;
            }
        }
        if (redraw) {
            if (sl_top > sl_n - SL_ROWS)
                sl_top = sl_n - SL_ROWS;
            if (sl_top < 0)
                sl_top = 0;
            current = sl_n ? sl_idx[sl_cur] : -1;
            sl_draw(&bs);
        }
    }
    if (result == 1 && sl_n)
        *map = sl_idx[sl_cur];
    return result == 1;
}

/* ---------------------------------------------------------------- the save / load list */

#define FL_X 131 /* (640 - 377) / 2 */
#define FL_Y 58  /* (480 - 364) / 2 */
#define FL_ROWS 11
#define FL_ROW_H 19 /* 215 / 11 */
#define FL_LIST_X (FL_X + 40)
#define FL_LIST_Y (FL_Y + 55)
#define FL_FIELD_X (FL_X + 42)
#define FL_FIELD_Y (FL_Y + 286)
#define FL_NAME_MAX 26

static const Button file_buttons[4] = {
    { "REQUEST", 1, 2, FL_X + 34, FL_Y + 315 },  /* Okay */
    { "REQUEST", 3, 4, FL_X + 244, FL_Y + 315 }, /* Cancel */
    { "REQUEST", 5, 6, FL_X + 327, FL_Y + 55 },  /* up */
    { "REQUEST", 7, 8, FL_X + 327, FL_Y + 257 }, /* down */
};

static const SaveListEntry *fl_saves;
static int fl_n, fl_top, fl_cur;
static BOOL fl_save;

/* "20 Oct 22:15" */
static void date_text(char *s, const SaveListEntry *e)
{
    static const char mon[12][4] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    num(s, e->mday);
    strcat(s, " ");
    strcat(s, mon[(e->month - 1) % 12]);
    strcat(s, " ");
    s += strlen(s);
    *s++ = (char)('0' + e->hour / 10), *s++ = (char)('0' + e->hour % 10), *s++ = ':';
    *s++ = (char)('0' + e->minute / 10), *s++ = (char)('0' + e->minute % 10), *s = 0;
}

static void fl_draw(Buttons *bs)
{
    int i;
    FsRect name_cl = { FL_LIST_X, FL_LIST_Y, FL_LIST_X + 150, FL_LIST_Y + FL_ROWS * FL_ROW_H };
    restore(FL_X - 16, FL_Y, 377 + 32, 364 + 16);
    put("REQBKG", 1, FL_X - 16, FL_Y + 16, FALSE); /* the shadow */
    put("REQBKG", 0, FL_X, FL_Y, FALSE);
    buttons_draw(bs);
    fs_text_centre(C, FL_X, 377, FL_Y + 28, fl_save ? "File to Save:" : "File to Load:", UI_FONT_NORMAL, UI_TEXT_YELLOW);
    for (i = 0; i < FL_ROWS && fl_top + i < fl_n; i++) {
        const SaveListEntry *e = &fl_saves[fl_top + i];
        WORD y = (WORD)(FL_LIST_Y + i * FL_ROW_H + 2);
        char info[40];
        int col = fl_top + i == fl_cur ? UI_TEXT_YELLOW : UI_TEXT_WHITE;
        fs_text_clip(C, &name_cl, FL_LIST_X + 5, y, e->stem, UI_FONT_NORMAL, col);
        strcpy(info, "Day ");
        num(info + 4, e->day);
        strcat(info, "  ");
        date_text(info + strlen(info), e);
        fs_text(C, (WORD)(FL_LIST_X + 262 - (WORD)text_width(info, UI_FONT_SMALL)), (WORD)(y + 4), info, UI_FONT_SMALL, col);
    }
    put("ESCROLL", 3, FL_X + 330, (WORD)(FL_Y + 73 + (fl_n > FL_ROWS ? (LONG)fl_top * (180 - 17) / (fl_n - FL_ROWS) : 0)), FALSE);
    /* the name field (redrawTextInputField), with a cursor while saving */
    {
        char t[48];
        WORD tw;
        FsRect cl = { FL_FIELD_X, FL_FIELD_Y, FL_FIELD_X + 260, FL_FIELD_Y + 16 };
        strcpy(t, file_name);
        if (fl_save)
            strcat(t, "_");
        tw = (WORD)text_width(t, UI_FONT_NORMAL);
        fs_text_clip(C, &cl, (WORD)(FL_FIELD_X + 4 + (252 > tw ? (252 - tw) / 2 : 0)), FL_FIELD_Y + 1, t, UI_FONT_NORMAL,
                     UI_TEXT_YELLOW);
    }
}

static void fl_visible(void)
{
    if (fl_cur >= 0 && fl_cur < fl_top)
        fl_top = fl_cur;
    if (fl_cur >= fl_top + FL_ROWS)
        fl_top = fl_cur - FL_ROWS + 1;
    if (fl_top > fl_n - FL_ROWS)
        fl_top = fl_n - FL_ROWS;
    if (fl_top < 0)
        fl_top = 0;
}

static int fl_find(const char *stem)
{
    int i;
    for (i = 0; i < fl_n; i++)
        if (!gf_stricmp(fl_saves[i].stem, stem))
            return i;
    return -1;
}

BOOL menu_select_file(const SaveListEntry *saves, int n, BOOL save, char *name, int size)
{
    Buttons bs = { file_buttons, 4, -1, FALSE, -1 };
    FsInput in;
    int result = -1, last_row = -1;
    ULONG last_up = 0;
    BOOL used;
    surfaces();
    fl_saves = saves;
    fl_n = n;
    fl_save = save;
    file_name[0] = 0;
    if (save && name) {
        strncpy(file_name, name, FL_NAME_MAX);
        file_name[FL_NAME_MAX] = 0;
    }
    fl_cur = save ? fl_find(file_name) : (n ? 0 : -1);
    if (!save && fl_cur >= 0)
        strcpy(file_name, saves[fl_cur].stem);
    fl_top = 0;
    fl_visible();
    current = fl_cur;
    fs_set_phase(MS_PHASE_FILES);
    fl_draw(&bs);
    fs_flush_input();
    while (result < 0) {
        BOOL redraw = FALSE;
        int old = fl_cur;
        fs_frame();
        buttons_update(&bs);
        while (result < 0 && fs_pop(&in)) {
            int k = buttons_input(&bs, &in, &used);
            if (key_code(&in, FS_K_RETURN) || key_code(&in, FS_K_ENTER))
                k = 0;
            else if (key_code(&in, FS_K_ESC))
                k = 1;
            else if (key_code(&in, FS_K_UP) && fl_cur > 0)
                fl_cur--;
            else if (key_code(&in, FS_K_DOWN) && fl_cur < fl_n - 1)
                fl_cur++;
            else if (save && key_code(&in, FS_K_BACKSPACE) && file_name[0])
                file_name[strlen(file_name) - 1] = 0, fl_cur = -1, redraw = TRUE;
            else if (save && in.kind == FS_IN_KEY) {
                int ch = fs_key_char(in.code, in.qual);
                ULONG l = strlen(file_name);
                /* what a file name may hold, as fheroes2's base names */
                if (((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' ||
                     ch == '-' || ch == '!' || ch == ' ') && l < FL_NAME_MAX) {
                    file_name[l] = (char)ch;
                    file_name[l + 1] = 0;
                    if (text_width(file_name, UI_FONT_NORMAL) > 240)
                        file_name[l] = 0;
                    fl_cur = fl_find(file_name);
                    redraw = TRUE;
                }
            }
            if (k == 0) {
                if (!file_name[0])
                    continue;
                if (save && fl_find(file_name) >= 0 &&
                    menu_message(NULL, "Are you sure you want to overwrite the save with this name?", DLG_YES_NO) != DLG_BUTTON_YES)
                    continue;
                if (!save && fl_cur < 0)
                    continue;
                result = 1;
            } else if (k == 1)
                result = 0;
            else if (k == 2 && fl_top > 0)
                fl_top--, redraw = TRUE;
            else if (k == 3 && fl_top < fl_n - FL_ROWS)
                fl_top++, redraw = TRUE;
            else if (!used && in.kind == FS_IN_UP && in_box(in.x, in.y, FL_LIST_X, FL_LIST_Y, 265, FL_ROWS * FL_ROW_H)) {
                int row = (in.y - FL_LIST_Y) / FL_ROW_H;
                if (fl_top + row < fl_n) {
                    fl_cur = fl_top + row;
                    old = -2; /* the name follows the click */
                    if (row == last_row && fs_frames() - last_up < DOUBLE_CLICK && !save)
                        result = 1;
                    last_row = row;
                    last_up = fs_frames();
                }
            } else if (in.kind == FS_IN_RIGHT && in_box(in.x, in.y, FL_LIST_X, FL_LIST_Y, 265, FL_ROWS * FL_ROW_H)) {
                int row = (in.y - FL_LIST_Y) / FL_ROW_H;
                if (fl_top + row < fl_n) {
                    static char body[64];
                    const SaveListEntry *e = &fl_saves[fl_top + row];
                    strcpy(body, "Map: ");
                    strcat(body, e->map);
                    strcat(body, "\nDay: ");
                    num(body + strlen(body), e->day);
                    tip(e->stem, body);
                }
            }
            if (fl_cur != old && fl_cur >= 0) {
                strcpy(file_name, fl_saves[fl_cur].stem);
                fl_visible();
                redraw = TRUE;
            }
            old = fl_cur;
        }
        if (redraw) {
            current = fl_cur;
            fl_draw(&bs);
        }
    }
    if (result == 1 && name) {
        strncpy(name, file_name, (ULONG)size - 1);
        name[size - 1] = 0;
    }
    return result == 1;
}

/* ---------------------------------------------------------------- File Options */

#define FO_X 151 /* (640 - 337) / 2 */
#define FO_Y 114 /* (480 - 252) / 2 */

static const Button fo_buttons[5] = {
    { "CPANEL", 0, 1, FO_X + 62, FO_Y + 31 },   /* New Game */
    { "CPANEL", 2, 3, FO_X + 195, FO_Y + 31 },  /* Load Game */
    { "CPANEL", 4, 5, FO_X + 62, FO_Y + 107 },  /* Save Game */
    { "CPANEL", 6, 7, FO_X + 195, FO_Y + 107 }, /* Quit */
    { "CPANEL", 8, 9, FO_X + 128, FO_Y + 184 }, /* Cancel */
};

int menu_file_options(void)
{
    Buttons bs = { fo_buttons, 5, -1, FALSE, -1 };
    FsInput in;
    int result = -1;
    BOOL used;
    surfaces();
    fs_set_phase(MS_PHASE_FILE_OPTIONS);
    restore_all();
    put("CPANBKG", 0, FO_X, FO_Y, FALSE);
    buttons_draw(&bs);
    fs_flush_input();
    while (result < 0) {
        fs_frame();
        buttons_update(&bs);
        while (result < 0 && fs_pop(&in)) {
            int k = buttons_input(&bs, &in, &used);
            if (key_is(&in, 'n'))
                k = FO_NEW_GAME;
            else if (key_is(&in, 'l'))
                k = FO_LOAD_GAME;
            else if (key_is(&in, 's'))
                k = FO_SAVE_GAME;
            else if (key_is(&in, 'q'))
                k = FO_QUIT;
            else if (key_code(&in, FS_K_ESC))
                k = FO_CANCEL;
            if (in.kind == FS_IN_RIGHT) {
                static const char *const t[5][2] = {
                    { "New Game", "Start a single or multi-player game." },
                    { "Load Game", "Load a previously saved game." },
                    { "Save Game", "Save the current game." },
                    { "Quit", "Quit out of Heroes of Might and Magic II." },
                    { "Cancel", "Exit this menu without doing anything." },
                };
                int i;
                for (i = 0; i < 5; i++)
                    if (button_hit(&fo_buttons[i], in.x, in.y))
                        tip(t[i][0], t[i][1]);
            }
            if (k >= 0)
                result = k;
        }
    }
    return result;
}

/* ---------------------------------------------------------------- positions for test scripts */

static BOOL centre_of(const Button *b, WORD *x, WORD *y)
{
    const SpriteRec *r = fs_sprite(b->bank, b->released);
    if (!r)
        return FALSE;
    *x = (WORD)(b->x + r->w / 2);
    *y = (WORD)(b->y + r->h / 2);
    return TRUE;
}

BOOL menu_pos(int what, int arg, WORD *x, WORD *y)
{
    int i;
    switch (what) {
    case MP_MAIN_BUTTON: {
        const SpriteRec *r = arg >= 0 && arg < 5 ? fs_sprite("BTNSHNGL", shingle_frame[arg]) : NULL;
        if (!r)
            return FALSE;
        *x = (WORD)(r->ox + r->w / 2);
        *y = (WORD)(r->oy + r->h / 2);
        return TRUE;
    }
    case MP_TYPE_BUTTON: return arg >= 0 && arg < menu_nbuttons && centre_of(&menu_buttons[arg], x, y);
    case MP_MAIN_SETTINGS:
        *x = DOOR_X + DOOR_W / 2, *y = DOOR_Y + DOOR_H / 2;
        return TRUE;
    case MP_SETUP_SELECT: return centre_of(&setup_buttons[0], x, y);
    case MP_SETUP_OK: return centre_of(&setup_buttons[1], x, y);
    case MP_SETUP_CANCEL: return centre_of(&setup_buttons[2], x, y);
    case MP_SETUP_DIFFICULTY:
        if (arg < 0 || arg > 4)
            return FALSE;
        *x = (WORD)(diff_x[arg] + 32), *y = SET_DIFF_Y + 32;
        return TRUE;
    case MP_SETUP_OPPONENT:
    case MP_SETUP_CLASS:
        for (i = 0; i < set_nplayers; i++)
            if (set_players[i] == arg) {
                *x = (WORD)(SET_INFO_X + step4player(i, 62, set_nplayers) + 31);
                *y = (WORD)((what == MP_SETUP_OPPONENT ? SET_OPP_Y : SET_CLASS_Y) + 22);
                return TRUE;
            }
        return FALSE;
    case MP_LIST_OK: return centre_of(&list_buttons[5], x, y);
    case MP_LIST_ROW:
        *x = SL_X + 184, *y = (WORD)(SL_LIST_Y + arg * SL_ROW_H + SL_ROW_H / 2);
        return arg >= 0 && arg < SL_ROWS;
    case MP_FILE_OK: return centre_of(&file_buttons[0], x, y);
    case MP_FILE_CANCEL: return centre_of(&file_buttons[1], x, y);
    case MP_FILE_ROW:
        *x = FL_LIST_X + 60, *y = (WORD)(FL_LIST_Y + arg * FL_ROW_H + FL_ROW_H / 2);
        return arg >= 0 && arg < FL_ROWS;
    case MP_FO_BUTTON: return arg >= 0 && arg < 5 && centre_of(&fo_buttons[arg], x, y);
    }
    return FALSE;
}

int menu_current(void) { return current; }
const char *menu_file_name(void) { return file_name; }
