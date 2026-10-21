/* The kingdom overview (see kingdomscreen.h). Coordinates are fheroes2's for the 640x480
 * window (kingdom_overview.cpp: the lists at (0, 0) of OVERBACK, rows 86 lines apart). */
#include "kingdomscreen.h"

#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

#include "../common/layout.h"
#include "../game/action.h"
#include "../game/castle.h"
#include "../game/herodata.h"
#include "../game/kingdom.h"
#include "../game/monster.h"
#include "../game/townrules.h"
#include "text.h"

#define ROWS 4
#define ROW_X 30
#define ROW_Y 17
#define ROW_STEP 86      /* OVERVIEW 8's height + 4 */
#define SCROLL_X 626     /* scrollbarOffset */
#define BTN_X 540

static FsSurf *C;
static const World *W;
static int colour;
static int list[72], nlist;    /* heroes or castles shown */
static BOOL castles_view;      /* KINGDOM_OVERVIEW_CASTLE_SELECTION */
static int top_hero, top_castle;
static UBYTE col_army, col_garrison, col_border; /* palette entries nearest fheroes2's colours */

void kingdom_overview_reset(void)
{
    castles_view = FALSE;
    top_hero = top_castle = 0;
}

/* fheroes2::GetColorId: the nearest palette colour. */
static UBYTE nearest(int r, int g, int b)
{
    ULONG best = 0xFFFFFFFFUL;
    int i, k = 0;
    for (i = 0; i < 256; i++) {
        int dr = pal[i * 3] - r, dg = pal[i * 3 + 1] - g, db = pal[i * 3 + 2] - b;
        ULONG d = (ULONG)(dr * dr + dg * dg + db * db);
        if (d < best)
            best = d, k = i;
    }
    return (UBYTE)k;
}

static void put(const char *bank, unsigned index, WORD x, WORD y)
{
    const SpriteRec *r = fs_sprite(bank, index);
    if (r)
        fs_put(C, r, x, y, FALSE);
}

/* An asset bank's sprite (BANK_* or a map ICN type); NULL if none. */
static const SpriteRec *asset(unsigned bank, unsigned index)
{
    LONG id = sprite_id(bank, index);
    return id >= 0 ? &sprites[id] : NULL;
}

static void put_asset(unsigned bank, unsigned index, WORD x, WORD y)
{
    const SpriteRec *r = asset(bank, index);
    if (r)
        fs_put(C, r, x, y, FALSE);
}

static void text(WORD x, WORD y, const char *s, int colour_)
{
    fs_text(C, x, y, s, UI_FONT_SMALL, colour_);
}

static void text_centre(WORD cx, WORD y, const char *s, int colour_)
{
    text((WORD)(cx - (WORD)text_width(s, UI_FONT_SMALL) / 2), y, s, colour_);
}

static void text_right(WORD rx, WORD y, const char *s, int colour_)
{
    text((WORD)(rx - (WORD)text_width(s, UI_FONT_SMALL)), y, s, colour_);
}

/* fheroes2::DrawBorder: a one pixel frame. */
static void border(WORD x, WORD y, WORD w, WORD h, UBYTE c)
{
    fs_fill(C, x, y, w, 1, c);
    fs_fill(C, x, (WORD)(y + h - 1), w, 1, c);
    fs_fill(C, x, y, 1, h, c);
    fs_fill(C, (WORD)(x + w - 1), y, 1, h, c);
}

/* Heroes::PortraitRedraw(PORT_SMALL): the bars' background, the movement bar, the portrait,
 * the spell points bar (as panellist.c draws the panel's). */
static void hero_icon(const Hero *h, WORD x, WORD y)
{
    UWORD mob = (UWORD)((h->move_points + 50) / 100), mana = h->st.spell_points ? (UWORD)(h->st.spell_points / 5 + 1) : 0;
    const SpriteRec *port = asset(BANK_MINIPORT, PORTRAIT_INDEX(h->portrait)), *r;
    WORD pw = port ? (WORD)port->w : 30;
    if (mob > 25)
        mob = 25;
    if (mana > 25)
        mana = 25;
    put_asset(BANK_PORTXTRA, 0, x, y);
    if (mob && (r = asset(BANK_MOBILITY, mob)))
        fs_put(C, r, x, (WORD)(y + r->oy), FALSE);
    if (port)
        fs_put(C, port, (WORD)(x + 8), y, FALSE);
    if (mana && (r = asset(BANK_MANA, mana)))
        fs_put(C, r, (WORD)(x + 8 + pw + 2), (WORD)(y + r->oy), FALSE);
}

