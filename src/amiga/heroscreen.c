/* The hero screen and the heroes' meeting (see heroscreen.h). Ported from fheroes2
 * (GPL-2.0-or-later); the coordinates are fheroes2's for the original art on a 640x480 screen
 * (its dialogs' top left at 0, 0). Everything is drawn by the CPU into the fscreen composite:
 * the background art (HEROBKG + HEROEXTG, SWAPWIN) stays in fs_back(), each part of the screen
 * is restored from it and drawn again when it changes, and only those rectangles go to chip
 * RAM. Windows over the screen (the monster info, the spell book) keep what they cover and put
 * it back; the dialog.h dialogs are fs_dialog's. */
#include "heroscreen.h"

#include <devices/inputevent.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "../conv/battledef.h"
#include "../game/advspell.h"
#include "../game/battle.h"
#include "../game/heroinfo.h"
#include "../game/mageguild.h"
#include "../game/monster.h"
#include "audio.h"
#include "text.h"

#define SMALL_LINE 11 /* the small font's line height */
#define NORMAL_LINE 17

static HeroScreenCtx *ctx;
static World *W;
static FsSurf *C, *B;
static UBYTE remap[256];  /* original palette index -> ours (remap.bin) */
static char status[100];  /* what the status bar shows */
static ULONG fast_low;

/* ---------------------------------------------------------------- helpers */

static void note_fast(void)
{
    ULONG a = AvailMem(MEMF_FAST);
    if (a < fast_low)
        fast_low = a;
}

static BOOL in_box(WORD x, WORD y, WORD bx, WORD by, WORD bw, WORD bh)
{
    return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

static void num(char *s, LONG v)
{
    char t[12];
    int n = 0;
    ULONG u = v < 0 ? (ULONG)-v : (ULONG)v;
    if (v < 0)
        *s++ = '-';
    do
        t[n++] = (char)('0' + u % 10);
    while ((u /= 10) && n < 11);
    while (n)
        *s++ = t[--n];
    *s = 0;
}

/* d = s with each %{key} as in vals (key0, val0, key1, val1, ..., NULL) */
static void subst(char *d, int n, const char *s, const char *k0, const char *v0, const char *k1, const char *v1)
{
    int o = 0;
    while (*s && o < n - 1) {
        const char *v = NULL;
        size_t kl = 0;
        if (k0 && !strncmp(s, k0, kl = strlen(k0)))
            v = v0;
        else if (k1 && !strncmp(s, k1, kl = strlen(k1)))
            v = v1;
        if (v) {
            while (*v && o < n - 1)
                d[o++] = *v++;
            s += kl;
        } else
            d[o++] = *s++;
    }
    d[o] = 0;
}

static void lower_into(char *d, const char *s, int n)
{
    int i;
    for (i = 0; s[i] && i < n - 1; i++)
        d[i] = (char)(s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i]);
    d[i] = 0;
}

/* Sprite (bank, index) with its top left at (x, y), marked. */
static void put(const char *bank, unsigned index, WORD x, WORD y)
{
    const SpriteRec *r = fs_sprite(bank, index);
    if (!r)
        return;
    fs_put(C, r, x, y, FALSE);
    fs_mark(x, y, (WORD)r->w, (WORD)r->h);
}

static WORD spr_w(const char *bank, unsigned index)
{
    const SpriteRec *r = fs_sprite(bank, index);
    return r ? (WORD)r->w : 0;
}

static WORD spr_h(const char *bank, unsigned index)
{
    const SpriteRec *r = fs_sprite(bank, index);
    return r ? (WORD)r->h : 0;
}

static void restore(WORD x, WORD y, WORD w, WORD h)
{
    fs_copy(C, B, x, y, w, h);
    fs_mark(x, y, w, h);
}

static void text_c(WORD x, WORD w, WORD y, const char *t, int font, int colour)
{
    fs_text_centre(C, x, w, y, t, font, colour);
}

/* text in the box (x, y, w, h) only */
static void text_clip(WORD x, WORD y, const FsRect *c, const char *t, int font, int colour)
{
    fs_text_clip(C, c, x, y, t, font, colour);
}

/* A one-pixel frame of colour (an original palette index). */
static void frame_rect(const FsSurf *s, WORD x, WORD y, WORD w, WORD h, UBYTE orig)
{
    UBYTE c = remap[orig];
    fs_fill(s, x, y, w, 1, c);
    fs_fill(s, x, (WORD)(y + h - 1), w, 1, c);
    fs_fill(s, x, y, 1, h, c);
    fs_fill(s, (WORD)(x + w - 1), y, 1, h, c);
}

static const char *port_bank(unsigned id)
{
    static char n[10];
    unsigned p = PORTRAIT_INDEX(id);
    strcpy(n, "PORT0000");
    n[6] = (char)('0' + p / 10 % 10);
    n[7] = (char)('0' + p % 10);
    return n;
}

static const char *monh_bank(unsigned m)
{
    static char n[10];
    strcpy(n, "MONH0000");
    n[6] = (char)('0' + (m - 1) / 10 % 10);
    n[7] = (char)('0' + (m - 1) % 10);
    return n;
}

static int message(const char *title, const char *body, int buttons)
{
    static DlgSpec s;
    memset(&s, 0, sizeof s);
    s.title = title;
    s.body = body;
    s.buttons = buttons;
    return fs_dialog(&s, HS_PHASE_DIALOG);
}

/* A right-click's information (fheroes2 Dialog::ZERO): while the button is held. */
static void tip(const char *title, const char *body)
{
    message(title, body, DLG_NO_BUTTONS);
}

/* Push buttons (menuscreen.c's): a released and a pressed sprite at a place. */
typedef struct {
    const char *bank;
    UWORD released, pressed;
    WORD x, y;
    UBYTE disabled;
} Button;

static BOOL button_hit(const Button *b, WORD x, WORD y)
{
    const SpriteRec *r = fs_sprite(b->bank, b->released);
    return !b->disabled && r && in_box(x, y, b->x, b->y, (WORD)r->w, (WORD)r->h);
}

static void button_draw(const Button *b, BOOL pressed)
{
    put(b->bank, pressed ? b->pressed : b->released, b->x, b->y);
    if (b->disabled) /* fheroes2's disabled buttons: darker */
        fs_darken(C, b->x, b->y, spr_w(b->bank, b->released), spr_h(b->bank, b->released));
}

static int down_button = -1;
static BOOL down_shown;

/* The pressed look follows the mouse while the button is held. */
static void buttons_update(const Button *bs)
{
    BOOL want = down_button >= 0 && fs_lmb() && button_hit(&bs[down_button], fs_mouse_x(), fs_mouse_y());
    if (down_button >= 0 && want != down_shown) {
        down_shown = want;
        button_draw(&bs[down_button], want);
    }
}

/* An input on the buttons: the one clicked (pressed and released on it), -1 if none; *used
 * tells whether a button took the input. */
static int buttons_input(const Button *bs, int n, const FsInput *in, BOOL *used)
{
    int i;
    *used = FALSE;
    if (in->kind == FS_IN_DOWN) {
        for (i = 0; i < n; i++)
            if (button_hit(&bs[i], in->x, in->y)) {
                down_button = i;
                down_shown = TRUE;
                button_draw(&bs[i], TRUE);
                *used = TRUE;
                return -1;
            }
    } else if (in->kind == FS_IN_UP && down_button >= 0) {
        int k = down_button;
        down_button = -1;
        down_shown = FALSE;
        button_draw(&bs[k], FALSE);
        *used = TRUE;
        return button_hit(&bs[k], in->x, in->y) ? k : -1;
    }
    return -1;
}

static BOOL shift(const FsInput *in) { return (in->qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0; }

/* ---------------------------------------------------------------- windows over the screen */

/* A rectangle of the composite kept while a window covers it. */
typedef struct {
    WORD x, y, w, h; /* x, w multiples of 8 */
    UBYTE *mem;
} Under;

static BOOL under_keep(Under *u, WORD x, WORD y, WORD w, WORD h)
{
    WORD row;
    int p;
    if (x < 0) w = (WORD)(w + x), x = 0;
    if (y < 0) h = (WORD)(h + y), y = 0;
    u->x = (WORD)(x & ~7);
    u->w = (WORD)(((x + w + 7) & ~7) - u->x);
    if (u->x + u->w > FS_W)
        u->w = (WORD)(FS_W - u->x);
    u->y = y;
    u->h = y + h > FS_H ? (WORD)(FS_H - y) : h;
    if (!(u->mem = AllocVec((ULONG)u->w / 8 * 8 * u->h, MEMF_ANY)))
        return FALSE;
    note_fast();
#ifdef H2_RTG /* chunky: rows of w bytes */
    for (row = 0, p = 0; row < u->h; row++)
        CopyMem(fs_at(C, u->x, (WORD)(u->y + row)), u->mem + (ULONG)row * u->w, (ULONG)u->w);
    (void)p;
#else
    for (row = 0; row < u->h; row++)
        for (p = 0; p < 8; p++)
            CopyMem(C->base + (ULONG)(u->y + row) * FS_LINE + p * FS_PROW + u->x / 8, u->mem + ((ULONG)row * 8 + p) * (u->w / 8),
                    (ULONG)u->w / 8);
#endif
    return TRUE;
}

static void under_put(Under *u)
{
    WORD row;
    int p;
    if (!u->mem)
        return;
#ifdef H2_RTG
    for (row = 0, p = 0; row < u->h; row++)
        CopyMem(u->mem + (ULONG)row * u->w, fs_at(C, u->x, (WORD)(u->y + row)), (ULONG)u->w);
    (void)p;
#else
    for (row = 0; row < u->h; row++)
        for (p = 0; p < 8; p++)
            CopyMem(u->mem + ((ULONG)row * 8 + p) * (u->w / 8), C->base + (ULONG)(u->y + row) * FS_LINE + p * FS_PROW + u->x / 8,
                    (ULONG)u->w / 8);
#endif
    fs_mark(u->x, u->y, u->w, u->h);
}

static void under_free(Under *u)
{
    FreeVec(u->mem);
    u->mem = NULL;
}

/* ---------------------------------------------------------------- the monster's battle picture */

/* The static frame of a monster's battle sprites (BSEQ_STATIC of <ICN>.mon, battledef.h),
 * loaded for the monster info window and freed after it. */
static UBYTE *mon_file;
static SpriteRec mon_spr;

static inline UWORD be16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }
static inline ULONG be32(const UBYTE *p) { return ((ULONG)be16(p) << 16) | be16(p + 2); }

static const SpriteRec *mon_static(unsigned monster)
{
    const char *icn = battle_monster_icn(monster);
    char fn[24];
    ULONG len, ob, n, first, k;
    const UBYTE *b, *r;
    file_put(mon_file);
    mon_file = NULL;
    memset(&mon_spr, 0, sizeof mon_spr);
    if (!icn)
        return NULL;
    strcpy(fn, icn);
    strcat(fn, ".mon");
    if (!(mon_file = file_get(ctx->dir, fn, &len)))
        return NULL;
    note_fast();
    if (len < 82 + 4 * BSEQ_COUNT || memcmp(mon_file, "H2MN", 4) || (ob = be32(mon_file + 8)) + 12 > len)
        return NULL;
    /* the frame list: u16 n then n sprite indices after the BSEQ_COUNT {first, length} pairs */
    first = be16(mon_file + 78 + 4 * BSEQ_STATIC);
    if (!be16(mon_file + 80 + 4 * BSEQ_STATIC))
        return NULL;
    k = mon_file[78 + 4 * BSEQ_COUNT + 2 + first];
    b = mon_file + ob;
    if (memcmp(b, "H2OB", 4) || k >= (n = be16(b + 4)))
        return NULL;
    r = b + 8 + k * 24;
    sprite_rec(&mon_spr, r, (UBYTE *)b + 8 + n * 24 + 4);
    return mon_spr.w ? &mon_spr : NULL;
}

static void mon_free(void)
{
    file_put(mon_file);
    mon_file = NULL;
}

/* ---------------------------------------------------------------- Dialog::ArmyInfo */

enum { AI_EXIT, AI_DISMISS, AI_UPGRADE };
#define AI_W 551
#define AI_H 283
#define AI_X ((FS_W - AI_W) / 2)
#define AI_Y ((FS_H - AI_H) / 2)

static const Button ai_buttons[3] = {
    { "VIEWARMY", 3, 4, AI_X + AI_W - 58 - 96 + 18, AI_Y + 221, 0 }, /* EXIT */
    { "VIEWARMY", 1, 2, AI_X + 280, AI_Y + 221, 0 },                 /* DISMISS */
    { "VIEWARMY", 5, 6, AI_X + 280, AI_Y + 192, 0 },                 /* UPGRADE */
};
static BOOL ai_open;

/* DrawMonsterStats: "label : value" rows, the colons at x - 3 */
static void stat_row(WORD x, WORD *y, const char *label, const char *value)
{
    WORD lw = (WORD)text_width(label, UI_FONT_NORMAL), lx = (WORD)(x - 3 - lw);
    if (lx < x - 123)
        lx = (WORD)(x - 123);
    fs_text(C, (WORD)(x - 3), *y, ":", UI_FONT_NORMAL, UI_TEXT_WHITE);
    fs_text(C, lx, *y, label, UI_FONT_NORMAL, UI_TEXT_WHITE);
    fs_text(C, (WORD)(x + 6), *y, value, UI_FONT_NORMAL, UI_TEXT_WHITE);
    *y = (WORD)(*y + 16);
}

/* the troop's attack or defense "4 (7)" with the hero's bonus (ArmyTroop::GetAttackString) */
static void with_bonus(char *s, unsigned base, int bonus)
{
    num(s, (LONG)base);
    if (bonus > 0) {
        strcat(s, " (");
        num(s + strlen(s), (LONG)(base + (unsigned)bonus));
        strcat(s, ")");
    }
}

