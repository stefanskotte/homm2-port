/* The adventure map's right-click windows: see quickinfo.h. Coordinates and steps are
 * fheroes2's (dialog/dialog_quickinfo.cpp, gui/ui_map_interface.cpp, army/army_ui_helper.cpp). */
#include "quickinfo.h"

#include <stdio.h>
#include <string.h>

#include "../common/layout.h"
#include "../game/army.h"
#include "../game/castle.h"
#include "../game/heroinfo.h"
#include "../game/monster.h"
#include "assets.h"
#include "text.h"

#define ICN_FLAG32_BANK 14 /* the map's FLAG32 */
#define ICN_MONS32_BANK 12 /* the map's MONS32 */
#define SMALL_LINE 11      /* the small font's line spacing (dialog.c) */
#define BORDER 16          /* fheroes2::borderWidthPx */

static const SpriteRec *spr(UWORD bank, UWORD index)
{
    LONG id = sprite_id(bank, index);
    return id < 0 ? NULL : &sprites[id];
}

static WORD spr_w(UWORD bank, UWORD index)
{
    const SpriteRec *r = spr(bank, index);
    return r ? (WORD)r->w : 0;
}

static WORD spr_h(UWORD bank, UWORD index)
{
    const SpriteRec *r = spr(bank, index);
    return r ? (WORD)r->h : 0;
}

/* fheroes2::Blit: the sprite's top left at (x, y), its offsets not used. */
static void put(Canvas *cv, UWORD bank, UWORD index, WORD x, WORD y)
{
    canvas_sprite(cv, bank, index, x, y, FALSE);
}

static void text(Canvas *cv, WORD x, WORD y, const char *s)
{
    if (y >= 0 && y + SMALL_LINE <= (WORD)cv->h)
        text_draw(cv->plane, cv->bpr, x, y, s, UI_FONT_SMALL, UI_TEXT_WHITE);
}

static void text_centre(Canvas *cv, WORD x, WORD w, WORD y, const char *s)
{
    text(cv, (WORD)(x + (w - (WORD)text_width(s, UI_FONT_SMALL)) / 2), y, s);
}

void quickinfo_size(int kind, WORD *w, WORD *h)
{
    UWORD bank = kind == QI_CASTLE ? BANK_QWIKTOWN : kind == QI_HERO ? BANK_QWIKHERO : BANK_QWIKINFO;
    *w = spr_w(bank, 0);
    *h = spr_h(bank, 0);
}

/* ---------------------------------------------------------------- the tile */

/* The text wrapped into lines of at most width pixels, '\n' kept (fheroes2 Text, multi-line). */
static int wrap(const char *s, WORD width, char lines[][64], int max)
{
    int n = 0;
    while (n < max) {
        int len = 0, last_space = -1;
        char line[64];
        while (s[len] && s[len] != '\n' && len < 63) {
            line[len] = s[len];
            line[len + 1] = 0;
            if (s[len] == ' ')
                last_space = len;
            if (text_width(line, UI_FONT_SMALL) > (UWORD)width) {
                if (last_space > 0)
                    len = last_space;
                break;
            }
            len++;
        }
        memcpy(lines[n], s, (size_t)len);
        lines[n][len] = 0;
        n++;
        s += len;
        if (*s == ' ')
            s++;
        else if (*s == '\n')
            s++;
        else if (!*s)
            break;
    }
    return n;
}

static void draw_tile(Canvas *cv, WORD x, WORD y, const char *s)
{
    static char lines[10][64];
    WORD bw = spr_w(BANK_QWIKINFO, 0), bh = spr_h(BANK_QWIKINFO, 0), tw = (WORD)(bw - 2 * BORDER), ty;
    int n, i;
    put(cv, BANK_QWIKINFO, 0, x, y);
    n = wrap(s, tw, lines, 10);
    ty = (WORD)(y - 6 + (bh - n * SMALL_LINE) / 2);
    for (i = 0; i < n; i++)
        text_centre(cv, (WORD)(x + 22), tw, (WORD)(ty + i * SMALL_LINE), lines[i]);
}

/* ---------------------------------------------------------------- armies */