/* ArmyBar with mini sprites: five slots (w x h, one pixel overlapping), the creature at the
 * bottom of its slot, the count bottom right. */
static void army_bar(const Army *a, WORD x, WORD y, WORD w, WORD h, UBYTE fill)
{
    int k;
    for (k = 0; k < ARMY_SLOTS; k++) {
        WORD sx = (WORD)(x + k * (w - 1));
        const Troop *t = &a->t[k];
        fs_fill(C, sx, y, w, h, fill);
        border(sx, y, w, h, col_border);
        if (troop_is_valid(t)) {
            const SpriteRec *m = asset(ICN_MONS32, monster_mons32_index(t->monster));
            char n[12];
            if (m) /* SIMPLIFIED: fheroes2 crops a creature larger than the slot */
                fs_put(C, m, (WORD)(sx + (w - (WORD)m->w) / 2), (WORD)(y + h - (WORD)m->h - 1), FALSE);
            snprintf(n, sizeof n, "%lu", (unsigned long)t->count);
            text_right((WORD)(sx + w - 3), (WORD)(y + h - 10), n, UI_TEXT_WHITE);
        }
    }
}

static void num(char *s, long v)
{
    sprintf(s, "%ld", v);
}

/* StatsHeroesList::RedrawItem */
static void hero_row(const Hero *h, WORD x, WORD y)
{
    const HeroStats *st = &h->st;
    int vals[4], k, n;
    char s[16];
    put("OVERVIEW", 10, x, y);
    hero_icon(h, (WORD)(x + 5), (WORD)(y + 4));
    vals[0] = herostats_attack(st), vals[1] = herostats_defense(st), vals[2] = herostats_power(st), vals[3] = herostats_knowledge(st);
    for (k = 0; k < 4; k++) {
        num(s, vals[k]);
        text_right((WORD)(x + 90 + k * 35), (WORD)(y + 22), s, UI_TEXT_WHITE);
    }
    /* secondary skills: 4 x 2 of 34 x 34, one pixel overlapping, 8 lines apart */
    for (k = 0, n = 0; k < HERO_SEC_SKILLS; k++) {
        WORD sx = (WORD)(x + 206 + (k % 4) * 33), sy = (WORD)(y + 3 + (k / 4) * 42);
        put("OVERVIEW", 12, sx, sy);
    }
    for (k = 0; k < HERO_SEC_SKILLS; k++) {
        unsigned sk = st->sec_skill[k], lv = st->sec_level[k];
        WORD sx, sy;
        const SpriteRec *r;
        if (sk == SK_NONE || lv == SKL_NONE || !(r = fs_sprite("MINISS", sk - 1)))
            continue;
        sx = (WORD)(x + 206 + (n % 4) * 33), sy = (WORD)(y + 3 + (n / 4) * 42);
        fs_put(C, r, (WORD)(sx + (34 - (WORD)r->w) / 2), (WORD)(sy + (34 - (WORD)r->h) / 2), FALSE);
        num(s, (long)lv);
        text_right((WORD)(sx + 34 - 3), (WORD)(sy + 34 - 10), s, UI_TEXT_WHITE);
        n++;
    }
    /* artifacts: 7 x 2, one pixel apart (the bag; the Magic Book is not shown) */
    for (k = 0; k < 14; k++)
        put("OVERVIEW", 12, (WORD)(x + 348 + (k % 7) * 35), (WORD)(y + 3 + (k / 7) * 42));
    for (k = 0, n = 0; k < HERO_ARTIFACTS && n < 14; k++) {
        unsigned a = st->artifacts[k];
        const SpriteRec *r;
        WORD sx, sy;
        if (a == ART_UNKNOWN || a == ART_MAGIC_BOOK || !(r = fs_sprite("ARTFX", a - 1)))
            continue;
        sx = (WORD)(x + 348 + (n % 7) * 35), sy = (WORD)(y + 3 + (n / 7) * 42);
        fs_put(C, r, (WORD)(sx + (34 - (WORD)r->w) / 2), (WORD)(sy + (34 - (WORD)r->h) / 2), FALSE);
        n++;
    }
    army_bar(&st->army, (WORD)(x - 1), (WORD)(y + 30), 41, 53, col_army);
}