/* Greedy word wrap of t into lines no wider than w, drawn from (x, y). */
static void wrapped(WORD x, WORD y, WORD w, const char *t, int font, int colour, int max_rows, BOOL bottom)
{
    char lines[8][96];
    int n = 0, k;
    while (*t && n < 8) {
        int len = 0, sp = -1;
        char line[96];
        while (*t == ' ')
            t++;
        while (t[len] && t[len] != '\n' && len < 95) {
            line[len] = t[len];
            line[len + 1] = 0;
            if (t[len] == ' ')
                sp = len;
            if (text_width(line, font) > (UWORD)w) {
                if (sp > 0)
                    len = sp;
                break;
            }
            len++;
        }
        memcpy(lines[n], t, (size_t)len);
        lines[n][len] = 0;
        n++;
        t += len;
        if (*t == '\n')
            t++;
    }
    if (n > max_rows)
        n = max_rows;
    if (bottom) /* the rows end at the last row's place, as fheroes2 lays out up to max rows */
        y = (WORD)(y + (max_rows - n) * SMALL_LINE);
    for (k = 0; k < n; k++)
        fs_text_centre(C, x, w, (WORD)(y + k * (font == UI_FONT_SMALL ? SMALL_LINE : NORMAL_LINE)), lines[k], font, colour);
}

static void ai_draw(const Troop *t, const HeroStats *hero, int morale, int luck, int flags)
{
    const MonsterInfo *mi = monster_info(t->monster);
    const SpriteRec *shadow = fs_sprite("VIEWARMY", 7), *bg = fs_sprite("VIEWARMY", 0), *m;
    char v[48], props[300];
    WORD y = AI_Y + 37 + 2;
    int b;
    if (shadow && bg)
        fs_put(C, shadow, (WORD)(AI_X + shadow->ox - bg->ox), (WORD)(AI_Y + shadow->oy - bg->oy), FALSE);
    if (bg)
        fs_put(C, bg, AI_X, AI_Y, FALSE);
    /* DrawMonsterStats */
    with_bonus(v, mi->attack, hero ? herostats_attack(hero) : 0);
    stat_row(AI_X + 400, &y, "Attack Skill", v);
    with_bonus(v, mi->defense, hero ? herostats_defense(hero) : 0);
    stat_row(AI_X + 400, &y, "Defense Skill", v);
    if (mi->shots) {
        num(v, mi->shots);
        stat_row(AI_X + 400, &y, "Shots", v);
    }
    num(v, mi->dmg_min);
    if (mi->dmg_max != mi->dmg_min) {
        strcat(v, "-");
        num(v + strlen(v), mi->dmg_max);
    }
    stat_row(AI_X + 400, &y, "Damage", v);
    num(v, mi->hp);
    stat_row(AI_X + 400, &y, "Hit Points", v);
    speed_text(mi->speed, v, sizeof v);
    stat_row(AI_X + 400, &y, "Speed", v);
    stat_row(AI_X + 400, &y, "Morale", morale_string(mi->flags & (MF_UNDEAD | MF_ELEMENTAL) ? 0 : morale));
    stat_row(AI_X + 400, &y, "Luck", luck_string(luck));
    /* DrawMonsterInfo: the name, the properties, the count */
    text_c(AI_X + 29, 227, AI_Y + 37 + 2, mi->name, UI_FONT_NORMAL, UI_TEXT_YELLOW);
    monster_properties(t->monster, props, sizeof props);
    wrapped(AI_X + 37, AI_Y + 185, 210, props, UI_FONT_SMALL, UI_TEXT_WHITE, 3, TRUE);
    num(v, t->count);
    text_c(AI_X + 80, 125, (WORD)(AI_Y + 223 + (23 - 13) / 2), v, UI_FONT_NORMAL, UI_TEXT_WHITE);
    /* DrawMonster: the static frame, its feet at the window's (520 / 4 + 16, 175) */
    if ((m = mon_static(t->monster))) {
        FsSurf clip = *C; /* within the window */
        WORD x = (WORD)(AI_X + 520 / 4 + 16 + m->ox - (mi->flags & MF_DOUBLE_HEX_SIZE ? BATTLE_CELL_W / 2 : 0));
        clip.base = C->base + (ULONG)(AI_Y + 4) * FS_LINE;
        clip.h = AI_H - 8;
        fs_put(&clip, m, x, (WORD)(175 - 4 + m->oy), FALSE);
    }
    for (b = 0; b < 3; b++)
        if (flags & (1 << b))
            button_draw(&ai_buttons[b], FALSE);
    fs_mark(AI_X - 24, AI_Y, AI_W + 24, AI_H + 24);
}

/* Dialog::ArmyInfo: the troop of a hero (hero may be NULL), flags 1 << AI_EXIT / AI_DISMISS /
 * AI_UPGRADE for those buttons, 0 for the right-click view (until the button is let go).
 * upgrade: the cost of the upgrade (the button shows when flags has it). Returns AI_*. */
static int army_info(const Troop *t, const HeroStats *hero, int morale, int luck, int flags, const int32_t *upgrade_cost,
                     BOOL can_pay)
{
    Under u;
    FsInput in;
    Button bs[3];
    int result = -1, was = fs_phase(), i;
    BOOL used, buttons = flags != 0 || !fs_rmb(); /* the right-click view goes when the button is let go */
    if (!troop_is_valid(t) || !under_keep(&u, AI_X - 24, AI_Y, AI_W + 24, AI_H + 24))
        return AI_EXIT;
    flags |= buttons ? 1 : 0;
    for (i = 0; i < 3; i++) { /* those not offered are not there */
        bs[i] = ai_buttons[i];
        bs[i].disabled = (UBYTE)!(flags & (1 << i));
    }
    ai_draw(t, hero, morale, luck, flags);
    ai_open = TRUE;
    fs_set_phase(HS_PHASE_ARMYINFO);
    fs_flush_input();
    down_button = -1;
    while (result < 0) {
        fs_frame();
        if (!buttons && !fs_rmb())
            break;
        if (buttons)
            buttons_update(bs);
        while (result < 0 && fs_pop(&in)) {
            int k;
            if (!buttons) {
                if (in.kind == FS_IN_UP || in.kind == FS_IN_RIGHT_UP || in.kind == FS_IN_KEY)
                    result = AI_EXIT;
                continue;
            }
            k = buttons_input(bs, 3, &in, &used);
            if (in.kind == FS_IN_KEY && ((in.code & 0x7F) == FS_K_ESC || (in.code & 0x7F) == FS_K_RETURN))
                k = AI_EXIT;
            if (k == AI_EXIT)
                result = AI_EXIT;
            else if (k == AI_DISMISS) {
                if (message(monster_info(t->monster)->plural, "Are you sure you want to dismiss this army?", DLG_YES_NO) ==
                    DLG_BUTTON_YES)
                    result = AI_DISMISS;
            } else if (k == AI_UPGRADE) {
                static DlgSpec s;
                static char cap[7][12];
                int r;
                memset(&s, 0, sizeof s);
                s.body = can_pay ? "Your troops can be upgraded, but it will cost you dearly. Do you wish to upgrade them?"
                                 : "You can't afford to upgrade your troops!";
                s.buttons = can_pay ? DLG_YES_NO : DLG_OK;
                s.icons_wrap = 1;
                for (r = 0; r < 7; r++)
                    if (upgrade_cost[r] && s.nicons < DLG_MAX_ICONS) {
                        num(cap[r], upgrade_cost[r]);
                        s.icons[s.nicons].bank = BANK_RESOURCE, s.icons[s.nicons].index = (UWORD)r;
                        strcpy(s.icons[s.nicons].caption, cap[r]);
                        s.nicons++;
                    }
                if (fs_dialog(&s, HS_PHASE_DIALOG) == DLG_BUTTON_YES && can_pay)
                    result = AI_UPGRADE;
            } else if (in.kind == FS_IN_RIGHT) {
                if (button_hit(&ai_buttons[0], in.x, in.y))
                    tip("Exit", "Exit this menu.");
                else if ((flags & (1 << AI_DISMISS)) && button_hit(&ai_buttons[1], in.x, in.y))
                    tip("Dismiss", "Dismiss this army.");
                else if ((flags & (1 << AI_UPGRADE)) && button_hit(&ai_buttons[2], in.x, in.y))
                    tip("Upgrade", "Upgrade your troops.");
            }
        }
    }
    ai_open = FALSE;
    under_put(&u);
    under_free(&u);
    mon_free();
    fs_bank_drop("VIEWARMY");
    fs_set_phase(was);
    fs_flush_input();
    return result < 0 ? AI_EXIT : result;
}

/* ---------------------------------------------------------------- Dialog::ArmySplitTroop */

typedef struct {
    const SplitLimits *l;
    unsigned count;
    UBYTE chosen;  /* the "split into" icon chosen, 0xFF none (a count) */
    int pressed;   /* the arrow / max button held, -1 */
    WORD vx, vy;   /* the value box in the canvas */
} SplitState;

static SplitState *split_open;

/* the value selection: "count" with the up / down arrows and MAX (RECRUIT.ICN's) */
static void split_picture(Dialog *d, void *user)
{
    SplitState *st = (SplitState *)user;
    char n[12];
    int k;
    WORD x = (WORD)(d->area_x + 70), y;
    for (k = 0; k < d->nlines && strcmp(d->lines[k], " ") && d->lines[k][0]; k++) /* the first blank line */
        ;
    y = (WORD)(d->body_y + k * NORMAL_LINE + 4);
    st->vx = x, st->vy = y;
    num(n, (LONG)st->count);
    text_draw_box(d->cv.plane, d->cv.bpr, x, (WORD)(y + 3), 60, NORMAL_LINE, n, UI_FONT_NORMAL, UI_TEXT_WHITE, UI_ALIGN_CENTRE);
    canvas_blit(&d->cv, fs_sprite("RECRUIT", (unsigned)(0 + (st->pressed == 0))), (WORD)(x + 62), y);
    canvas_blit(&d->cv, fs_sprite("RECRUIT", (unsigned)(2 + (st->pressed == 1))), (WORD)(x + 62), (WORD)(y + 13));
    canvas_blit(&d->cv, fs_sprite("RECRUIT", (unsigned)(4 + (st->pressed == 2))), (WORD)(x + 85), y);
    /* the border around the chosen "split into" icon (fheroes2 DrawBorder, colour 214) */
    if (st->chosen != 0xFF && d->icon_w[st->chosen]) {
        WORD ix = d->icon_x[st->chosen], iy = d->icon_y[st->chosen], iw = d->icon_w[st->chosen], ih = d->icon_hh[st->chosen];
        UBYTE c = remap[214];
        rect_fill(d->cv.plane, d->cv.bpr, ix, iy, iw, 1, c);
        rect_fill(d->cv.plane, d->cv.bpr, ix, (WORD)(iy + ih - 1), iw, 1, c);
        rect_fill(d->cv.plane, d->cv.bpr, ix, iy, 1, ih, c);
        rect_fill(d->cv.plane, d->cv.bpr, (WORD)(ix + iw - 1), iy, 1, ih, c);
    }
}

static int split_button_at(const Dialog *d, const SplitState *st, WORD sx, WORD sy)
{
    WORD x = (WORD)(sx - d->x), y = (WORD)(sy - d->y);
    if (in_box(x, y, (WORD)(st->vx + 62), st->vy, spr_w("RECRUIT", 0), 12))
        return 0;
    if (in_box(x, y, (WORD)(st->vx + 62), (WORD)(st->vy + 13), spr_w("RECRUIT", 2), 12))
        return 1;
    if (in_box(x, y, (WORD)(st->vx + 85), st->vy, spr_w("RECRUIT", 4), spr_h("RECRUIT", 4)))
        return 2;
    return -1;
}

static int split_input(Dialog *d, const FsInput *in, void *user)
{
    SplitState *st = (SplitState *)user;
    int b = split_button_at(d, st, in->x, in->y);
    if (in->kind == FS_IN_DOWN && b >= 0) {
        st->pressed = b;
        return FS_DLG_REDRAW;
    }
    if (in->kind == FS_IN_UP && st->pressed >= 0) {
        if (b == st->pressed) {
            if (b == 0 && st->count < st->l->max)
                st->count++;
            else if (b == 1 && st->count > st->l->min)
                st->count--;
            else if (b == 2)
                st->count = st->l->max;
            st->chosen = 0xFF;
        }
        st->pressed = -1;
        return FS_DLG_REDRAW;
    }
    if (in->kind == FS_IN_KEY) {
        UWORD k = in->code & 0x7F;
        if (k == FS_K_UP && st->count < st->l->max)
            return st->count++, st->chosen = 0xFF, FS_DLG_REDRAW;
        if (k == FS_K_DOWN && st->count > st->l->min)
            return st->count--, st->chosen = 0xFF, FS_DLG_REDRAW;
    }
    return FS_DLG_PASS;
}

/* Dialog::ArmySplitTroop: TRUE with *slots 2..6 and *fast (the troops spread over the stacks)
 * or a count to move. */