/* fheroes2::drawMiniMonsters, not compact. */
static void mini_monsters(Canvas *cv, const Army *a, WORD cx, WORD cy, WORD width, unsigned first, unsigned count, BOOL detailed,
                          BOOL garrison, unsigned guilds)
{
    BOOL rtl = FALSE;
    LONG chunk256; /* width / count in 1/256 pixels (fheroes2: a double) */
    int s;
    if (army_is_empty(a))
        return;
    if (!count) {
        count = army_troop_count(a);
        if (!first)
            rtl = TRUE;
    }
    chunk256 = ((LONG)width << 8) / (LONG)count;
    cx = (WORD)(cx + (chunk256 / 2 >> 8));
    if (!rtl)
        cx = (WORD)(cx + width);
    for (s = 0; s < ARMY_SLOTS && count; s++) {
        const Troop *t = &a->t[rtl ? ARMY_SLOTS - 1 - s : s];
        const SpriteRec *m;
        char num[16];
        WORD px;
        if (!troop_is_valid(t))
            continue;
        if (first) {
            first--;
            continue;
        }
        qinfo_count_text(t->count, detailed, 0, garrison, guilds, num, sizeof num);
        px = (WORD)(rtl ? cx + (chunk256 * (LONG)(count - 1) >> 8) : cx - (chunk256 * (LONG)count >> 8));
        m = spr(ICN_MONS32_BANK, (UWORD)monster_mons32_index(t->monster));
        if (m)
            canvas_blit(cv, m, (WORD)(px - (WORD)m->w / 2 + m->ox + 2), (WORD)(cy + 28 - (WORD)m->h + m->oy));
        text(cv, (WORD)(px - (WORD)text_width(num, UI_FONT_SMALL) / 2), (WORD)(cy + 29), num);
        count--;
    }
}

/* Army::drawMultipleMonsterLines, not compact. */
static void monster_lines(Canvas *cv, const Army *a, WORD x, WORD y, WORD lw, BOOL detailed, BOOL garrison, unsigned guilds)
{
    unsigned n = army_troop_count(a);
    WORD ox = (WORD)(lw / 6), oy = 49;
    if (!n)
        return;
    if (n < 3)
        mini_monsters(cv, a, (WORD)(x + ox), (WORD)(y + oy / 2 + 1), (WORD)(lw * 2 / 3), 0, 0, detailed, garrison, guilds);
    else {
        mini_monsters(cv, a, (WORD)(x + ox), y, (WORD)(lw * 2 / 3), 0, 2, detailed, garrison, guilds);
        mini_monsters(cv, a, x, (WORD)(y + oy), n - 2 == 2 ? (WORD)(lw * 2 / 3) : lw, 2, n - 2, detailed, garrison, guilds);
    }
}

/* ---------------------------------------------------------------- the castle */

static UWORD left_flag(uint8_t colour) /* getCastleLeftFlagIcnIndex */
{
    return colour < 6 ? (UWORD)(colour * 2) : 12;
}

static void draw_castle(Canvas *cv, WORD x, WORD y, const World *w, uint8_t viewer, int ci)
{
    const Castle *c = &w->castles[ci];
    WORD cx = (WORD)(x + 22), cy = (WORD)(y + 9), cw = 192, dx, dy, iw = spr_w(BANK_LOCATORS, 23), ih = spr_h(BANK_LOCATORS, 23);
    BOOL detailed = qinfo_castle_detailed(w, viewer, ci) != 0;
    unsigned guilds = qinfo_thieves_guilds(w, viewer);
    UWORD fl = left_flag(c->color);
    put(cv, BANK_QWIKTOWN, 0, x, y);
    text_centre(cv, cx, cw, (WORD)(cy + 3), c->name);
    dx = (WORD)(cx + (cw - iw) / 2);
    dy = (WORD)(cy + 3 + 10);
    put(cv, BANK_LOCATORS, 23, dx, dy);
    put(cv, BANK_LOCATORS, (UWORD)((c->race < 6 ? c->race : 0) + (castle_is_castle(c) ? 9 : 15)), (WORD)(dx + 4), (WORD)(dy + 4)); /* drawCastleIcon */
    put(cv, ICN_FLAG32_BANK, fl, (WORD)(dx - 5 - spr_w(ICN_FLAG32_BANK, fl)), (WORD)(dy + 4));
    put(cv, ICN_FLAG32_BANK, (UWORD)(fl + 1), (WORD)(dx + 5 + iw), (WORD)(dy + 4));
    dy = (WORD)(dy + ih + 2);
    text_centre(cv, cx, cw, dy, "Defenders:");
    if (detailed || guilds > 0) {
        if (!army_is_empty(&c->army))
            monster_lines(cv, &c->army, (WORD)(cx - 1), (WORD)(dy + 21), 192, detailed, TRUE, guilds);
        else
            text_centre(cv, cx, cw, (WORD)(dy + 47), "None");
    } else
        text_centre(cv, cx, cw, (WORD)(dy + 47), "Unknown");
}

