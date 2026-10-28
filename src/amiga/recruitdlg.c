/* The recruit dialog (see recruitdlg.h): castlescreen.c's rec_render and recruit_dialog, taken
 * out so the adventure map's dwellings show the same window. */
#include "recruitdlg.h"

#include <exec/memory.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "../game/kingdom.h"
#include "../game/monster.h"
#include "text.h"

/* Positions in RECRBKG's own coordinates (its image is drawn REC_IX pixels into the window). */
static const struct {
    WORD x, y;
    UBYTE icn; /* RECRUIT.ICN released image; pressed is the next */
} buttons[5] = { { 208, 156, 0 }, { 208, 169, 2 }, { 229, 156, 4 }, { 34, 249, 8 }, { 187, 249, 6 } };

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

static void put(const FsSurf *s, RecSprite spr, const char *bank, unsigned index, WORD x, WORD y)
{
    fs_put(s, spr(bank, index), x, y, FALSE);
}

static void centre(const FsSurf *s, WORD cx, WORD y, const char *t, int font)
{
    fs_text(s, (WORD)(cx - (WORD)text_width(t, font) / 2), y, t, font, UI_TEXT_WHITE);
}

/* A resource icon standing on line iy, centred at cx. */
static void res_icon(const FsSurf *s, RecSprite spr, unsigned icon, WORD cx, WORD iy)
{
    const SpriteRec *r = spr("RESOURCE", icon);
    if (r)
        fs_put(s, r, (WORD)(REC_IX + cx - (WORD)r->w / 2), (WORD)(iy - (WORD)r->h), FALSE);
}

/* RedrawResourceInfo: the icon with an amount under it. */
static void res_info(const FsSurf *s, RecSprite spr, unsigned icon, LONG v, WORD cx, WORD iy, WORD ty)
{
    char n[16];
    res_icon(s, spr, icon, cx, iy);
    num(n, v);
    centre(s, (WORD)(REC_IX + cx), ty, n, UI_FONT_SMALL);
}

static const char *portrait(unsigned m)
{
    static char n[10];
    strcpy(n, "MONH0000");
    n[6] = (char)('0' + (m - 1) / 10 % 10);
    n[7] = (char)('0' + (m - 1) % 10);
    return n;
}

void recruit_render(const FsSurf *s, RecSprite spr, unsigned mon, ULONG avail, ULONG count, const LONG *funds, int pressed)
{
    const MonsterInfo *mi = monster_info(mon);
    const SpriteRec *p = spr(portrait(mon), 0);
    char t[64];
    int b, extra = mi->res != RES_NONE ? mi->res : 0;
    static const UBYTE res_icn[7] = { 6, 0, 1, 2, 3, 4, 5 }; /* RES_* -> RESOURCE.ICN */
    put(s, spr, "RECRBKG", 0, REC_IX, 0);
    strcpy(t, "Recruit ");
    strncat(t, mi->plural, sizeof t - 9);
    fs_text_centre(s, REC_IX, 320, 20, t, UI_FONT_NORMAL, UI_TEXT_YELLOW);
    /* TODO: fheroes2 shows the monster's battle sprite (its static frame) here */
    if (p) {
        /* the portrait stays in its frame: a view of the window from (REC_IX + 32, 36), 96 x 108 */
        FsSurf c = *s;
        c.base = fs_at(s, REC_IX + 32, 36);
        c.w = 96, c.h = 108;
        fs_put(&c, p, (WORD)(8 + p->ox), p->oy, FALSE);
    }
    strcpy(t, "Available: ");
    num(t + strlen(t), (LONG)avail);
    centre(s, REC_IX + 80, 146, t, UI_FONT_SMALL);
    /* cost per troop, in the box at 138..270 x 54..120 */
    if (extra) {
        res_info(s, spr, res_icn[0], mi->gold, 172, 100, 103);
        res_info(s, spr, res_icn[extra], mi->res_amount, 238, 100, 103);
    } else
        res_info(s, spr, res_icn[0], mi->gold, 204, 100, 103);
    fs_text(s, (WORD)(REC_IX + 128 - (WORD)text_width("Number to buy:", UI_FONT_SMALL)), 163, "Number to buy:", UI_FONT_SMALL,
            UI_TEXT_WHITE);
    num(t, (LONG)count);
    centre(s, REC_IX + 168, 160, t, UI_FONT_NORMAL);
    /* the total and what is left of the funds */
    {
        char a[40];
        num(a, (LONG)(mi->gold * count));
        strcat(a, " (");
        num(a + strlen(a), funds[RS_GOLD] - (LONG)(mi->gold * count));
        strcat(a, ")");
        if (extra) {
            int rs = extra - 1; /* RES_WOOD.. = RS_WOOD + 1.. */
            res_icon(s, spr, res_icn[0], 120, 222);
            centre(s, REC_IX + 120, 226, a, UI_FONT_SMALL);
            num(a, (LONG)(mi->res_amount * count));
            strcat(a, " (");
            num(a + strlen(a), funds[rs] - (LONG)(mi->res_amount * count));
            strcat(a, ")");
            res_icon(s, spr, res_icn[extra], 210, 222);
            centre(s, REC_IX + 210, 226, a, UI_FONT_SMALL);
        } else {
            res_icon(s, spr, res_icn[0], 160, 222);
            centre(s, REC_IX + 160, 226, a, UI_FONT_SMALL);
        }
    }
    for (b = 0; b < 5; b++)
        put(s, spr, "RECRUIT", (unsigned)(buttons[b].icn + (b == pressed)), (WORD)(REC_IX + buttons[b].x), buttons[b].y);
}