static BOOL split_dialog(const char *name, const SplitLimits *l, unsigned *count, int *slots, int *fast)
{
    static DlgSpec s;
    static SplitState st;
    int r, k;
    memset(&s, 0, sizeof s);
    memset(&st, 0, sizeof st);
    st.l = l;
    st.count = l->count;
    st.pressed = -1;
    st.chosen = l->fast && l->free_slots > 1 ? 0 : 0xFF;
    s.title = name;
    /* the value selection goes over the blank lines */
    s.body = l->free_slots > 1 ? "How many creatures do you wish to move?\n \n \nSelect how many units to separate into:"
                               : "How many creatures do you wish to move?\n \n ";
    s.buttons = DLG_OK_CANCEL;
    if (l->free_slots > 1) {
        s.choice = 1;
        s.chosen = &st.chosen;
        for (k = 0; k < l->free_slots - 1 && k < 5; k++) { /* REQUESTS.ICN 21..: 2, 3, 4, 5, 6 stacks */
            s.icons[k].bank = BANK_REQUESTS;
            s.icons[k].index = s.icons[k].sel_index = (UWORD)(21 + k);
        }
        s.nicons = k;
    }
    split_open = &st;
    r = fs_dialog_ex(&s, HS_PHASE_SPLIT, split_picture, split_input, &st);
    split_open = NULL;
    if (r != DLG_BUTTON_OK)
        return FALSE;
    if (st.chosen != 0xFF) {
        *slots = st.chosen + 2;
        *fast = 1;
    } else {
        *slots = 2;
        *fast = 0;
    }
    *count = st.count;
    return TRUE;
}

/* ---------------------------------------------------------------- army bars (ArmyBar) */

typedef struct {
    Army *army;
    int hero;        /* the hero whose army it is (World index), -1 none */
    WORD x, y, w, h, step;
    BOOL mini;       /* the meeting's 43 x 43 slots with MONS32 */
    BOOL readonly;
} Bar;

static Bar *sel_bar;
static int sel_slot = -1;

static void bar_rect(const Bar *b, int i, WORD *x, WORD *y)
{
    *x = (WORD)(b->x + i * b->step);
    *y = b->y;
}

static int bar_at(const Bar *b, WORD x, WORD y)
{
    int i;
    for (i = 0; i < ARMY_SLOTS; i++) {
        WORD sx, sy;
        bar_rect(b, i, &sx, &sy);
        if (in_box(x, y, sx, sy, b->w, b->h))
            return i;
    }
    return -1;
}

static void bar_slot(const Bar *b, int i)
{
    WORD x, y;
    const Troop *t = &b->army->t[i];
    char n[12];
    bar_rect(b, i, &x, &y);
    if (b->mini) {
        /* MeetingArmyBar: the window's own background, MONS32 standing at the bottom, the count under */
        restore(x, y, b->w, (WORD)(b->h + SMALL_LINE + 2));
        if (troop_is_valid(t)) {
            const SpriteRec *m = fs_sprite("MONS32", monster_mons32_index(t->monster));
            if (m) {
                FsSurf c = *C; /* within the slot */
                WORD ox = (WORD)((b->w - (WORD)m->w) / 2), oy = (WORD)(b->h - (WORD)m->h - 3);
                if (ox < 1)
                    ox = 1;
                if (oy < 1)
                    oy = 1;
                c.base = C->base + (ULONG)y * FS_LINE;
                c.h = (UWORD)b->h;
                fs_put(&c, m, (WORD)(x + ox), oy, FALSE);
            }
            num(n, t->count);
            text_c(x, b->w, (WORD)(y + b->h + 1), n, UI_FONT_SMALL, UI_TEXT_WHITE);
        }
        if (b == sel_bar && i == sel_slot)
            frame_rect(C, x, y, b->w, b->h, 214);
        fs_mark(x, y, b->w, (WORD)(b->h + SMALL_LINE + 2));
        return;
    }
    /* ArmyBar::RedrawBackground / RedrawItem (castlescreen.c draw_slot) */
    put("STRIP", 2, x, y);
    if (troop_is_valid(t)) {
        const MonsterInfo *mi = monster_info(t->monster);
        const SpriteRec *s;
        put("STRIP", (unsigned)(mi->race < 6 ? 4 + mi->race : 10), x, y);
        if ((s = fs_sprite(monh_bank(t->monster), 0))) { /* the portrait stays in its frame */
            FsSurf c = *C;
            c.base = fs_at(C, (WORD)(x & ~15), y);
            c.w = (UWORD)(((x + b->w + 15) & ~15) - (x & ~15));
            c.h = (UWORD)b->h;
            fs_put(&c, s, (WORD)((x & 15) + s->ox), s->oy, FALSE);
        }
        num(n, t->count);
        fs_text(C, (WORD)(x + b->w - (WORD)text_width(n, UI_FONT_NORMAL) - 3), (WORD)(y + b->h - (WORD)text_height(UI_FONT_NORMAL) + 1),
                n, UI_FONT_NORMAL, UI_TEXT_WHITE);
    }
    if (b == sel_bar && i == sel_slot)
        put("STRIP", 1, x, y);
    fs_mark(x, y, b->w, b->h);
}

static void bar_draw(const Bar *b)
{
    int i;
    for (i = 0; i < ARMY_SLOTS; i++)
        bar_slot(b, i);
}

static void bar_reset(void)
{
    Bar *b = sel_bar;
    int s = sel_slot;
    sel_bar = NULL, sel_slot = -1;
    if (b)
        bar_slot(b, s);
}

/* the hero's morale / luck for the info window (its army as it is now) */
static void bar_info(const Bar *b, int i, BOOL buttons, void (*changed)(void))
{
    const Troop *t = &b->army->t[i];
    int m = b->hero >= 0 ? hero_morale_mods(W, b->hero, NULL, 0) : 0, l = b->hero >= 0 ? hero_luck_mods(W, b->hero, NULL, 0) : 0;
    int flags = 0, r;
    int32_t cost[7];
    BOOL can_pay = FALSE, up = FALSE;
    if (buttons && !b->readonly) {
        if (!(b->hero >= 0 && army_last_troop(b->army)))
            flags |= 1 << AI_DISMISS;
        if (b->hero >= 0 && (up = hero_upgrade_cost(W, b->hero, i, cost)) != 0) {
            const Kingdom *k = &W->kingdoms[W->heroes[b->hero].color];
            int rs;
            flags |= 1 << AI_UPGRADE;
            can_pay = TRUE;
            for (rs = 0; rs < 7; rs++)
                if (k->res[rs] < cost[rs])
                    can_pay = FALSE;
        }
    }
    r = army_info(t, b->hero >= 0 ? &W->heroes[b->hero].st : NULL, m, l, buttons ? flags | 1 : 0, cost, can_pay);
    if (r == AI_DISMISS) {
        b->army->t[i].monster = MON_UNKNOWN, b->army->t[i].count = 0;
        ctx->changed = 1;
    } else if (r == AI_UPGRADE && up) {
        Kingdom *k = &W->kingdoms[W->heroes[b->hero].color];
        int rs;
        for (rs = 0; rs < 7; rs++)
            k->res[rs] -= cost[rs];
        b->army->t[i].monster = monster_info(t->monster)->upgrade;
        ctx->changed = 1;
    }
    if (r != AI_EXIT && changed)
        changed();
}

static void bar_split(Bar *from, int fs, Bar *to, int ts)
{
    SplitLimits l;
    unsigned count;
    int slots, fast;
    if (army_redistribute_simple(from->army, fs, to->army, ts, from->hero >= 0))
        return;
    army_split_limits(from->army, fs, to->army, ts, from->hero >= 0, &l);
    if (split_dialog(monster_info(from->army->t[fs].monster)->plural, &l, &count, &slots, &fast))
        army_redistribute(from->army, fs, to->army, ts, count, slots, fast);
}

/* ArmyBar's clicks (ActionBarLeftMouseSingleClick / DoubleClick / RightMouseSingleClick /
 * RightMouseHold, with the other bar for the meeting): TRUE if the armies changed. */
static BOOL bar_input(Bar *b, int i, const FsInput *in, void (*changed)(void))
{
    Troop *t = &b->army->t[i];
    if (in->kind == FS_IN_UP) {
        if (sel_bar) {
            Bar *sb = sel_bar;
            int ss = sel_slot;
            Troop *s = &sb->army->t[ss];
            BOOL same = troop_is_valid(t) && t->monster == s->monster;
            if (sb == b && ss == i) { /* the selected one again: its info with the buttons */
                bar_reset();
                bar_info(b, i, TRUE, changed);
                return TRUE;
            }
            if (b->readonly || sb->readonly) {
                bar_reset();
                return FALSE;
            }
            if (shift(in) && (!troop_is_valid(t) || same)) /* ARMY_SPLIT_STACK_BY_HALF: the split dialog */
                bar_split(sb, ss, b, i);
            else if (sb == b) {
                if (same) { /* combine */
                    ULONG n = (ULONG)t->count + s->count;
                    t->count = (uint16_t)(n > 65535 ? 65535 : n);
                    s->monster = MON_UNKNOWN, s->count = 0;
                } else { /* exchange */
                    Troop tmp = *t;
                    *t = *s, *s = tmp;
                }
            } else {
                /* between two armies: a hero keeps one unit of its last troop */
                BOOL save_last = sb->hero >= 0 && army_last_troop(sb->army);
                if (troop_is_valid(t) && !same) {
                    Troop tmp = *t;
                    *t = *s, *s = tmp;
                } else if (same) {
                    ULONG n = (ULONG)t->count + s->count - (save_last ? 1 : 0);
                    t->count = (uint16_t)(n > 65535 ? 65535 : n);
                    if (save_last)
                        s->count = 1;
                    else
                        s->monster = MON_UNKNOWN, s->count = 0;
                } else if (save_last) {
                    if (s->count > 1) {
                        t->monster = s->monster, t->count = (uint16_t)(s->count - 1);
                        s->count = 1;
                    }
                } else {
                    *t = *s;
                    s->monster = MON_UNKNOWN, s->count = 0;
                }
            }
            sel_bar = NULL, sel_slot = -1;
            ctx->changed = 1;
            return TRUE;
        }
        if (troop_is_valid(t) && !b->readonly) { /* select */
            sel_bar = b, sel_slot = i;
            bar_slot(b, i);
        }
        return FALSE;
    }
    if (in->kind == FS_IN_RIGHT) {
        if (sel_bar && !(sel_bar == b && sel_slot == i) && !b->readonly && !sel_bar->readonly &&
            (!troop_is_valid(t) || t->monster == sel_bar->army->t[sel_slot].monster)) {
            Bar *sb = sel_bar;
            int ss = sel_slot;
            sel_bar = NULL, sel_slot = -1;
            bar_split(sb, ss, b, i); /* RedistributeArmy */
            ctx->changed = 1;
            return TRUE;
        }
        if (troop_is_valid(t)) {
            bar_reset();
            bar_info(b, i, FALSE, NULL);
        }
    }
    return FALSE;
}

static void bar_status(const Bar *b, int i, char *s, int n)
{
    const Troop *t = &b->army->t[i];
    char nm[32], nm2[32];
    s[0] = 0;
    if (sel_bar) {
        const Troop *st = &sel_bar->army->t[sel_slot];
        lower_into(nm2, monster_info(st->monster)->plural, sizeof nm2);
        if (sel_bar == b && sel_slot == i) {
            lower_into(nm, monster_info(t->monster)->plural, sizeof nm);
            subst(s, n, "View %{name}", "%{name}", nm, NULL, NULL);
        } else if (b->readonly)
            ;
        else if (!troop_is_valid(t)) {
            if (sel_bar != b && sel_bar->hero >= 0 && army_last_troop(sel_bar->army) && st->count == 1)
                strcpy(s, "Cannot move last troop");
            else
                subst(s, n, st->count == 1 ? "Move the %{name}" : "Move or right click to redistribute %{name}", "%{name}", nm2, NULL,
                      NULL);
        } else if (t->monster == st->monster) {
            lower_into(nm, monster_info(t->monster)->plural, sizeof nm);
            subst(s, n, "Combine %{name} armies", "%{name}", nm, NULL, NULL);
        } else {
            lower_into(nm, monster_info(t->monster)->plural, sizeof nm);
            subst(s, n, "Exchange %{name2} with %{name}", "%{name}", nm, "%{name2}", nm2);
        }
    } else if (troop_is_valid(t)) {
        lower_into(nm, monster_info(t->monster)->plural, sizeof nm);
        subst(s, n, "Select %{name}", "%{name}", nm, NULL, NULL);
    }
}

/* ---------------------------------------------------------------- artifact bars (ArtifactsBar) */

typedef struct {
    HeroStats *st;
    WORD x, y, w, h, step_x, step_y; /* 7 x 2 */
    BOOL mini;                       /* the meeting's 34 x 34 slots with ARTFX */
    BOOL readonly;
} ArtBar;

static ArtBar *sel_abar;
static int sel_art = -1;

static void abar_rect(const ArtBar *b, int i, WORD *x, WORD *y)
{
    *x = (WORD)(b->x + (i % 7) * b->step_x);
    *y = (WORD)(b->y + (i / 7) * b->step_y);
}

static int abar_at(const ArtBar *b, WORD x, WORD y)
{
    int i;
    for (i = 0; i < HERO_ARTIFACTS; i++) {
        WORD sx, sy;
        abar_rect(b, i, &sx, &sy);
        if (in_box(x, y, sx, sy, b->w, b->h))
            return i;
    }
    return -1;
}

static void abar_slot(const ArtBar *b, int i)
{
    WORD x, y;
    unsigned a = b->st->artifacts[i];
    abar_rect(b, i, &x, &y);
    if (b->mini) {
        restore(x, y, b->w, b->h);
        if (artifact_is_valid(a))
            put("ARTFX", a - 1, (WORD)(x + 1), (WORD)(y + 1));
        if (b == sel_abar && i == sel_art)
            frame_rect(C, x, y, b->w, b->h, 214);
        fs_mark(x, y, b->w, b->h);
        return;
    }
    restore((WORD)(x - 3), (WORD)(y - 3), (WORD)(b->w + 6), (WORD)(b->h + 6));
    put("ARTIFACT", 0, x, y);
    if (artifact_is_valid(a))
        put("ARTIFACT", a, x, y);
    if (b == sel_abar && i == sel_art) { /* spcursor: three rectangles, 70 x 70 */
        frame_rect(C, (WORD)(x - 3), (WORD)(y - 3), 70, 70, 190);
        frame_rect(C, (WORD)(x - 2), (WORD)(y - 2), 68, 68, 180);
        frame_rect(C, (WORD)(x - 1), (WORD)(y - 1), 66, 66, 190);
    }
    fs_mark((WORD)(x - 3), (WORD)(y - 3), (WORD)(b->w + 6), (WORD)(b->h + 6));
}