/* getCastleIcnIndex: LOCATORS 9 + race for a castle, 15 + race for a town. */
static unsigned castle_icon(const Castle *c)
{
    return (unsigned)((c->race < 6 ? c->race : 0) + (castle_is_castle(c) ? 9 : 15));
}

/* StatsCastlesList::RedrawItem */
static void castle_row(int ci, WORD x, WORD y)
{
    const Castle *c = &W->castles[ci];
    int g = castle_guest_hero(W, ci), lv;
    char s[24];
    put("OVERVIEW", 11, x, y);
    put_asset(BANK_LOCATORS, castle_icon(c), (WORD)(x + 17), (WORD)(y + 19));
    if (g >= 0) {
        const HeroStats *st = &W->heroes[g].st;
        hero_icon(&W->heroes[g], (WORD)(x + 82), (WORD)(y + 19));
        sprintf(s, "%d-%d-%d-%d", herostats_attack(st), herostats_defense(st), herostats_power(st), herostats_knowledge(st));
        text_centre((WORD)(x + 104), (WORD)(y + 45), s, UI_TEXT_WHITE);
    }
    /* TODO: the captain's portrait and skills (no captains on the adventure map yet) */
    text_centre((WORD)(x + 72), (WORD)(y + 63), c->name, UI_TEXT_WHITE);
    army_bar(&c->army, (WORD)(x + 146), (WORD)(g >= 0 ? y : y + 20), 41, 41, col_garrison);
    if (g >= 0)
        army_bar(&W->heroes[g].st.army, (WORD)(x + 146), (WORD)(y + 41), 41, 41, col_garrison);
    /* DwellingsBar: 6 of 39 x 52, two pixels apart */
    for (lv = 0; lv < CASTLE_DWELLINGS; lv++) {
        WORD dx = (WORD)(x + 349 + lv * 41), dy = (WORD)(y + 15);
        uint32_t dw = castle_actual_dwelling(c, DWELLING_MONSTER1 << lv);
        unsigned mon = dwelling_monster(c->race, dw);
        const SpriteRec *m = mon ? asset(ICN_MONS32, monster_mons32_index(mon)) : NULL;
        border(dx, dy, 39, 52, col_border);
        if (m)
            fs_put(C, m, (WORD)(dx + (39 - (WORD)m->w) / 2), (WORD)(dy + 52 - 3 - (WORD)m->h), FALSE);
        if (!(c->buildings & dw)) {
            text_right((WORD)(dx + 39 - 3), (WORD)(dy + 4), "x", UI_TEXT_GREY); /* SIMPLIFIED: CSLMARKER */
            continue;
        }
        num(s, (long)c->dwelling[lv]);
        text_right((WORD)(dx + 39 - 3), (WORD)(dy + 52 - 10), s, UI_TEXT_WHITE);
        {
            unsigned grown = monster_info(mon)->growth;
            if (c->buildings & BUILD_WELL)
                grown += 2; /* Castle::GetGrownWell */
            if ((c->buildings & BUILD_WEL2) && lv == 0)
                grown += 8; /* GetGrownWel2 */
            sprintf(s, "+%u", grown);
            text_right((WORD)(dx + 39 - 3), (WORD)(dy + 4), s, UI_TEXT_YELLOW);
        }
    }
}

static void fill_list(void)
{
    int k;
    nlist = 0;
    if (castles_view) {
        for (k = 0; k < W->ncastles; k++)
            if (W->castles[k].color == colour)
                list[nlist++] = k;
    } else
        for (k = 0; k < W->nheroes && nlist < 72; k++)
            if (!W->heroes[k].gone && W->heroes[k].color == colour)
                list[nlist++] = k;
}

static int *top(void)
{
    return castles_view ? &top_castle : &top_hero;
}