void recruit_button_rect(RecSprite spr, int b, WORD *x, WORD *y, WORD *w, WORD *h)
{
    const SpriteRec *s = spr("RECRUIT", buttons[b].icn);
    *x = (WORD)(REC_IX + buttons[b].x);
    *y = buttons[b].y;
    *w = s ? (WORD)s->w : 20;
    *h = s ? (WORD)s->h : 10;
}

int recruit_button_at(RecSprite spr, WORD x, WORD y)
{
    int b;
    for (b = 0; b < 5; b++) {
        WORD bx, by, bw, bh;
        recruit_button_rect(spr, b, &bx, &by, &bw, &bh);
        if (x >= bx && x < bx + bw && y >= by && y < by + bh)
            return b;
    }
    return -1;
}

/* kind: FS_IN_* (castlescreen.h's CS_IN_* have the same values) */
int recruit_input(RecSprite spr, int kind, UWORD code, WORD x, WORD y, ULONG *count, ULONG max, int *pressed)
{
    int b = recruit_button_at(spr, x, y), r = 0;
    if (kind == FS_IN_DOWN && b >= 0)
        *pressed = b;
    else if (kind == FS_IN_UP) {
        if (b >= 0 && b == *pressed) {
            switch (b) {
            case REC_UP: if (*count < max) ++*count; break;
            case REC_DOWN: if (*count > 0) --*count; break;
            case REC_MAX: *count = max; break;
            case REC_OK: if (*count) r = 1; break;
            default: r = -1; break;
            }
        }
        *pressed = -1;
    } else if (kind == FS_IN_KEY) {
        switch (code & 0x7F) {
        case FS_K_UP: if (*count < max) ++*count; break;
        case FS_K_DOWN: if (*count > 0) --*count; break;
        case FS_K_RETURN: case FS_K_ENTER: if (*count) r = 1; break;
        case FS_K_ESC: r = -1; break;
        }
    }
    return r;
}

/* ---------------------------------------------------------------- on the full screen */

static const SpriteRec *fs_spr(const char *bank, unsigned index) { return fs_sprite(bank, index); }

/* rows of the window <-> the composite (8 planes of REC_W / 8 bytes each) */
static void window_copy(UBYTE *win, BOOL to_comp)
{
    FsSurf *c = fs_comp();
    int row, p;
#ifdef H2_RTG /* chunky: a row of REC_W bytes */
    for (row = 0, p = 0; row < REC_H; row++) {
        UBYTE *w = win + (ULONG)row * REC_W, *d = fs_at(c, REC_X, (WORD)(REC_Y + row));
        if (to_comp)
            CopyMem(w, d, REC_W);
        else
            CopyMem(d, w, REC_W);
    }
    (void)p;
#else
    for (row = 0; row < REC_H; row++)
        for (p = 0; p < 8; p++) {
            UBYTE *w = win + (ULONG)row * REC_W + p * (REC_W / 8);
            UBYTE *d = c->base + (ULONG)(REC_Y + row) * c->prow * 8 + p * c->prow + REC_X / 8;
            if (to_comp)
                CopyMem(w, d, REC_W / 8);
            else
                CopyMem(d, w, REC_W / 8);
        }
#endif
    if (to_comp)
        fs_mark(REC_X, REC_Y, REC_W, REC_H);
}

ULONG recruit_fs(unsigned mon, ULONG avail, ULONG max, const LONG *funds, int ph)
{
    FsSurf w;
    UBYTE *under;
    ULONG count = max, bytes = (ULONG)REC_W * REC_H; /* 8 planes of REC_W / 8 bytes per row */
    int pressed = -1, r = 0, was = fs_phase();
    BOOL dirty = TRUE;
    FsInput in;
    if (!monster_is_valid(mon))
        return 0;
    w.prow = REC_W / 8, w.w = REC_W, w.h = REC_H;
    if (!(w.mem = AllocVec(bytes + 64, MEMF_ANY | MEMF_CLEAR)))
        return 0;
    w.base = w.mem + 32;
    if (!(under = AllocVec(bytes, MEMF_ANY))) {
        FreeVec(w.mem);
        return 0;
    }
    window_copy(under, FALSE); /* what the window covers: drawn on, and put back after */
    fs_set_phase(ph);
    fs_flush_input();
    while (!r) {
        if (dirty) {
            CopyMem(under, w.base, bytes);
            recruit_render(&w, fs_spr, mon, avail, count, funds, pressed);
            window_copy(w.base, TRUE);
            dirty = FALSE;
        }
        fs_frame();
        while (!r && fs_pop(&in)) {
            ULONG was_count = count;
            int was_pressed = pressed;
            r = recruit_input(fs_spr, in.kind, in.code, (WORD)(in.x - REC_X), (WORD)(in.y - REC_Y), &count, max, &pressed);
            dirty |= count != was_count || pressed != was_pressed;
        }
    }
    window_copy(under, TRUE); /* the screen below again */
    FreeVec(under);
    FreeVec(w.mem);
    fs_bank_drop("RECRBKG");
    fs_set_phase(was);
    fs_flush_input();
    return r > 0 ? count : 0;
}

void recruit_fs_pos(int b, WORD *x, WORD *y)
{
    WORD bx, by, bw, bh;
    recruit_button_rect(fs_spr, b, &bx, &by, &bw, &bh);
    *x = (WORD)(REC_X + bx + bw / 2);
    *y = (WORD)(REC_Y + by + bh / 2);
}