static void abar_draw(const ArtBar *b)
{
    int i;
    for (i = 0; i < HERO_ARTIFACTS; i++)
        abar_slot(b, i);
}

static void abar_reset(void)
{
    ArtBar *b = sel_abar;
    int s = sel_art;
    sel_abar = NULL, sel_art = -1;
    if (b)
        abar_slot(b, s);
}

static void artifact_popup(unsigned a, BOOL ok)
{
    static DlgSpec s;
    static char body[300];
    memset(&s, 0, sizeof s);
    artifact_description(a, body, sizeof body);
    s.title = artifact_string(a);
    s.body = body;
    s.buttons = ok ? DLG_OK : DLG_NO_BUTTONS;
    s.nicons = 1;
    s.icons[0].bank = BANK_ARTIFACT, s.icons[0].index = (UWORD)a;
    fs_dialog(&s, HS_PHASE_DIALOG);
}

static int spell_book(const HeroStats *h);

/* ArtifactsBar's clicks: TRUE if the bags changed. */
static BOOL abar_input(ArtBar *b, int i, const FsInput *in)
{
    uint8_t *a = &b->st->artifacts[i];
    if (in->kind == FS_IN_UP) {
        if (*a == ART_MAGIC_BOOK) {
            if (!sel_abar || sel_abar->st->artifacts[sel_art] == ART_MAGIC_BOOK) {
                abar_reset();
                if (!b->mini)
                    spell_book(b->st);
                else
                    message(NULL, "This item can't be traded.", DLG_OK);
            } else {
                abar_reset();
                message(NULL, "This item can't be traded.", DLG_OK);
            }
            return FALSE;
        }
        if (sel_abar) {
            uint8_t *s = &sel_abar->st->artifacts[sel_art];
            if (sel_abar == b && sel_art == i) { /* the selected one again: its description */
                abar_reset();
                artifact_popup(*a, TRUE);
                return FALSE;
            }
            if (b->readonly || sel_abar->readonly) {
                abar_reset();
                return FALSE;
            }
            if (*s == ART_MAGIC_BOOK) {
                abar_reset();
                message(NULL, "This item can't be traded.", DLG_OK);
                return FALSE;
            }
            {
                uint8_t tmp = *a;
                *a = *s, *s = tmp;
            }
            sel_abar = NULL, sel_art = -1;
            ctx->changed = 1;
            return TRUE;
        }
        if (artifact_is_valid(*a) && !b->readonly) {
            sel_abar = b, sel_art = i;
            abar_slot(b, i);
        }
        return FALSE;
    }
    if (in->kind == FS_IN_RIGHT) {
        abar_reset();
        if (artifact_is_valid(*a))
            artifact_popup(*a, FALSE);
    }
    return FALSE;
}

static void abar_status(const ArtBar *b, int i, char *s, int n)
{
    unsigned a = b->st->artifacts[i];
    s[0] = 0;
    if (sel_abar) {
        unsigned sa = sel_abar->st->artifacts[sel_art];
        if (sel_abar == b && sel_art == i)
            subst(s, n, a == ART_MAGIC_BOOK ? "View Spells" : "View %{name} Info", "%{name}", artifact_string(a), NULL, NULL);
        else if (b->readonly)
            ;
        else if (a == ART_MAGIC_BOOK || sa == ART_MAGIC_BOOK)
            strcpy(s, "Cannot move the Spellbook");
        else if (!artifact_is_valid(a))
            subst(s, n, "Move %{name}", "%{name}", artifact_string(sa), NULL, NULL);
        else
            subst(s, n, "Exchange %{name2} with %{name}", "%{name}", artifact_string(a), "%{name2}", artifact_string(sa));
    } else if (artifact_is_valid(a))
        subst(s, n, a == ART_MAGIC_BOOK ? "View Spells" : "Select %{name}", "%{name}", artifact_string(a), NULL, NULL);
}

/* ---------------------------------------------------------------- skill popups */

static void skill_popup(unsigned sk, unsigned lvl, BOOL ok)
{
    static DlgSpec s;
    static char body[400], name[32], lname[12];
    memset(&s, 0, sizeof s);
    skill_full_string(sk, lvl, name, sizeof name);
    skill_description(sk, lvl, body, sizeof body);
    strcpy(lname, skill_level_string(lvl));
    s.title = name;
    s.body = body;
    s.buttons = ok ? DLG_OK : DLG_NO_BUTTONS;
    s.nicons = 1;
    s.icons[0].bank = BANK_SECSKILL, s.icons[0].index = (UWORD)sk;
    s.icons[0].top = skill_string(sk);
    s.icons[0].bottom = lname;
    fs_dialog(&s, HS_PHASE_DIALOG);
}

static void primary_popup(const HeroStats *st, unsigned ps, BOOL ok)
{
    static char body[400];
    primary_description(st, ps, body, sizeof body);
    message(primary_string(ps), body, ok ? DLG_OK : DLG_NO_BUTTONS);
}

/* MoraleIndicator / LuckIndicator::QueueEventProcessing */
static void indicator_popup(int hero, BOOL luck, BOOL ok)
{
    static char body[700], title[32], mods[500];
    int v = luck ? hero_luck_mods(W, hero, mods, sizeof mods) : hero_morale_mods(W, hero, mods, sizeof mods);
    if (luck) {
        luck_description(v, body, sizeof body);
        strcpy(title, luck_string(v));
        strcat(title, " Luck");
        strcat(body, "\n\nCurrent Luck Modifiers:\n\n");
    } else {
        morale_description(v, body, sizeof body);
        strcpy(title, v == 3 ? "Blood Morale" : morale_string(v));
        if (v != 3)
            strcat(title, " Morale");
        strcat(body, "\n\nCurrent Morale Modifiers:\n\n");
    }
    strncat(body, mods[0] ? mods : "None", sizeof body - strlen(body) - 1);
    if (!luck && army_undead_only(&W->heroes[hero].st.army))
        strncat(body, "\n\nEntire army is undead, so morale does not apply.", sizeof body - strlen(body) - 1);
    message(title, body, ok ? DLG_OK : DLG_NO_BUTTONS);
}

/* the indicator's icons: count of them 6 pixels apart, centred in the 35 x 26 box */
static void indicator_draw(WORD x, WORD y, int hero, BOOL luck)
{
    int v = luck ? hero_luck_mods(W, hero, NULL, 0) : hero_morale_mods(W, hero, NULL, 0), n, k;
    unsigned idx = luck ? (v < 0 ? 3 : v > 0 ? 2 : 6) : (v < 0 ? 5 : v > 0 ? 4 : 7);
    BOOL grey = !luck && army_undead_only(&W->heroes[hero].st.army);
    WORD w = spr_w("HSICONS", idx), h = spr_h("HSICONS", idx), cx, cy;
    restore(x, y, 35, 26);
    n = v == 0 ? 1 : v < 0 ? -v : v;
    cx = (WORD)(x + (35 - (w + 6 * (n - 1))) / 2);
    cy = (WORD)(y + (26 - h) / 2);
    for (k = 0; k < n; k++, cx = (WORD)(cx + 6))
        put("HSICONS", idx, cx, cy);
    if (grey) /* SIMPLIFIED: fheroes2 greys and darkens the icon */
        fs_darken(C, x, y, 35, 26);
    fs_mark(x, y, 35, 26);
}

/* ---------------------------------------------------------------- the spell book */

static BOOL hs_open; /* the hero screen is up (its status bar shows the book's texts) */
/* Casting from the adventure map (heroscreen_cast_book): the hero (-1: the read-only book of the
 * hero screen) and the fog for Visions. Only the adventure spells are shown, those the hero
 * cannot cast now in grey. */
static int cast_hero = -1;
static const Fog *cast_fog;

static BOOL castable(unsigned sp)
{
    return advspell_can_cast(W, cast_fog, cast_hero, sp, NULL, 0);
}
static void hs_status(const char *t);

#define PER_PAGE 6

typedef struct {
    WORD px, py, w, h;   /* the book on screen */
    int spells[64], n;
    BOOL combat;         /* the combat bookmark is open */
    int index;           /* _startSpellIndex */
    WORD rx[12], ry[12], rw[12], rh[12];
    int nr;
} Book;

static Book book;
static BOOL book_shown;
static SpriteRec page_left, corner_left;
static UBYTE *mirror_mem[2];

/* Spell::IndexSprite; the mass spells' pictures fheroes2 made itself: the single spell's */
static unsigned spell_icon(unsigned sp)
{
    unsigned i = spell_info(sp)->sprite;
    switch (i) {
    case 60: return 6;
    case 61: return 14;
    case 62: return 1;
    case 63: return 7;
    case 64: return 3;
    case 65: return 15;
    case 73: return 18;
    default: return i < 60 ? i : 0;
    }
}

static void book_filter(Book *b, const HeroStats *h)
{
    int i;
    b->n = 0;
    for (i = 1; i < SPELL_COUNT && b->n < 64; i++)
        if (herostats_knows_spell(h, (unsigned)i) && spell_info((unsigned)i)->level &&
            ((spell_info((unsigned)i)->flags & SPF_COMBAT) != 0) == b->combat)
            b->spells[b->n++] = i;
    /* SpellStorage sorted by name (fheroes2 SetFilter: std::sort by Spell::GetName) */
    for (i = 1; i < b->n; i++) {
        int v = b->spells[i], k = i;
        while (k > 0 && strcmp(spell_info((unsigned)b->spells[k - 1])->name, spell_info((unsigned)v)->name) > 0) {
            b->spells[k] = b->spells[k - 1];
            k--;
        }
        b->spells[k] = v;
    }
}

/* SpellBookRedrawSpells */
static void book_spells(Book *b, const HeroStats *h, int index, WORD px, BOOL right)
{
    int i;
    for (i = 0; i < PER_PAGE && index + i < b->n; i++) {
        int sp = b->spells[index + i], col = i % 2, rows, k;
        WORD ox = (WORD)(84 + 81 * col), oy = (WORD)(71 + 78 * (i / 2) - (((col == 1) == right) ? 0 : 5));
        const SpriteRec *ic = fs_sprite("SPELLS", spell_icon((unsigned)sp));
        WORD iw = ic ? (WORD)ic->w : 0, ih = ic ? (WORD)ic->h : 0, vo = (WORD)(49 - ih < 6 ? 49 - ih : 6);
        WORD x = (WORD)(b->px + px + ox - (iw + iw % 2) / 2), y = (WORD)(b->py + oy - ih - vo + 2);
        unsigned cost = spell_cost((unsigned)sp, h);
        BOOL avail = cast_hero >= 0 ? castable((unsigned)sp) : h->spell_points >= cost; /* isAvailable */
        char text[64], c[12];
        if (ic)
            fs_put(C, ic, x, y, FALSE);
        strcpy(text, spell_info((unsigned)sp)->name);
        num(c, (LONG)cost);
        /* the name and [cost] wrapped into 80 pixels */
        rows = text_width(text, UI_FONT_SMALL) > 80 ? 2 : 1;
        strcat(text, rows == 1 ? "\n[" : " [");
        strcat(text, c);
        strcat(text, "]");
        {
            char lines[4][40];
            int n = 0;
            const char *t = text;
            while (*t && n < 4) {
                int len = 0, spc = -1;
                char line[40];
                while (*t == ' ')
                    t++;
                while (t[len] && t[len] != '\n' && len < 39) {
                    line[len] = t[len];
                    line[len + 1] = 0;
                    if (t[len] == ' ')
                        spc = len;
                    if (text_width(line, UI_FONT_SMALL) > 80) {
                        if (spc > 0)
                            len = spc;
                        break;
                    }
                    len++;
                }
                memcpy(lines[n], t, (size_t)len);
                lines[n++][len] = 0;
                t += len;
                if (*t == '\n')
                    t++;
            }
            for (k = 0; k < n; k++)
                fs_text_centre(C, (WORD)(b->px + px + ox - 40), 80, (WORD)(b->py + oy + 2 + k * SMALL_LINE), lines[k], UI_FONT_SMALL,
                               avail ? UI_TEXT_WHITE : UI_TEXT_GREY);
        }
        if (b->nr < 12) {
            b->rx[b->nr] = x, b->ry[b->nr] = y, b->rw[b->nr] = iw, b->rh[b->nr] = (WORD)(ih + 10);
            b->nr++;
        }
    }
}