/* The list: header, rows, scroll bar (RedrawBackground + Redraw). */
static void draw_list(void)
{
    const SpriteRec *sb = fs_sprite("OVERVIEW", 13), *sl = fs_sprite("SCROLL", 4);
    int i, *t = top();
    WORD sb_h = sb ? (WORD)sb->h : 322;
    if (*t > nlist - ROWS)
        *t = nlist - ROWS;
    if (*t < 0)
        *t = 0;
    if (sb)
        fs_put(C, sb, SCROLL_X + 1, ROW_Y, FALSE);
    put("OVERVIEW", castles_view ? 7 : 6, ROW_X, 0);
    if (castles_view) {
        text_centre(105, 3, "Town/Castle", UI_TEXT_WHITE);
        text_centre(275, 3, "Garrison", UI_TEXT_WHITE);
        text_centre(500, 3, "Available", UI_TEXT_WHITE);
    } else {
        text_centre(130, 3, "Hero/Stats", UI_TEXT_WHITE);
        text_centre(300, 3, "Skills", UI_TEXT_WHITE);
        text_centre(500, 3, "Artifacts", UI_TEXT_WHITE);
    }
    for (i = 0; i < ROWS; i++) {
        WORD y = (WORD)(ROW_Y + i * ROW_STEP);
        put("OVERVIEW", 8, ROW_X, y);
        if (*t + i < nlist) {
            if (castles_view)
                castle_row(list[*t + i], ROW_X, y);
            else
                hero_row(&W->heroes[list[*t + i]], ROW_X, y);
        }
    }
    put("SCROLL", 0, SCROLL_X, 0);
    put("SCROLL", 2, SCROLL_X, (WORD)(20 + sb_h));
    if (sl) {
        WORD room = (WORD)(sb_h - 2 - (WORD)sl->h), y = ROW_Y + 1;
        if (nlist > ROWS)
            y = (WORD)(y + (LONG)room * *t / (nlist - ROWS));
        fs_put(C, sl, SCROLL_X + 3, y, FALSE);
    }
}

/* RedrawIncomeInfo + RedrawFundsInfo */
static void draw_info(void)
{
    static const WORD income_x[RS_COUNT] = { 54, 146, 228, 294, 360, 428, 494 };
    static const WORD funds_x[RS_COUNT] = { 56, 146, 226, 294, 362, 428, 496 };
    const Kingdom *k = &W->kingdoms[colour];
    uint8_t mines[RS_COUNT];
    int32_t income[RS_COUNT];
    char s[40];
    int r;
    action_mines_owned(W, (uint8_t)colour, mines);
    world_kingdom_income(W, (uint8_t)colour, income);
    for (r = 0; r < RS_COUNT; r++) {
        /* the mines, and what artifacts and skills add (none here yet: TODO with them) */
        sprintf(s, "%u", mines[r]);
        text_centre(income_x[r], 410, s, UI_TEXT_WHITE);
        sprintf(s, "%ld", (long)k->res[r]);
        text_centre(funds_x[r], 450, s, UI_TEXT_WHITE);
    }
    sprintf(s, "Gold Per Day: %ld", (long)income[RS_GOLD]);
    text(180, 464, s, UI_TEXT_WHITE);
    sprintf(s, "Day: %u", date_day_of_week(W->day));
    text(360, 464, s, UI_TEXT_WHITE);
    sprintf(s, "%u", action_lighthouses_owned(W, (uint8_t)colour));
    text(105, 464, s, UI_TEXT_WHITE);
    {
        const SpriteRec *lh = fs_sprite("OVERVIEW", 14);
        if (lh)
            fs_put(C, lh, (WORD)(100 - (WORD)lh->w), 459, FALSE);
    }
}

static const WORD btn_y[3] = { 361, 406, 454 };

static void draw_button(int b, BOOL pressed)
{
    put("OVERVIEW", (unsigned)(b * 2 + (pressed ? 1 : 0)), BTN_X, btn_y[b]);
    fs_mark(BTN_X, btn_y[b], 99, 42);
}

static void draw_buttons(int down)
{
    draw_button(0, !castles_view || down == 0);
    draw_button(1, castles_view || down == 1);
    draw_button(2, down == 2);
}

/* Everything again (a list switched or scrolled): the picture is redrawn whole. */
static void redraw(void)
{
    fs_fill(C, 0, 0, FS_W, FS_H, 0);
    put("OVERBACK", 0, 0, 0);
    draw_list();
    draw_info();
    draw_buttons(-1);
    fs_mark_all();
}