/* ---------------------------------------------------------------- the hero */

static void draw_hero(Canvas *cv, WORD x, WORD y, const World *w, uint8_t viewer, int hi)
{
    const Hero *h = &w->heroes[hi];
    WORD cx = (WORD)(x + 28), cy = (WORD)(y + 10), cw = 146, fh = spr_h(BANK_LOCATORS, 22), dy;
    BOOL full = qinfo_hero_full(w, viewer, hi) != 0, neutral = h->color >= 6;
    char b[48];
    put(cv, BANK_QWIKHERO, 0, x, y);
    if (full)
        snprintf(b, sizeof b, "%s (Level %u)", h->name, (unsigned)h->st.level);
    else
        snprintf(b, sizeof b, "%s", h->name);
    text_centre(cv, cx, cw, (WORD)(cy + 2), b);
    {
        UWORD pi = (UWORD)PORTRAIT_INDEX(h->portrait);
        if (spr(BANK_MINIPORT, pi)) {
            put(cv, BANK_LOCATORS, 22, (WORD)(cx + (cw - spr_w(BANK_LOCATORS, 22)) / 2), (WORD)(cy + 12));
            put(cv, BANK_MINIPORT, pi, (WORD)(cx + (cw - spr_w(BANK_MINIPORT, pi)) / 2), (WORD)(cy + 16));
        }
    }
    if (full) {
        int luck = hero_luck_mods(w, hi, NULL, 0), morale = hero_morale_mods(w, hi, NULL, 0), n;
        UWORD li = (UWORD)(luck < 0 ? 0 : luck > 0 ? 1 : 2), mi = (UWORD)(morale < 0 ? 3 : morale > 0 ? 4 : 5);
        n = luck ? (luck < 0 ? -luck : luck) : 1;
        for (dy = (WORD)(cy + (n == 1 ? 20 : 13)); n-- > 0; dy = (WORD)(dy + spr_h(BANK_MINILKMR, li) - 1))
            put(cv, BANK_MINILKMR, li, (WORD)(cx + 120), dy);
        n = morale ? (morale < 0 ? -morale : morale) : 1;
        for (dy = (WORD)(cy + (n == 1 ? 20 : 13)); n-- > 0; dy = (WORD)(dy + spr_h(BANK_MINILKMR, mi) - 1))
            put(cv, BANK_MINILKMR, mi, (WORD)(cx + 10), dy);
    }
    dy = (WORD)(cy + 13);
    if (!neutral) {
        UWORD fl = left_flag(h->color);
        put(cv, ICN_FLAG32_BANK, fl, (WORD)(cx + (cw - 40) / 2 - spr_w(ICN_FLAG32_BANK, fl)), dy);
        put(cv, ICN_FLAG32_BANK, (UWORD)(fl + 1), (WORD)(cx + (cw + 40) / 2), dy);
    }
    if (full) {
        static const char *const labels[6] = { "Attack:", "Defense:", "Spell Power:", "Knowledge:", "Spell Points:", "Move Points:" };
        int k;
        dy = (WORD)(dy + fh);
        for (k = 0; k < 6; k++, dy = (WORD)(dy + 11)) {
            if (k < 4)
                snprintf(b, sizeof b, "%d", primary_value(&h->st, (unsigned)(PS_ATTACK + k)));
            else if (k == 4)
                snprintf(b, sizeof b, "%u/%u", (unsigned)h->st.spell_points, herostats_max_spell_points(&h->st));
            else
                snprintf(b, sizeof b, "%lu/%lu", (unsigned long)h->move_points, (unsigned long)world_max_move_points(w, h));
            text(cv, (WORD)(cx + 10), dy, labels[k]);
            text(cv, (WORD)(cx + 10 + 89), dy, b);
        }
        mini_monsters(cv, &h->st.army, (WORD)(cx - 7), (WORD)(cy + 118), 160, 0, 0, TRUE, FALSE, 0); /* drawSingleDetailedMonsterLine */
    } else
        monster_lines(cv, &h->st.army, (WORD)(cx - 6), (WORD)(cy + 60), 160, FALSE, FALSE, 0);
}

void quickinfo_draw(Canvas *cv, WORD x, WORD y, const World *w, uint8_t viewer, const QInfo *q)
{
    if (q->kind == QI_CASTLE)
        draw_castle(cv, x, y, w, viewer, q->index);
    else if (q->kind == QI_HERO)
        draw_hero(cv, x, y, w, viewer, q->index);
    else
        draw_tile(cv, x, y, q->text);
}