/* spellBookRedrawLists over what the book covers (kept in u) */
static void book_draw(Book *b, const HeroStats *h, Under *u)
{
    const SpriteRec *page = fs_sprite("BOOK", 0), *corner = fs_sprite("BOOK", 7);
    WORD pw = page ? (WORD)page->w : 234, k;
    unsigned sp = h->spell_points > 999 ? 999 : h->spell_points;
    char d[4];
    under_put(u);
    fs_mirror(page, &page_left, &mirror_mem[0]);
    fs_mirror(corner, &corner_left, &mirror_mem[1]);
    fs_put(C, page_left.w ? &page_left : page, b->px, b->py, FALSE);
    if (b->index == 0 && corner)
        fs_put(C, corner_left.w ? &corner_left : corner, (WORD)(b->px + pw - corner->ox - (WORD)corner->w), (WORD)(b->py + corner->oy),
               FALSE);
    fs_put(C, page, (WORD)(b->px + pw), b->py, FALSE);
    if (b->n <= b->index + PER_PAGE * 2 && corner)
        fs_put(C, corner, (WORD)(b->px + pw + corner->ox), (WORD)(b->py + corner->oy), FALSE);
    fs_put(C, fs_sprite("BOOK", 6), (WORD)(b->px + 123), (WORD)(b->py + 273), FALSE);
    fs_put(C, fs_sprite("BOOK", 3), (WORD)(b->px + 266), (WORD)(b->py + 269), FALSE);
    if (cast_hero < 0) /* Filter::ADVN: no combat bookmark */
        fs_put(C, fs_sprite("BOOK", 4), (WORD)(b->px + 299), (WORD)(b->py + 276), FALSE);
    fs_put(C, fs_sprite("BOOK", 5), (WORD)(b->px + 416), (WORD)(b->py + 280), FALSE);
    /* SpellBookRedrawManaPoints: the three digits one under the other */
    for (k = 0; k < 3; k++) {
        if (k == 0)
            d[0] = sp >= 100 ? (char)('0' + sp / 100) : ' ';
        else if (k == 1)
            d[0] = sp >= 10 ? (char)('0' + sp / 10 % 10) : ' ';
        else
            d[0] = (char)('0' + sp % 10);
        d[1] = 0;
        fs_text(C, (WORD)(b->px + 123 + 11 - (WORD)text_width(d, UI_FONT_SMALL) / 2), (WORD)(b->py + 273 + 11 + k * SMALL_LINE), d,
                UI_FONT_SMALL, UI_TEXT_WHITE);
    }
    b->nr = 0;
    book_spells(b, h, b->index, 0, FALSE);
    book_spells(b, h, b->index + PER_PAGE, 220, TRUE);
    fs_mark(u->x, u->y, u->w, u->h);
}

static int book_spell_at(const Book *b, WORD x, WORD y)
{
    int i;
    for (i = 0; i < b->nr; i++)
        if (in_box(x, y, b->rx[i], b->ry[i], b->rw[i], b->rh[i]))
            return b->index + i < b->n ? b->index + i : -1;
    return -1;
}

/* the spell's picture and "name [cost]" over the popup's title (SpellDialogElement) */
static const HeroStats *pop_hero;

static void spell_pop_picture(Dialog *d, void *user)
{
    unsigned sp = (unsigned)(ULONG)user;
    const SpriteRec *r = fs_sprite("SPELLS", spell_icon(sp));
    char cap[48], c[12];
    WORD y = d->top_y;
    if (r)
        canvas_blit(&d->cv, r, (WORD)(d->area_x + (d->area_w - (WORD)r->w) / 2), y);
    strcpy(cap, spell_info(sp)->name);
    strcat(cap, " [");
    num(c, (LONG)spell_cost(sp, pop_hero));
    strcat(cap, c);
    strcat(cap, "]");
    text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, (WORD)(y + (r ? (WORD)r->h : 0) + 4), d->area_w, SMALL_LINE, cap, UI_FONT_SMALL,
                  UI_TEXT_WHITE, UI_ALIGN_CENTRE);
}

static void spell_popup(unsigned sp, const HeroStats *h, BOOL ok)
{
    static DlgSpec s;
    static char body[400];
    const SpriteRec *r = fs_sprite("SPELLS", spell_icon(sp));
    const char *d = spell_description(sp), *p = strstr(d, "%{count}");
    memset(&s, 0, sizeof s);
    if (p) { /* %{count}: the spell's extra value (getSpellDescription) */
        int k = (int)(p - d) < (int)sizeof body - 1 ? (int)(p - d) : (int)sizeof body - 1;
        memcpy(body, d, (size_t)k);
        num(body + k, spell_info(sp)->extra);
        strncat(body, p + 8, sizeof body - strlen(body) - 1);
    } else {
        strncpy(body, d, sizeof body - 1);
        body[sizeof body - 1] = 0;
    }
    s.body = body;
    s.top_h = (WORD)((r ? r->h : 0) + 4 + SMALL_LINE + 6);
    s.buttons = ok ? DLG_OK : DLG_NO_BUTTONS;
    pop_hero = h;
    fs_dialog_ex(&s, HS_PHASE_DIALOG, spell_pop_picture, NULL, (void *)(ULONG)sp);
}

/* SpellBook::Open(hero, Filter::ALL, canCastSpell = false): the adventure spells first, the
 * bookmarks switch; a click on a spell shows its description. With cast_hero set:
 * SpellBook::Open(hero, Filter::ADVN, canCastSpell = true), a click on a spell picks it if the
 * hero can cast it, else says why. Returns the spell picked, SPELL_NONE if none. */
static int spell_book(const HeroStats *h)
{
    Book *b = &book;
    const SpriteRec *page = fs_sprite("BOOK", 0);
    WORD pw = page ? (WORD)page->w : 234, ph = page ? (WORD)page->h : 306;
    Under u;
    FsInput in;
    BOOL done = FALSE, redraw = FALSE;
    int was = fs_phase(), picked = SPELL_NONE;
    char msg[100];
    if (!herostats_has_spell_book(h)) {
        if (cast_hero >= 0)
            message(NULL, "You have no Magic Book, so you cannot cast a spell.", DLG_OK);
        return SPELL_NONE;
    }
    memset(b, 0, sizeof *b);
    book_filter(b, h);
    if (cast_hero >= 0 && !b->n) {
        message(NULL, "No spell to cast.", DLG_OK);
        return SPELL_NONE;
    }
    b->px = (WORD)((FS_W - pw * 2) / 2);
    b->py = (WORD)((FS_H - ph) / 2);
    b->w = (WORD)(pw * 2);
    b->h = (WORD)(280 + spr_h("BOOK", 5));
    if (!under_keep(&u, b->px, b->py, b->w, b->h))
        return SPELL_NONE;
    book_draw(b, h, &u);
    book_shown = TRUE;
    fs_set_phase(HS_PHASE_BOOK);
    fs_flush_input();
    while (!done) {
        WORD mx, my;
        fs_frame();
        mx = fs_mouse_x(), my = fs_mouse_y();
        /* the status callback */
        msg[0] = 0;
        if (in_box(mx, my, (WORD)(b->px + 123), (WORD)(b->py + 273), spr_w("BOOK", 6), spr_h("BOOK", 6))) {
            strcpy(msg, "Your hero has ");
            num(msg + strlen(msg), h->spell_points);
            strcat(msg, " spell points remaining out of ");
            num(msg + strlen(msg), (LONG)herostats_max_spell_points(h));
            strcat(msg, ".");
        } else if (in_box(mx, my, (WORD)(b->px + 266), (WORD)(b->py + 269), spr_w("BOOK", 3), spr_h("BOOK", 3)))
            strcpy(msg, "View Adventure Spells");
        else if (cast_hero < 0 && in_box(mx, my, (WORD)(b->px + 299), (WORD)(b->py + 276), spr_w("BOOK", 4), spr_h("BOOK", 4)))
            strcpy(msg, "View Combat Spells");
        else if (b->index > 0 && in_box(mx, my, (WORD)(b->px + 30), (WORD)(b->py + 8), 30, 25))
            strcpy(msg, "View previous page");
        else if (b->index + PER_PAGE * 2 < b->n && in_box(mx, my, (WORD)(b->px + 410), (WORD)(b->py + 8), 30, 25))
            strcpy(msg, "View next page");
        else if (in_box(mx, my, (WORD)(b->px + 416), (WORD)(b->py + 280), spr_w("BOOK", 5), spr_h("BOOK", 5)))
            strcpy(msg, "Close Spellbook");
        else if (in_box(mx, my, b->px, b->py, b->w, b->h)) {
            int k = book_spell_at(b, mx, my);
            if (k >= 0) {
                strcpy(msg, "View ");
                strcat(msg, spell_info((unsigned)b->spells[k])->name);
            } else
                strcpy(msg, "View Spells");
        }
        if (hs_open)
            hs_status(msg[0] ? msg : "Hero Screen"); /* the hero screen's status bar stays below the book */
        while (!done && fs_pop(&in)) {
            WORD x = in.x, y = in.y;
            if (in.kind == FS_IN_KEY) {
                UWORD k = in.code & 0x7F;
                if (k == FS_K_ESC || k == FS_K_RETURN || k == FS_K_ENTER)
                    done = TRUE;
                else if (k == FS_K_LEFT && b->index > 0)
                    b->index -= PER_PAGE * 2, redraw = TRUE;
                else if (k == FS_K_RIGHT && b->index + PER_PAGE * 2 < b->n)
                    b->index += PER_PAGE * 2, redraw = TRUE;
            } else if (in.kind == FS_IN_UP) {
                int k;
                if (b->index > 0 && in_box(x, y, (WORD)(b->px + 30), (WORD)(b->py + 8), 30, 25))
                    b->index -= PER_PAGE * 2, redraw = TRUE;
                else if (b->index + PER_PAGE * 2 < b->n && in_box(x, y, (WORD)(b->px + 410), (WORD)(b->py + 8), 30, 25))
                    b->index += PER_PAGE * 2, redraw = TRUE;
                else if (in_box(x, y, (WORD)(b->px + 123), (WORD)(b->py + 273), spr_w("BOOK", 6), spr_h("BOOK", 6)))
                    message(NULL, msg, DLG_OK);
                else if (b->combat && in_box(x, y, (WORD)(b->px + 266), (WORD)(b->py + 269), spr_w("BOOK", 3), spr_h("BOOK", 3))) {
                    b->combat = FALSE, b->index = 0;
                    book_filter(b, h);
                    redraw = TRUE;
                } else if (!b->combat && cast_hero < 0 && in_box(x, y, (WORD)(b->px + 299), (WORD)(b->py + 276), spr_w("BOOK", 4), spr_h("BOOK", 4))) {
                    b->combat = TRUE, b->index = 0;
                    book_filter(b, h);
                    redraw = TRUE;
                } else if (in_box(x, y, (WORD)(b->px + 416), (WORD)(b->py + 280), spr_w("BOOK", 5), spr_h("BOOK", 5)))
                    done = TRUE;
                else if ((k = book_spell_at(b, x, y)) >= 0 && cast_hero >= 0) {
                    char why[400];
                    if (advspell_can_cast(W, cast_fog, cast_hero, (unsigned)b->spells[k], why, sizeof why)) {
                        picked = b->spells[k];
                        done = TRUE;
                    } else
                        message(spell_info((unsigned)b->spells[k])->name, why, DLG_OK);
                } else if (k >= 0)
                    spell_popup((unsigned)b->spells[k], h, TRUE);
            } else if (in.kind == FS_IN_RIGHT) {
                int k = book_spell_at(b, x, y);
                if (k >= 0)
                    spell_popup((unsigned)b->spells[k], h, FALSE);
                else if (in_box(x, y, (WORD)(b->px + 266), (WORD)(b->py + 269), spr_w("BOOK", 3), spr_h("BOOK", 3)))
                    tip(NULL, "View Adventure Spells");
                else if (cast_hero < 0 && in_box(x, y, (WORD)(b->px + 299), (WORD)(b->py + 276), spr_w("BOOK", 4), spr_h("BOOK", 4)))
                    tip(NULL, "View Combat Spells");
                else if (in_box(x, y, (WORD)(b->px + 123), (WORD)(b->py + 273), spr_w("BOOK", 6), spr_h("BOOK", 6)))
                    tip(NULL, msg);
            }
        }
        if (redraw && !done) {
            book_draw(b, h, &u);
            redraw = FALSE;
        }
    }
    book_shown = FALSE;
    under_put(&u);
    under_free(&u);
    FreeVec(mirror_mem[0]);
    FreeVec(mirror_mem[1]);
    mirror_mem[0] = mirror_mem[1] = NULL;
    memset(&page_left, 0, sizeof page_left);
    memset(&corner_left, 0, sizeof corner_left);
    fs_set_phase(was);
    fs_flush_input();
    return picked;
}

/* ---------------------------------------------------------------- the hero screen (Heroes::OpenDialog) */

#define HS_PORT_X 49
#define HS_PORT_Y 31
#define HS_PRIM_X 156
#define HS_PRIM_Y 31
#define HS_MORALE_X 514
#define HS_MORALE_Y 34
#define HS_LUCK_X 550
#define HS_SPREAD_X 516
#define HS_GROUP_X 552
#define HS_FORM_Y 63
#define HS_EXP_X 512
#define HS_EXP_Y 86
#define HS_SP_X 550
#define HS_SP_Y 88
#define HS_ARMY_X 156
#define HS_ARMY_Y 130
#define HS_SEC_X 3
#define HS_SEC_Y 233
#define HS_ART_X 51
#define HS_ART_Y 308
#define HS_BAR_X 22
#define HS_BAR_Y 460

enum { HB_EXIT, HB_DISMISS, HB_PREV, HB_NEXT };
static Button hs_buttons[4] = {
    { "HSBTNS", 2, 3, 602, 318, 0 }, /* EXIT, 378 less half its height */
    { "HSBTNS", 0, 1, 9, 315, 0 },   /* DISMISS */
    { "HSBTNS", 4, 5, 0, 460, 0 },
    { "HSBTNS", 6, 7, 618, 460, 0 },
};

static int hs_hero;           /* the hero shown */
static int hs_list[MAX_HEROES], hs_n;
static Bar hs_army;
static ArtBar hs_arts;

static Hero *hs_h(void) { return &W->heroes[hs_hero]; }

static void hs_status(const char *t)
{
    const SpriteRec *b = fs_sprite("HSBTNS", 8);
    FsRect c;
    if (!strcmp(t, status) && t != status)
        return;
    if (t != status) {
        strncpy(status, t, sizeof status - 1);
        status[sizeof status - 1] = 0;
    }
    put("HSBTNS", 8, HS_BAR_X, HS_BAR_Y);
    c.x0 = HS_BAR_X + 16, c.y0 = HS_BAR_Y, c.x1 = (WORD)(HS_BAR_X + (b ? b->w : 596) - 16), c.y1 = HS_BAR_Y + 20;
    text_clip((WORD)(c.x0 + (c.x1 - c.x0 - (WORD)text_width(status, UI_FONT_NORMAL)) / 2), HS_BAR_Y + 2, &c, status, UI_FONT_NORMAL,
              UI_TEXT_WHITE);
}