static BOOL in_box(WORD x, WORD y, WORD bx, WORD by, WORD bw, WORD bh)
{
    return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

/* 0..2 the buttons, 3 / 4 scroll up / down, -1 none */
static int button_at(WORD x, WORD y)
{
    const SpriteRec *sb = fs_sprite("OVERVIEW", 13);
    WORD sb_h = sb ? (WORD)sb->h : 322;
    int b;
    for (b = 0; b < 3; b++)
        if (in_box(x, y, BTN_X, btn_y[b], 99, b == 2 ? 25 : 42))
            return b;
    if (in_box(x, y, SCROLL_X, 0, 14, 14))
        return 3;
    if (in_box(x, y, SCROLL_X, (WORD)(20 + sb_h), 14, 14))
        return 4;
    return -1;
}

BOOL kingdom_overview_pos(int what, WORD *x, WORD *y)
{
    const SpriteRec *sb = fs_sprite("OVERVIEW", 13);
    WORD sb_h = sb ? (WORD)sb->h : 322;
    if (what >= 0 && what < 3)
        *x = BTN_X + 49, *y = (WORD)(btn_y[what] + 12);
    else if (what == 3 || what == 4)
        *x = SCROLL_X + 7, *y = (WORD)(what == 3 ? 7 : 27 + sb_h);
    else if (what >= 5 && what < 5 + ROWS)
        *x = (WORD)(ROW_X + (castles_view ? 17 : 5) + 23), *y = (WORD)(ROW_Y + (what - 5) * ROW_STEP + (castles_view ? 19 : 4) + 11);
    else
        return FALSE;
    return TRUE;
}

/* The row and icon under (x, y): KO_OPEN_CASTLE / KO_OPEN_HERO with the index, else KO_CLOSED. */
static KoResult icon_at(WORD x, WORD y)
{
    KoResult r = { KO_CLOSED, -1 };
    int i, *t = top();
    for (i = 0; i < ROWS && *t + i < nlist; i++) {
        WORD ry = (WORD)(ROW_Y + i * ROW_STEP);
        if (castles_view) {
            int ci = list[*t + i], g;
            if (in_box(x, y, ROW_X + 17, (WORD)(ry + 19), 46, 22))
                r.what = KO_OPEN_CASTLE, r.arg = ci;
            else if (in_box(x, y, ROW_X + 82, (WORD)(ry + 19), 46, 22) && (g = castle_guest_hero(W, ci)) >= 0)
                r.what = KO_OPEN_HERO, r.arg = g;
        } else if (in_box(x, y, ROW_X + 5, (WORD)(ry + 4), 46, 22))
            r.what = KO_OPEN_HERO, r.arg = list[*t + i];
    }
    return r;
}

static void tip(const char *title, const char *body)
{
    static DlgSpec s;
    memset(&s, 0, sizeof s);
    s.title = title;
    s.body = body;
    s.buttons = DLG_NO_BUTTONS;
    fs_dialog(&s, KO_PHASE);
}

KoResult kingdom_overview(const World *w, int c)
{
    KoResult res = { KO_CLOSED, -1 };
    FsInput in;
    int down = -1;
    BOOL done = FALSE;
    W = w;
    colour = c;
    C = fs_comp();
    col_army = nearest(72, 28, 0);
    col_garrison = nearest(40, 12, 0);
    col_border = nearest(0xD0, 0xC0, 0x48);
    fs_set_phase(KO_PHASE);
    fill_list();
    redraw();
    fs_flush_input();
    while (!done) {
        fs_frame();
        while (!done && fs_pop(&in)) {
            int b = button_at(in.x, in.y);
            if (in.kind == FS_IN_DOWN) {
                down = b;
                if (b >= 0 && b < 3)
                    draw_buttons(down);
            } else if (in.kind == FS_IN_UP) {
                int was = down;
                down = -1;
                draw_buttons(-1);
                if (b != was || b < 0) {
                    if (b < 0) {
                        KoResult r = icon_at(in.x, in.y);
                        if (r.what != KO_CLOSED) /* Game::OpenCastleDialog / OpenHeroesDialog */
                            res = r, done = TRUE;
                    }
                    continue;
                }
                if (b == 2)
                    done = TRUE;
                else if (b == 0 || b == 1) {
                    if (castles_view != (b == 1)) {
                        castles_view = b == 1;
                        fill_list();
                        redraw();
                    }
                } else {
                    *top() += b == 3 ? -1 : 1;
                    redraw();
                }
            } else if (in.kind == FS_IN_RIGHT) {
                if (b == 0)
                    tip("Heroes", "View Heroes.");
                else if (b == 1)
                    tip("Towns/Castles", "View Towns and Castles.");
                else if (b == 2)
                    tip("Exit", "Exit this menu.");
            } else if (in.kind == FS_IN_KEY) {
                UWORD k = in.code & 0x7F;
                if (k == FS_K_ESC || k == FS_K_RETURN || k == FS_K_ENTER)
                    done = TRUE;
                else if (k == FS_K_UP || k == FS_K_DOWN) {
                    *top() += k == FS_K_UP ? -1 : 1;
                    redraw();
                }
            }
        }
    }
    fs_set_phase(0);
    return res;
}