static void hs_title(void)
{
    const Hero *h = hs_h();
    char t[80], lv[8];
    FsRect c = { 60, 1, 60 + 519, 18 };
    num(lv, h->st.level);
    strcpy(t, h->name);
    strcat(t, " the ");
    strcat(t, race_string(h->st.race));
    strcat(t, " (Level ");
    strcat(t, lv);
    strcat(t, ")");
    restore(60, 1, 519, 17);
    text_clip((WORD)(60 + (519 - (WORD)text_width(t, UI_FONT_NORMAL)) / 2), 3, &c, t, UI_FONT_NORMAL, UI_TEXT_WHITE);
}

static void hs_primary(void)
{
    const HeroStats *st = &hs_h()->st;
    unsigned ps;
    for (ps = PS_ATTACK; ps <= PS_KNOWLEDGE; ps++) {
        WORD x = (WORD)(HS_PRIM_X + (ps - 1) * 88);
        char v[8];
        put("PRIMSKIL", ps - 1, x, HS_PRIM_Y);
        text_c(x, 82, HS_PRIM_Y + 6, primary_string(ps), UI_FONT_SMALL, UI_TEXT_WHITE);
        num(v, primary_value(st, ps));
        text_c(x, 82, (WORD)(HS_PRIM_Y + 93 - NORMAL_LINE), v, UI_FONT_NORMAL, UI_TEXT_WHITE);
    }
}

static void hs_formation(void)
{
    BOOL spread = !(hs_h()->st.modes & HM_GROUPED);
    restore(HS_SPREAD_X - 1, HS_FORM_Y - 1, 72, 24);
    put("HSICONS", 9, HS_SPREAD_X, HS_FORM_Y);
    put("HSICONS", 10, HS_GROUP_X, HS_FORM_Y);
    put("HSICONS", 11, (WORD)((spread ? HS_SPREAD_X : HS_GROUP_X) - 1), HS_FORM_Y - 1);
}

static void hs_indicators(void)
{
    const HeroStats *st = &hs_h()->st;
    char t[24];
    FsRect c;
    indicator_draw(HS_MORALE_X, HS_MORALE_Y, hs_hero, FALSE);
    indicator_draw(HS_LUCK_X, HS_MORALE_Y, hs_hero, TRUE);
    /* ExperienceIndicator: the value in the box at the icon's bottom */
    restore(HS_EXP_X, HS_EXP_Y, 35, 36);
    put("HSICONS", 1, HS_EXP_X, HS_EXP_Y);
    if (st->experience >= 10000000UL) { /* shortened: "xx.xM" (fheroes2 cuts longer values) */
        num(t, (LONG)(st->experience / 1000000UL));
        strcat(t, "M");
    } else
        num(t, (LONG)st->experience);
    c.x0 = HS_EXP_X + 1, c.y0 = HS_EXP_Y + 24, c.x1 = HS_EXP_X + 34, c.y1 = HS_EXP_Y + 33;
    text_clip((WORD)(HS_EXP_X + 1 + (33 - (WORD)text_width(t, UI_FONT_SMALL)) / 2), HS_EXP_Y + 25, &c, t, UI_FONT_SMALL, UI_TEXT_WHITE);
    /* SpellPointsIndicator: "points/max" */
    restore(HS_SP_X, HS_SP_Y, 35, 36);
    put("HSICONS", 8, HS_SP_X, HS_SP_Y);
    num(t, st->spell_points);
    strcat(t, "/");
    num(t + strlen(t), (LONG)herostats_max_spell_points(st));
    c.x0 = HS_SP_X + 1, c.y0 = HS_SP_Y + 22, c.x1 = HS_SP_X + 34, c.y1 = HS_SP_Y + 31;
    text_clip((WORD)(HS_SP_X + spr_w("HSICONS", 8) / 2 - (WORD)text_width(t, UI_FONT_SMALL) / 2), HS_SP_Y + 23, &c, t, UI_FONT_SMALL,
              UI_TEXT_WHITE);
}

static void hs_secondary(void)
{
    const HeroStats *st = &hs_h()->st;
    int i, n = 0;
    for (i = 0; i < HERO_SEC_SKILLS; i++) {
        WORD x = (WORD)(HS_SEC_X + i * 80);
        put("SECSKILL", 0, x, HS_SEC_Y);
    }
    for (i = 0; i < HERO_SEC_SKILLS; i++) { /* SecSkills::ToVector: the learnt ones in order */
        unsigned sk = st->sec_skill[i], lv = st->sec_level[i];
        WORD x = (WORD)(HS_SEC_X + n * 80);
        FsRect c;
        if (sk == SK_NONE || lv == SKL_NONE)
            continue;
        put("SECSKILL", sk, x, HS_SEC_Y);
        c.x0 = x, c.y0 = HS_SEC_Y, c.x1 = (WORD)(x + 75), c.y1 = HS_SEC_Y + 65;
        text_clip((WORD)(x + (75 - (WORD)text_width(skill_string(sk), UI_FONT_SMALL)) / 2 - 1), HS_SEC_Y + 5, &c, skill_string(sk),
                  UI_FONT_SMALL, UI_TEXT_WHITE);
        text_clip((WORD)(x + (75 - (WORD)text_width(skill_level_string(lv), UI_FONT_SMALL)) / 2 - 1), HS_SEC_Y + 53, &c,
                  skill_level_string(lv), UI_FONT_SMALL, UI_TEXT_WHITE);
        n++;
    }
}

/* the n-th learnt skill (the bar's slot), -1 none */
static int hs_sec_slot(int k)
{
    const HeroStats *st = &hs_h()->st;
    int i, n = 0;
    for (i = 0; i < HERO_SEC_SKILLS; i++)
        if (st->sec_skill[i] != SK_NONE && st->sec_level[i] != SKL_NONE && n++ == k)
            return i;
    return -1;
}

static void hs_buttons_setup(void)
{
    hs_buttons[HB_DISMISS].disabled = (UBYTE)(ctx->readonly || ctx->no_dismiss || !hero_can_dismiss(W, hs_hero));
    hs_buttons[HB_PREV].disabled = hs_buttons[HB_NEXT].disabled = (UBYTE)(ctx->readonly || hs_n < 2);
}

static void hs_redraw(void)
{
    const Hero *h = hs_h();
    int b;
    hs_army.army = &W->heroes[hs_hero].st.army;
    hs_army.hero = hs_hero;
    hs_army.readonly = ctx->readonly;
    hs_arts.st = &W->heroes[hs_hero].st;
    hs_arts.readonly = ctx->readonly;
    restore(0, 0, FS_W, FS_H);
    hs_title();
    put(port_bank(h->portrait), 0, HS_PORT_X, HS_PORT_Y);
    put("CREST", h->color < 6 ? h->color : 0, HS_PORT_X, HS_PORT_Y + 99);
    hs_primary();
    hs_indicators();
    hs_formation();
    bar_draw(&hs_army);
    hs_secondary();
    abar_draw(&hs_arts);
    hs_buttons_setup();
    for (b = 0; b < 4; b++)
        button_draw(&hs_buttons[b], FALSE);
    hs_status(status);
}

/* After the army changed: the bar, morale and luck (and the formation for the move points). */
static void hs_army_changed(void)
{
    bar_draw(&hs_army);
    hs_indicators();
}

static void hs_quick_info(void)
{
    const Hero *h = hs_h();
    static char body[200];
    char v[12];
    unsigned ps;
    /* SIMPLIFIED Dialog::QuickInfo: the hero's class, level and skills as text */
    strcpy(body, race_string(h->st.race));
    strcat(body, ", Level ");
    num(v, h->st.level);
    strcat(body, v);
    for (ps = PS_ATTACK; ps <= PS_KNOWLEDGE; ps++) {
        strcat(body, ps == PS_ATTACK ? "\n\n" : "\n");
        strcat(body, primary_string(ps));
        strcat(body, ": ");
        num(v, primary_value(&h->st, ps));
        strcat(body, v);
    }
    tip(h->name, body);
}

static void hs_update_status(WORD mx, WORD my)
{
    const Hero *h = hs_h();
    char t[100];
    int k;
    t[0] = 0;
    if (in_box(mx, my, hs_buttons[HB_EXIT].x, hs_buttons[HB_EXIT].y, spr_w("HSBTNS", 2), spr_h("HSBTNS", 2)))
        strcpy(t, "Exit Hero Screen");
    else if (!ctx->readonly && !ctx->no_dismiss && in_box(mx, my, 9, 315, spr_w("HSBTNS", 0), spr_h("HSBTNS", 0))) {
        if (hero_in_castle(W, hs_hero) >= 0)
            strcpy(t, "You cannot dismiss a hero in a castle");
        else
            subst(t, sizeof t, "Dismiss %{name} the %{race}", "%{name}", h->name, "%{race}", race_string(h->st.race));
    } else if (!hs_buttons[HB_PREV].disabled && in_box(mx, my, 0, 460, 22, 20))
        strcpy(t, "Show previous hero");
    else if (!hs_buttons[HB_NEXT].disabled && in_box(mx, my, 618, 460, 22, 20))
        strcpy(t, "Show next hero");
    else if (in_box(mx, my, HS_SPREAD_X, HS_FORM_Y, 30, 20))
        strcpy(t, "Set army combat formation to 'Spread'");
    else if (in_box(mx, my, HS_GROUP_X, HS_FORM_Y, 30, 20))
        strcpy(t, "Set army combat formation to 'Grouped'");
    else if (in_box(mx, my, HS_MORALE_X, HS_MORALE_Y, 35, 26)) {
        int m = hero_morale_mods(W, hs_hero, NULL, 0);
        strcpy(t, m == 3 ? "Blood Morale" : morale_string(m));
        if (m != 3)
            strcat(t, " Morale");
    } else if (in_box(mx, my, HS_LUCK_X, HS_MORALE_Y, 35, 26)) {
        strcpy(t, luck_string(hero_luck_mods(W, hs_hero, NULL, 0)));
        strcat(t, " Luck");
    } else if (in_box(mx, my, HS_EXP_X, HS_EXP_Y, 35, 36))
        strcpy(t, "View Experience Info");
    else if (in_box(mx, my, HS_SP_X, HS_SP_Y, 35, 36))
        strcpy(t, "View Spell Points Info");
    else if (my >= HS_PRIM_Y && my < HS_PRIM_Y + 93 && mx >= HS_PRIM_X && (mx - HS_PRIM_X) % 88 < 82 && (mx - HS_PRIM_X) / 88 < 4)
        subst(t, sizeof t, "View %{skill} Info", "%{skill}", primary_string((unsigned)((mx - HS_PRIM_X) / 88 + 1)), NULL, NULL);
    else if (my >= HS_SEC_Y && my < HS_SEC_Y + 65 && mx >= HS_SEC_X && (mx - HS_SEC_X) % 80 < 75 && (k = hs_sec_slot((mx - HS_SEC_X) / 80)) >= 0) {
        char name[32];
        skill_full_string(h->st.sec_skill[k], h->st.sec_level[k], name, sizeof name);
        subst(t, sizeof t, "View %{skill}", "%{skill}", name, NULL, NULL);
    } else if ((k = bar_at(&hs_army, mx, my)) >= 0)
        bar_status(&hs_army, k, t, sizeof t);
    else if ((k = abar_at(&hs_arts, mx, my)) >= 0)
        abar_status(&hs_arts, k, t, sizeof t);
    if (!t[0])
        strcpy(t, "Hero Screen");
    hs_status(t);
}

enum { HS_CANCEL, HS_PREV, HS_NEXT, HS_DISMISS };

/* Heroes::OpenDialog for hs_hero on the screen open now: HS_*. */
static int hs_loop(void)
{
    FsInput in;
    int result = -1;
    BOOL used;
    fs_set_phase(HS_PHASE_HERO);
    status[0] = 0;
    hs_redraw();
    hs_update_status(fs_mouse_x(), fs_mouse_y());
    fs_flush_input();
    down_button = -1;
    while (result < 0) {
        fs_frame();
        ctx->frames++;
        buttons_update(hs_buttons);
        hs_update_status(fs_mouse_x(), fs_mouse_y());
        while (result < 0 && fs_pop(&in)) {
            WORD x = in.x, y = in.y;
            int k = buttons_input(hs_buttons, 4, &in, &used), s;
            if (in.kind == FS_IN_KEY) {
                UWORD c = in.code & 0x7F;
                if (c == FS_K_ESC || c == FS_K_RETURN || c == FS_K_ENTER)
                    k = HB_EXIT;
                else if (c == FS_K_LEFT && !hs_buttons[HB_PREV].disabled)
                    k = HB_PREV;
                else if (c == FS_K_RIGHT && !hs_buttons[HB_NEXT].disabled)
                    k = HB_NEXT;
            }
            if (k == HB_EXIT)
                result = HS_CANCEL;
            else if (k == HB_PREV)
                result = HS_PREV;
            else if (k == HB_NEXT)
                result = HS_NEXT;
            else if (k == HB_DISMISS) {
                if (message(hs_h()->name, "Are you sure you want to dismiss this Hero?", DLG_YES_NO) == DLG_BUTTON_YES)
                    result = HS_DISMISS;
            } else if (used)
                continue;
            else if ((s = bar_at(&hs_army, x, y)) >= 0 && (in.kind == FS_IN_UP || in.kind == FS_IN_RIGHT)) {
                abar_reset();
                if (bar_input(&hs_army, s, &in, hs_army_changed))
                    hs_army_changed();
            } else if ((s = abar_at(&hs_arts, x, y)) >= 0 && (in.kind == FS_IN_UP || in.kind == FS_IN_RIGHT)) {
                bar_reset();
                if (abar_input(&hs_arts, s, &in)) {
                    abar_draw(&hs_arts);
                    hs_primary(); /* the artifacts' bonuses */
                    hs_indicators();
                } else if (!sel_abar)
                    abar_draw(&hs_arts);
            } else if (in.kind == FS_IN_UP || in.kind == FS_IN_RIGHT) {
                BOOL ok = in.kind == FS_IN_UP;
                Hero *h = hs_h();
                if (in_box(x, y, HS_MORALE_X, HS_MORALE_Y, 35, 26))
                    indicator_popup(hs_hero, FALSE, ok);
                else if (in_box(x, y, HS_LUCK_X, HS_MORALE_Y, 35, 26))
                    indicator_popup(hs_hero, TRUE, ok);
                else if (in_box(x, y, HS_EXP_X, HS_EXP_Y, 35, 36)) {
                    static char title[16], body[96];
                    char v[12];
                    strcpy(title, "Level ");
                    num(title + 6, h->st.level);
                    strcpy(body, "Current experience ");
                    num(v, (LONG)h->st.experience);
                    strcat(body, v);
                    strcat(body, ".\n Next level ");
                    num(v, (LONG)hero_exp_for_level(hero_level_for_exp(h->st.experience)));
                    strcat(body, v);
                    strcat(body, ".");
                    message(title, body, ok ? DLG_OK : DLG_NO_BUTTONS);
                } else if (in_box(x, y, HS_SP_X, HS_SP_Y, 35, 36)) {
                    static char body[300];
                    char p[12], m[12];
                    num(p, h->st.spell_points);
                    num(m, (LONG)herostats_max_spell_points(&h->st));
                    subst(body, sizeof body,
                          "%{name} currently has %{point} spell points out of a maximum of %{max}. The maximum number of spell points is 10 times "
                          "the hero's knowledge. It is occasionally possible for the hero to have more than their maximum spell points via "
                          "special events.",
                          "%{name}", h->name, "%{point}", p);
                    {
                        static char b2[300];
                        subst(b2, sizeof b2, body, "%{max}", m, NULL, NULL);
                        message("Spell Points", b2, ok ? DLG_OK : DLG_NO_BUTTONS);
                    }
                } else if (in_box(x, y, HS_SPREAD_X, HS_FORM_Y, 30, 20)) {
                    if (!ok)
                        tip("Spread Formation", "'Spread' combat formation spreads the hero's units from the top to the bottom of the "
                                                "battlefield, with at least one empty space between each unit.");
                    else if (!ctx->readonly && (h->st.modes & HM_GROUPED)) {
                        h->st.modes &= (uint8_t)~HM_GROUPED;
                        ctx->changed = 1;
                        hs_formation();
                    }
                } else if (in_box(x, y, HS_GROUP_X, HS_FORM_Y, 30, 20)) {
                    if (!ok)
                        tip("Grouped Formation", "'Grouped' combat formation bunches the hero's army together in the center of their "
                                                 "side of the battlefield.");
                    else if (!ctx->readonly && !(h->st.modes & HM_GROUPED)) {
                        h->st.modes |= HM_GROUPED;
                        ctx->changed = 1;
                        hs_formation();
                    }
                } else if (y >= HS_PRIM_Y && y < HS_PRIM_Y + 93 && x >= HS_PRIM_X && (x - HS_PRIM_X) % 88 < 82 && (x - HS_PRIM_X) / 88 < 4)
                    primary_popup(&h->st, (unsigned)((x - HS_PRIM_X) / 88 + 1), ok);
                else if (y >= HS_SEC_Y && y < HS_SEC_Y + 65 && x >= HS_SEC_X && (x - HS_SEC_X) % 80 < 75 &&
                         (s = hs_sec_slot((x - HS_SEC_X) / 80)) >= 0)
                    skill_popup(h->st.sec_skill[s], h->st.sec_level[s], ok);
                else if (!ok && in_box(x, y, HS_PORT_X, HS_PORT_Y, 101, 93))
                    hs_quick_info();
                else if (!ok && button_hit(&hs_buttons[HB_EXIT], x, y))
                    tip(NULL, "Exit Hero Screen");
                else if (ok) { /* a click elsewhere: the selections go */
                    bar_reset();
                    abar_reset();
                }
            }
        }
    }
    bar_reset();
    abar_reset();
    return result;
}

/* Game::OpenHeroesDialog: previous / next through the kingdom's heroes, dismiss. */
static void hs_run(void)
{
    const Hero *h = hs_h();
    int r, k;
    hs_n = kingdom_heroes(W, h->color, hs_list, MAX_HEROES);
    hs_army.x = HS_ARMY_X, hs_army.y = HS_ARMY_Y, hs_army.w = 82, hs_army.h = 93, hs_army.step = 88, hs_army.mini = FALSE;
    hs_arts.x = HS_ART_X, hs_arts.y = HS_ART_Y, hs_arts.w = 64, hs_arts.h = 64, hs_arts.step_x = 79, hs_arts.step_y = 79,
    hs_arts.mini = FALSE;
    hs_open = TRUE;
    for (;;) {
        /* the background: HEROBKG with the good interface's side pieces */
        const SpriteRec *bk = fs_sprite("HEROBKG", 0);
        fs_fill(B, 0, 0, FS_W, FS_H, 0);
        if (bk)
            fs_put(B, bk, 0, 0, FALSE);
        fs_draw(B, "HEROEXTG", 0, 0, 0, FALSE);
        note_fast();
        r = hs_loop();
        for (k = 0; k < hs_n && hs_list[k] != hs_hero; k++)
            ;
        if (r == HS_PREV && hs_n > 1)
            hs_hero = hs_list[(k + hs_n - 1) % hs_n];
        else if (r == HS_NEXT && hs_n > 1)
            hs_hero = hs_list[(k + 1) % hs_n];
        else if (r == HS_DISMISS) {
            sfx_play(M82_KILLFADE, SFX_ANY, SFX_PRI_NORMAL);
            world_dismiss_hero(W, hs_hero);
            ctx->dismissed = 1;
            ctx->changed = 1;
            break;
        } else
            break;
        fs_bank_drop(port_bank(h->portrait)); /* the next hero's portrait instead */
        h = hs_h();
    }
    hs_open = FALSE;
}

/* ---------------------------------------------------------------- the heroes' meeting (Heroes::MeetingDialog) */

static int mt_hero[2];
static Bar mt_army[2];
static ArtBar mt_arts[2];
static BOOL mt_open;
static const Button mt_exit = { "SWAPBTN", 0, 1, 280, 428, 0 };
/* the window's own arrows (fheroes2 puts its made buttons there): army, artifacts; to the
 * right hero (top), to the left (bottom) */
static const FsRect mt_arrow[2][2] = { { { 297, 270, 341, 287 }, { 297, 290, 341, 307 } },
                                       { { 297, 364, 341, 381 }, { 297, 384, 341, 401 } } };

static void mt_primary(int side)
{
    const HeroStats *st = &W->heroes[mt_hero[side]].st;
    unsigned ps;
    /* MeetingPrimarySkillsBar: the values 70 pixels off the window's icons */
    for (ps = PS_ATTACK; ps <= PS_KNOWLEDGE; ps++) {
        WORD x = (WORD)(side ? 389 : 216), y = (WORD)(51 + (ps - 1) * 33);
        char v[8];
        WORD cx = (WORD)(x + (34 + (side ? -70 : 70)) / 2); /* text at pos.x + (pos.width + toff.x - width) / 2 */
        num(v, primary_value(st, ps));
        restore((WORD)(cx - 12), (WORD)(y + 10), 24, SMALL_LINE + 1); /* three digits: clear of the names */
        text_c((WORD)(cx - 12), 24, (WORD)(y + 34 - 25 + 2), v, UI_FONT_SMALL, UI_TEXT_WHITE);
    }
}

static void mt_secondary(int side)
{
    const HeroStats *st = &W->heroes[mt_hero[side]].st;
    int i, n = 0;
    for (i = 0; i < HERO_SEC_SKILLS; i++) {
        unsigned sk = st->sec_skill[i], lv = st->sec_level[i];
        WORD x = (WORD)((side ? 353 : 22) + n * 33), y = 199;
        char v[4];
        if (sk == SK_NONE || lv == SKL_NONE)
            continue;
        put("MINISS", sk - 1, (WORD)(x + 1), (WORD)(y + 1));
        v[0] = (char)('0' + lv), v[1] = 0;
        fs_text(C, (WORD)(x + 34 - (WORD)text_width(v, UI_FONT_SMALL) - 3), (WORD)(y + 34 - SMALL_LINE + 2), v, UI_FONT_SMALL,
                UI_TEXT_WHITE);
        n++;
    }
}

static int mt_sec_slot(int side, int k)
{
    const HeroStats *st = &W->heroes[mt_hero[side]].st;
    int i, n = 0;
    for (i = 0; i < HERO_SEC_SKILLS; i++)
        if (st->sec_skill[i] != SK_NONE && st->sec_level[i] != SKL_NONE && n++ == k)
            return i;
    return -1;
}

static void mt_indicators(void)
{
    int s;
    for (s = 0; s < 2; s++) {
        WORD x = (WORD)(s ? 571 : 34);
        indicator_draw(x, 72 + 26 / 3, mt_hero[s], FALSE);
        indicator_draw(x, 72 + 93 - 26 * 4 / 3, mt_hero[s], TRUE);
    }
}

static void mt_redraw(void)
{
    char t[64], lv[8];
    int s;
    restore(0, 0, FS_W, FS_H);
    strcpy(t, W->heroes[mt_hero[0]].name);
    strcat(t, " meets ");
    strcat(t, W->heroes[mt_hero[1]].name);
    text_c(0, FS_W, 29, t, UI_FONT_NORMAL, UI_TEXT_WHITE);
    for (s = 0; s < 2; s++) {
        const Hero *h = &W->heroes[mt_hero[s]];
        strcpy(t, "Level ");
        num(lv, h->st.level);
        strcat(t, lv);
        text_c((WORD)((s ? 495 : 143) - 50), 100, 52, t, UI_FONT_SMALL, UI_TEXT_WHITE);
        put(port_bank(h->portrait), 0, (WORD)(s ? 445 : 93), 72);
        mt_primary(s);
        mt_secondary(s);
        bar_draw(&mt_army[s]);
        abar_draw(&mt_arts[s]);
    }
    /* RedrawPrimarySkillInfo: the names in the middle */
    text_c(270, 100, 62, primary_string(PS_ATTACK), UI_FONT_SMALL, UI_TEXT_WHITE);
    text_c(270, 100, 95, primary_string(PS_DEFENSE), UI_FONT_SMALL, UI_TEXT_WHITE);
    text_c(270, 100, 128, primary_string(PS_POWER), UI_FONT_SMALL, UI_TEXT_WHITE);
    text_c(270, 100, 161, primary_string(PS_KNOWLEDGE), UI_FONT_SMALL, UI_TEXT_WHITE);
    mt_indicators();
    button_draw(&mt_exit, FALSE);
}

static void mt_changed(void)
{
    int s;
    for (s = 0; s < 2; s++)
        bar_draw(&mt_army[s]);
    mt_indicators();
}

static void mt_arts_changed(void)
{
    int s;
    if (bag_assemble(&W->heroes[mt_hero[0]].st) | bag_assemble(&W->heroes[mt_hero[1]].st))
        message(artifact_string(ART_BATTLE_GARB), "The three Anduran artifacts magically combine into one.", DLG_OK);
    for (s = 0; s < 2; s++) {
        abar_draw(&mt_arts[s]);
        mt_primary(s);
    }
    mt_indicators();
}

static void mt_loop(void)
{
    FsInput in;
    BOOL done = FALSE;
    int s, k;
    fs_set_phase(HS_PHASE_MEETING);
    mt_redraw();
    fs_flush_input();
    while (!done) {
        WORD mx, my;
        fs_frame();
        ctx->frames++;
        mx = fs_mouse_x(), my = fs_mouse_y();
        {
            BOOL held = fs_lmb() && button_hit(&mt_exit, mx, my);
            if (held != down_shown && down_button == 0) {
                down_shown = held;
                button_draw(&mt_exit, held);
            }
        }
        while (!done && fs_pop(&in)) {
            WORD x = in.x, y = in.y;
            BOOL hit = FALSE;
            if (in.kind == FS_IN_KEY) {
                UWORD c = in.code & 0x7F;
                if (c == FS_K_ESC || c == FS_K_RETURN || c == FS_K_ENTER)
                    done = TRUE;
                continue;
            }
            if (in.kind == FS_IN_DOWN && button_hit(&mt_exit, x, y)) {
                down_button = 0, down_shown = TRUE;
                button_draw(&mt_exit, TRUE);
                continue;
            }
            if (in.kind == FS_IN_UP && down_button == 0) {
                down_button = -1, down_shown = FALSE;
                button_draw(&mt_exit, FALSE);
                if (button_hit(&mt_exit, x, y))
                    done = TRUE;
                continue;
            }
            if (in.kind != FS_IN_UP && in.kind != FS_IN_RIGHT)
                continue;
            for (s = 0; s < 2 && !hit; s++) {
                if ((k = bar_at(&mt_army[s], x, y)) >= 0) {
                    hit = TRUE;
                    abar_reset();
                    if (bar_input(&mt_army[s], k, &in, mt_changed))
                        mt_changed();
                } else if ((k = abar_at(&mt_arts[s], x, y)) >= 0) {
                    hit = TRUE;
                    bar_reset();
                    if (abar_input(&mt_arts[s], k, &in))
                        mt_arts_changed();
                } else if (in_box(x, y, (WORD)(s ? 445 : 93), 72, 101, 93)) {
                    hit = TRUE;
                    if (in.kind == FS_IN_RIGHT) {
                        int was = hs_hero;
                        hs_hero = mt_hero[s];
                        hs_quick_info();
                        hs_hero = was;
                    } else { /* Game::OpenHeroesDialog(hero, false, true, disableDismiss = true) */
                        UBYTE nd = ctx->no_dismiss;
                        bar_reset();
                        abar_reset();
                        hs_hero = mt_hero[s];
                        ctx->no_dismiss = 1;
                        hs_run();
                        ctx->no_dismiss = nd;
                        /* the meeting again */
                        fs_put(B, fs_sprite("SWAPWIN", 0), 0, 0, FALSE);
                        fs_set_phase(HS_PHASE_MEETING);
                        mt_redraw();
                    }
                } else if (in_box(x, y, (WORD)(s ? 571 : 34), 72 + 26 / 3, 35, 26)) {
                    hit = TRUE;
                    indicator_popup(mt_hero[s], FALSE, in.kind == FS_IN_UP);
                } else if (in_box(x, y, (WORD)(s ? 571 : 34), 72 + 93 - 26 * 4 / 3, 35, 26)) {
                    hit = TRUE;
                    indicator_popup(mt_hero[s], TRUE, in.kind == FS_IN_UP);
                } else if (y >= 199 && y < 233 && x >= (s ? 353 : 22) && x < (s ? 353 : 22) + 8 * 33) {
                    int i = mt_sec_slot(s, (x - (s ? 353 : 22)) / 33);
                    hit = TRUE;
                    if (i >= 0)
                        skill_popup(W->heroes[mt_hero[s]].st.sec_skill[i], W->heroes[mt_hero[s]].st.sec_level[i], in.kind == FS_IN_UP);
                } else if (x >= (s ? 389 : 216) && x < (s ? 389 : 216) + 34 && y >= 51 && y < 51 + 4 * 33) {
                    hit = TRUE;
                    primary_popup(&W->heroes[mt_hero[s]].st, (unsigned)((y - 51) / 33 + 1), in.kind == FS_IN_UP);
                }
            }
            if (hit)
                continue;
            for (k = 0; k < 2; k++) { /* the arrows: k 0 army, 1 artifacts; s 0 to the right hero, 1 to the left */
                for (s = 0; s < 2; s++) {
                    const FsRect *r = &mt_arrow[k][s];
                    if (!in_box(x, y, r->x0, r->y0, (WORD)(r->x1 - r->x0), (WORD)(r->y1 - r->y0)))
                        continue;
                    if (in.kind == FS_IN_RIGHT) {
                        static char body[96];
                        subst(body, sizeof body, k ? "Move all artifacts from %{from_hero_name} to %{to_hero_name}."
                                                   : "Move army from %{from_hero_name} to %{to_hero_name}.",
                              "%{from_hero_name}", W->heroes[mt_hero[s]].name, "%{to_hero_name}", W->heroes[mt_hero[1 - s]].name);
                        tip(k ? "Artifact Transfer" : "Army Transfer", body);
                    } else if (k == 0) {
                        unsigned keep = sel_bar ? sel_bar->army->t[sel_slot].monster : MON_UNKNOWN;
                        bar_reset();
                        army_move_troops(&W->heroes[mt_hero[1 - s]].st.army, &W->heroes[mt_hero[s]].st.army, keep, 1);
                        ctx->changed = 1;
                        mt_changed();
                    } else {
                        abar_reset();
                        bag_move_all(&W->heroes[mt_hero[s]].st, &W->heroes[mt_hero[1 - s]].st);
                        ctx->changed = 1;
                        mt_arts_changed();
                    }
                    hit = TRUE;
                }
            }
            if (!hit && in.kind == FS_IN_RIGHT && button_hit(&mt_exit, x, y))
                tip("Exit", "Exit this menu.");
            else if (!hit && in.kind == FS_IN_UP) {
                bar_reset();
                abar_reset();
            }
        }
    }
    bar_reset();
    abar_reset();
}

/* ---------------------------------------------------------------- entry */

static BOOL screen_open(HeroScreenCtx *c)
{
    ULONG len;
    UBYTE *rm;
    int i;
    ctx = c;
    W = c->world;
    c->dismissed = c->changed = 0;
    c->frames = 0;
    c->chip_free_before = AvailMem(MEMF_CHIP);
    fast_low = AvailMem(MEMF_FAST);
    for (i = 0; i < 256; i++)
        remap[i] = (UBYTE)i;
    if ((rm = load_data(c->dir, "remap.bin", &len, MEMF_ANY))) {
        if (len == 256)
            CopyMem(rm, remap, 256);
        FreeVec(rm);
    }
    if (!fs_open(c->dir, c->palette, c->pointer)) {
        Printf("hero screen: not enough memory (chip %ld KB free, largest %ld KB)\n", AvailMem(MEMF_CHIP) / 1024,
               AvailMem(MEMF_CHIP | MEMF_LARGEST) / 1024);
        return FALSE;
    }
    if (c->hook)
        fs_set_hook(c->hook, c->hook_user);
    C = fs_comp();
    B = fs_back();
    sel_bar = NULL, sel_slot = -1, sel_abar = NULL, sel_art = -1, down_button = -1;
    c->chip_used = c->chip_free_before - AvailMem(MEMF_CHIP);
    return TRUE;
}

static void screen_close(HeroScreenCtx *c, ULONG fast_before)
{
    note_fast();
    c->fast_used = fast_before > fast_low ? fast_before - fast_low : 0;
    fs_close(c->restore, c->restore_user);
    mon_free();
}

int heroscreen_run(HeroScreenCtx *c)
{
    ULONG t0 = now(), f0 = AvailMem(MEMF_FAST);
    if (c->hero < 0 || c->hero >= c->world->nheroes || c->world->heroes[c->hero].gone || !screen_open(c))
        return -1;
    hs_hero = c->hero;
    c->open_us = us_since(t0);
    hs_run();
    c->hero = hs_hero;
    screen_close(c, f0);
    return 0;
}

int heroscreen_cast_book(HeroScreenCtx *c, const Fog *fog)
{
    ULONG t0 = now(), f0 = AvailMem(MEMF_FAST);
    int sp;
    if (c->hero < 0 || c->hero >= c->world->nheroes || c->world->heroes[c->hero].gone || !screen_open(c))
        return -1;
    c->open_us = us_since(t0);
    cast_hero = c->hero;
    cast_fog = fog;
    fs_set_phase(HS_PHASE_BOOK);
    sp = spell_book(&W->heroes[c->hero].st);
    cast_hero = -1;
    cast_fog = NULL;
    screen_close(c, f0);
    return sp;
}

int heroscreen_meeting(HeroScreenCtx *c, int other)
{
    ULONG t0 = now(), f0 = AvailMem(MEMF_FAST);
    int s;
    if (other < 0 || other >= c->world->nheroes || !screen_open(c))
        return -1;
    mt_hero[0] = c->hero, mt_hero[1] = other;
    for (s = 0; s < 2; s++) {
        mt_army[s].army = &W->heroes[mt_hero[s]].st.army;
        mt_army[s].hero = mt_hero[s];
        mt_army[s].x = (WORD)(s ? 381 : 36), mt_army[s].y = 267, mt_army[s].w = 43, mt_army[s].h = 43, mt_army[s].step = 45;
        mt_army[s].mini = TRUE, mt_army[s].readonly = c->readonly;
        mt_arts[s].st = &W->heroes[mt_hero[s]].st;
        mt_arts[s].x = (WORD)(s ? 367 : 23), mt_arts[s].y = 347, mt_arts[s].w = 34, mt_arts[s].h = 34;
        mt_arts[s].step_x = 36, mt_arts[s].step_y = 36, mt_arts[s].mini = TRUE, mt_arts[s].readonly = c->readonly;
    }
    fs_fill(B, 0, 0, FS_W, FS_H, 0);
    fs_put(B, fs_sprite("SWAPWIN", 0), 0, 0, FALSE);
    c->open_us = us_since(t0);
    mt_open = TRUE;
    mt_loop();
    mt_open = FALSE;
    screen_close(c, f0);
    return 0;
}

/* ---------------------------------------------------------------- positions for test scripts */

static BOOL centre(const Button *b, WORD *x, WORD *y)
{
    *x = (WORD)(b->x + spr_w(b->bank, b->released) / 2);
    *y = (WORD)(b->y + spr_h(b->bank, b->released) / 2);
    return TRUE;
}

BOOL heroscreen_pos(int what, int arg, WORD *x, WORD *y)
{
    switch (what) {
    case HP_EXIT: return mt_open && !hs_open ? centre(&mt_exit, x, y) : centre(&hs_buttons[HB_EXIT], x, y);
    case HP_DISMISS: return centre(&hs_buttons[HB_DISMISS], x, y);
    case HP_PREV: return centre(&hs_buttons[HB_PREV], x, y);
    case HP_NEXT: return centre(&hs_buttons[HB_NEXT], x, y);
    case HP_PRIMARY: *x = (WORD)(HS_PRIM_X + arg * 88 + 41), *y = HS_PRIM_Y + 46; return arg >= 0 && arg < 4;
    case HP_MORALE: *x = HS_MORALE_X + 17, *y = HS_MORALE_Y + 13; return TRUE;
    case HP_LUCK: *x = HS_LUCK_X + 17, *y = HS_MORALE_Y + 13; return TRUE;
    case HP_EXPERIENCE: *x = HS_EXP_X + 17, *y = HS_EXP_Y + 18; return TRUE;
    case HP_SPELL_POINTS: *x = HS_SP_X + 17, *y = HS_SP_Y + 18; return TRUE;
    case HP_SPREAD: *x = HS_SPREAD_X + 15, *y = HS_FORM_Y + 10; return TRUE;
    case HP_GROUPED: *x = HS_GROUP_X + 15, *y = HS_FORM_Y + 10; return TRUE;
    case HP_SECONDARY: *x = (WORD)(HS_SEC_X + arg * 80 + 37), *y = HS_SEC_Y + 32; return arg >= 0 && arg < 8;
    case HP_ARMY:
        if (mt_open && !hs_open) {
            const Bar *b = &mt_army[arg >= 5];
            *x = (WORD)(b->x + (arg % 5) * b->step + b->w / 2), *y = (WORD)(b->y + b->h / 2);
        } else
            *x = (WORD)(HS_ARMY_X + arg * 88 + 41), *y = HS_ARMY_Y + 46;
        return arg >= 0 && arg < 10;
    case HP_ARTIFACT:
        if (mt_open && !hs_open) {
            const ArtBar *b = &mt_arts[arg >= 14];
            int i = arg % 14;
            *x = (WORD)(b->x + (i % 7) * b->step_x + b->w / 2), *y = (WORD)(b->y + (i / 7) * b->step_y + b->h / 2);
        } else
            *x = (WORD)(HS_ART_X + (arg % 7) * 79 + 32), *y = (WORD)(HS_ART_Y + (arg / 7) * 79 + 32);
        return arg >= 0 && arg < 28;
    case HP_PORTRAIT:
        if (mt_open && !hs_open)
            *x = (WORD)((arg ? 445 : 93) + 50), *y = 72 + 46;
        else
            *x = HS_PORT_X + 50, *y = HS_PORT_Y + 46;
        return TRUE;
    case HP_MOVE_ARMY:
    case HP_MOVE_ARTIFACTS: {
        const FsRect *r = &mt_arrow[what == HP_MOVE_ARTIFACTS][arg != 0];
        *x = (WORD)((r->x0 + r->x1) / 2), *y = (WORD)((r->y0 + r->y1) / 2);
        return TRUE;
    }
    case HP_INFO_EXIT: return ai_open && centre(&ai_buttons[0], x, y);
    case HP_INFO_DISMISS: return ai_open && centre(&ai_buttons[1], x, y);
    case HP_INFO_UPGRADE: return ai_open && centre(&ai_buttons[2], x, y);
    case HP_SPLIT_OK: return fs_dialog_button_pos(DLG_BUTTON_OK, x, y);
    case HP_SPLIT_CANCEL: return fs_dialog_button_pos(DLG_BUTTON_CANCEL, x, y);
    case HP_SPLIT_UP:
    case HP_SPLIT_DOWN: {
        const Dialog *d = fs_dialog_open();
        if (!split_open || !d)
            return FALSE;
        *x = (WORD)(d->x + split_open->vx + 62 + 5), *y = (WORD)(d->y + split_open->vy + (what == HP_SPLIT_UP ? 5 : 18));
        return TRUE;
    }
    case HP_SPLIT_SLOTS: {
        const Dialog *d = fs_dialog_open();
        if (!split_open || !d || arg < 2 || arg - 2 >= d->spec->nicons)
            return FALSE;
        *x = (WORD)(d->x + d->icon_x[arg - 2] + d->icon_w[arg - 2] / 2), *y = (WORD)(d->y + d->icon_y[arg - 2] + d->icon_hh[arg - 2] / 2);
        return TRUE;
    }
    case HP_BOOK_CLOSE:
        if (!book_shown)
            return FALSE;
        *x = (WORD)(book.px + 416 + spr_w("BOOK", 5) / 2), *y = (WORD)(book.py + 280 + spr_h("BOOK", 5) / 2);
        return TRUE;
    case HP_BOOK_SPELL:
        if (!book_shown || arg < 0 || arg >= book.nr)
            return FALSE;
        *x = (WORD)(book.rx[arg] + book.rw[arg] / 2), *y = (WORD)(book.ry[arg] + book.rh[arg] / 3);
        return TRUE;
    }
    return FALSE;
}
