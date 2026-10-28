#include "panellist.h"

#include <exec/memory.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "assets.h"
#include "dialog.h"
#include "display.h"
#include "text.h"

#define LIST_X 176 /* panel picture coordinates of the hero column (src/conv/ui.c icons()) */
#define LIST_Y 32
#define CASTLE_DX 72
#define SLOT_H 32
#define COL_W 64
#define ITEM_DX 5 /* items sit 5 pixels into their slots */
#define MARK_W 56
#define MARK_H 32

static Canvas cv;   /* the panel, as a canvas */
static UBYTE *save; /* the two columns as the converter left them: 8 planes */
static UWORD save_bpr, save_h;
/* The list is drawn into fcv, a fast RAM copy of the two columns (the save layout, the
 * panel's coordinates less LX, LIST_Y), and only the bytes that changed go to the panel's
 * chip RAM (shown: what is there). Byte-wise read-modify-writes in chip RAM cost about 2 us
 * each on the 68030. */
#define LX (UI_PANEL_PLANE_X + LIST_X)
static Canvas fcv;
static UBYTE *shown;
static BOOL shown_ok; /* FALSE: the panel may have been drawn over, write all */
/* Per hero slot its picture without the movement and spell point bars (the background, the bars'
 * frame, the portrait): a walking hero's bar shrinks at every tile, and only the bars are drawn
 * again on it. The bars lie beside the portrait (x 0..6 and 40..46, the portrait 8..37). */
#define BASE_BYTES (8 * SLOT_H * (COL_W / 8))
static UBYTE *base;
static WORD base_port[LIST_SLOTS]; /* the portrait base holds, -1: none */

void panellist_invalidate(void)
{
    shown_ok = FALSE;
}

#ifdef H2_RTG
/* RTG: the panel is chunky in fast RAM (planes[0], bpr pixels per row). save: the two columns as
 * the converter left them, then fcv's pixels (save_bpr pixels per row); restore() and flush()
 * take byte columns of 8 pixels as on AGA, flush() copies to the panel and tells scroll.c. */
BOOL panellist_init(UBYTE *const planes[8], UWORD bpr, UWORD height)
{
    int p;
    UWORD y;
    for (p = 0; p < 8; p++)
        cv.plane[p] = planes[0];
    cv.bpr = bpr;
    cv.w = bpr;
    cv.h = height;
    save_bpr = (CASTLE_DX + COL_W) + 8;
    save_h = LIST_SLOTS * SLOT_H;
    if (!(save = AllocVec((ULONG)save_bpr * save_h * 2 + (ULONG)BASE_BYTES * LIST_SLOTS, MEMF_ANY)))
        return FALSE;
    base = save + (ULONG)save_bpr * save_h * 2;
    for (p = 0; p < LIST_SLOTS; p++)
        base_port[p] = -1;
    for (y = 0; y < save_h; y++)
        CopyMem(planes[0] + (ULONG)(LIST_Y + y) * bpr + LX, save + (ULONG)y * save_bpr, save_bpr);
    shown = save + (ULONG)save_bpr * save_h;
    CopyMem(save, shown, (ULONG)save_bpr * save_h);
    for (p = 0; p < 8; p++)
        fcv.plane[p] = shown;
    fcv.bpr = save_bpr;
    fcv.w = save_bpr;
    fcv.h = save_h;
    fcv.mem = NULL;
    shown_ok = FALSE;
    return TRUE;
}
#else
BOOL panellist_init(UBYTE *const planes[8], UWORD bpr, UWORD height)
{
    int p;
    UWORD y;
    for (p = 0; p < 8; p++)
        cv.plane[p] = planes[p];
    cv.bpr = bpr;
    cv.w = (UWORD)(bpr * 8);
    cv.h = height;
    save_bpr = (CASTLE_DX + COL_W) / 8 + 1;
    save_h = LIST_SLOTS * SLOT_H;
    if (!(save = AllocVec((ULONG)save_bpr * save_h * 8 * 3 + (ULONG)BASE_BYTES * LIST_SLOTS, MEMF_ANY)))
        return FALSE;
    base = save + (ULONG)save_bpr * save_h * 8 * 3;
    for (p = 0; p < LIST_SLOTS; p++)
        base_port[p] = -1;
    for (p = 0; p < 8; p++)
        for (y = 0; y < save_h; y++)
            CopyMem(planes[p] + (ULONG)(LIST_Y + y) * bpr + LX / 8, save + ((ULONG)p * save_h + y) * save_bpr, save_bpr);
    shown = save + (ULONG)save_bpr * save_h * 8;
    CopyMem(save, shown, (ULONG)save_bpr * save_h * 8);
    for (p = 0; p < 8; p++)
        fcv.plane[p] = shown + (ULONG)save_bpr * save_h * 8 + (ULONG)p * save_h * save_bpr;
    fcv.bpr = save_bpr;
    fcv.w = (UWORD)(save_bpr * 8);
    fcv.h = save_h;
    fcv.mem = NULL;
    shown_ok = FALSE;
    return TRUE;
}

#endif

void panellist_free(void)
{
    FreeVec(save);
    save = NULL;
}

/* The palette entry closest to fheroes2's marker colour (0xA0, 0xE0, 0xE0). */
static UBYTE marker_colour(void)
{
    static UBYTE known[3], kc;
    static BOOL have;
    UWORD i;
    ULONG best = 0xFFFFFFFFUL;
    UBYTE c = 0;
    if (have && !memcmp(known, pal + 18 * 3, 3)) /* (the palette does not change: once) */
        return kc;
#ifdef H2_RTG /* the original palette, but its cycling entries */
    for (i = 0; i < 256; i++) {
        LONG r = pal[i * 3] - 0xA0, g = pal[i * 3 + 1] - 0xE0, b = pal[i * 3 + 2] - 0xE0;
        if ((i >= 214 && i < 222) || (i >= 231 && i < 236) || (i >= 238 && i < 242))
            continue;
#else
    for (i = 18; i < 120; i++) {
        LONG r = pal[i * 3] - 0xA0, g = pal[i * 3 + 1] - 0xE0, b = pal[i * 3 + 2] - 0xE0;
#endif
        ULONG d = (ULONG)(r * r + g * g + b * b);
        if (d < best)
            best = d, c = (UBYTE)i;
    }
    memcpy(known, pal + 18 * 3, 3);
    kc = c;
    have = TRUE;
    return c;
}

/* fheroes2 IconsPanel's marker: a one pixel frame around the slot. */
static void marker(WORD x, WORD y)
{
    UBYTE c = marker_colour();
    x -= LX, y -= LIST_Y;
    rect_fill(fcv.plane, fcv.bpr, x, y, MARK_W, 1, c);
    rect_fill(fcv.plane, fcv.bpr, x, (WORD)(y + MARK_H - 1), MARK_W, 1, c);
    rect_fill(fcv.plane, fcv.bpr, x, y, 1, MARK_H, c);
    rect_fill(fcv.plane, fcv.bpr, (WORD)(x + MARK_W - 1), y, 1, MARK_H, c);
}

#ifdef H2_RTG
static void restore(UWORD b0, UWORD nb, UWORD y0, UWORD h)
{
    UWORD y;
    for (y = y0; y < y0 + h; y++)
        CopyMem(save + (ULONG)y * save_bpr + b0 * 8, fcv.plane[0] + (ULONG)y * save_bpr + b0 * 8, (ULONG)nb * 8);
}

static void flush(UWORD b0, UWORD nb, UWORD y0, UWORD h)
{
    UWORD y;
    for (y = y0; y < y0 + h; y++)
        CopyMem(fcv.plane[0] + (ULONG)y * save_bpr + b0 * 8, cv.plane[0] + (ULONG)(LIST_Y + y) * cv.bpr + LX + b0 * 8, (ULONG)nb * 8);
    panel_changed(cv.plane[0], (WORD)(LX + b0 * 8), (WORD)(LIST_Y + y0), (WORD)(nb * 8), (WORD)h);
}

static void keep_base(int i, BOOL save_it)
{
    UBYTE *b = base + (ULONG)i * BASE_BYTES;
    UWORD y;
    for (y = (UWORD)(i * SLOT_H); y < (UWORD)(i * SLOT_H + SLOT_H); y++, b += COL_W) {
        UBYTE *t = fcv.plane[0] + (ULONG)y * save_bpr;
        if (save_it)
            CopyMem(t, b, COL_W);
        else
            CopyMem(b, t, COL_W);
    }
}
#else
/* Bytes b0..b0+nb of rows y0..y0+h of fcv: as the converter left them, and to the panel
 * where they changed (all when !shown_ok). */
static void restore(UWORD b0, UWORD nb, UWORD y0, UWORD h)
{
    int p;
    UWORD y;
    for (p = 0; p < 8; p++)
        for (y = y0; y < y0 + h; y++) {
            const UBYTE *f = save + ((ULONG)p * save_h + y) * save_bpr + b0;
            UBYTE *t = fcv.plane[p] + (ULONG)y * save_bpr + b0;
            UWORD b;
            for (b = 0; b + 4 <= nb; b += 4) /* (8 bytes: no CopyMem call per row; misaligned is fine in fast RAM) */
                *(ULONG *)(t + b) = *(const ULONG *)(f + b);
            for (; b < nb; b++)
                t[b] = f[b];
        }
}

static void flush(UWORD b0, UWORD nb, UWORD y0, UWORD h)
{
    int p, b, be = b0 + nb;
    UWORD y;
    for (p = 0; p < 8; p++)
        for (y = y0; y < y0 + h; y++) {
            const UBYTE *f = fcv.plane[p] + (ULONG)y * save_bpr;
            UBYTE *sh = shown + ((ULONG)p * save_h + y) * save_bpr;
            UBYTE *d = cv.plane[p] + (ULONG)(LIST_Y + y) * cv.bpr + LX / 8;
            if (!shown_ok) { /* all of it: words and longwords where the panel's address allows */
                UBYTE *dd = d + b0, *ss = sh + b0;
                const UBYTE *ff = f + b0;
                int n = nb;
                if (((ULONG)dd & 1) && n > 0)
                    *dd++ = *ss++ = *ff++, n--;
                if (((ULONG)dd & 2) && n >= 2)
                    *(UWORD *)dd = *(UWORD *)ss = *(const UWORD *)ff, dd += 2, ss += 2, ff += 2, n -= 2;
                for (; n >= 4; n -= 4, dd += 4, ss += 4, ff += 4)
                    *(ULONG *)dd = *(ULONG *)ss = *(const ULONG *)ff;
                if (n >= 2)
                    *(UWORD *)dd = *(UWORD *)ss = *(const UWORD *)ff, dd += 2, ss += 2, ff += 2, n -= 2;
                if (n > 0)
                    *dd = *ss = *ff;
                continue;
            }
            for (b = b0; be - b >= 4; b += 4) { /* a longword at a time where nothing changed */
                int e;
                if (*(const ULONG *)(f + b) == *(const ULONG *)(sh + b))
                    continue;
                for (e = b; e < b + 4; e++)
                    if (f[e] != sh[e])
                        d[e] = sh[e] = f[e];
            }
            for (; b < be; b++)
                if (f[b] != sh[b])
                    d[b] = sh[b] = f[b];
        }
}

/* fheroes2 Heroes::PortraitRedraw(PORT_SMALL): bars background, the movement bar (one pixel
 * per 100 points, at most 25), the portrait, the spell points bar (one per 5 points). */
/* The hero column of slot i in fcv saved to its base (save) or put back from it. */
static void keep_base(int i, BOOL save_it)
{
    UBYTE *b = base + (ULONG)i * BASE_BYTES;
    int p;
    UWORD y;
    for (p = 0; p < 8; p++)
        for (y = (UWORD)(i * SLOT_H); y < (UWORD)(i * SLOT_H + SLOT_H); y++, b += COL_W / 8) {
            ULONG *t = (ULONG *)(fcv.plane[p] + (ULONG)y * save_bpr);
            if (save_it)
                ((ULONG *)b)[0] = t[0], ((ULONG *)b)[1] = t[1];
            else
                t[0] = ((ULONG *)b)[0], t[1] = ((ULONG *)b)[1];
        }
}

#endif

static void draw_hero(const ListHero *h, WORD x, WORD y, int slot)
{
    UWORD mob = (UWORD)((h->move_points + 50) / 100), mana = h->spell_points ? (UWORD)(h->spell_points / 5 + 1) : 0;
    LONG port = sprite_id(BANK_MINIPORT, (UWORD)PORTRAIT_INDEX(h->portrait));
    WORD pw = port >= 0 ? (WORD)sprites[port].w : 30;
    if (mob > 25)
        mob = 25;
    if (mana > 25)
        mana = 25;
    x -= LX, y -= LIST_Y;
    if (slot < 0 || base_port[slot] != h->portrait) {
        canvas_sprite(&fcv, BANK_PORTXTRA, 0, x, y, FALSE);
        canvas_sprite(&fcv, BANK_MINIPORT, (UWORD)PORTRAIT_INDEX(h->portrait), (WORD)(x + 8), y, FALSE);
        if (slot >= 0) { /* (the slot's column, as restore() left it, then these two) */
            keep_base(slot, TRUE);
            base_port[slot] = h->portrait;
        }
    } else
        keep_base(slot, FALSE);
    /* (the bars do not reach the portrait: the same picture as drawing them before it) */
    if (mob)
        canvas_sprite(&fcv, BANK_MOBILITY, mob, x, (WORD)(y + sprites[sprite_id(BANK_MOBILITY, mob)].oy), FALSE);
    if (mana)
        canvas_sprite(&fcv, BANK_MANA, mana, (WORD)(x + 8 + pw + 2), (WORD)(y + sprites[sprite_id(BANK_MANA, mana)].oy), FALSE);
}

/* fheroes2 getCastleIcnIndex. */
static UWORD castle_icon(WORD race, BOOL is_castle)
{
    return (UWORD)((race >= 0 && race < 6 ? race : 0) + (is_castle ? 9 : 15));
}

/* Only the slots whose hero, castle or frame changed are drawn again (a hero's movement bar
 * shrinks at every step); each slot keeps to its 64 x 32 pixels. */
void panellist_draw(const ListHero heroes[LIST_SLOTS], const ListCastle castles[LIST_SLOTS], int sel_hero, int sel_castle)
{
    static ListHero last_h[LIST_SLOTS];
    static ListCastle last_c[LIST_SLOTS];
    static int last_sh, last_sc;
    int i;
    WORD px = UI_PANEL_PLANE_X + LIST_X;
    for (i = 0; i < LIST_SLOTS; i++) {
        WORD y = (WORD)(LIST_Y + i * SLOT_H);
        UWORD mob = (UWORD)((heroes[i].move_points + 50) / 100), lmob = (UWORD)((last_h[i].move_points + 50) / 100);
        UWORD mana = (UWORD)(heroes[i].spell_points / 5), lmana = (UWORD)(last_h[i].spell_points / 5);
        BOOL hero_same = shown_ok && heroes[i].portrait == last_h[i].portrait && (heroes[i].portrait < 0 ||
                         ((mob > 25 ? 25 : mob) == (lmob > 25 ? 25 : lmob) && (heroes[i].spell_points != 0) == (last_h[i].spell_points != 0) &&
                          (mana > 24 ? 24 : mana) == (lmana > 24 ? 24 : lmana))) &&
                         (sel_hero == i) == (last_sh == i);
        BOOL castle_same = shown_ok && castles[i].race == last_c[i].race && (castles[i].race < 0 || castles[i].is_castle == last_c[i].is_castle) &&
                           (sel_castle == i) == (last_sc == i);
        if (!hero_same) {
            if (heroes[i].portrait < 0 || base_port[i] != heroes[i].portrait)
                restore(0, COL_W / 8, (UWORD)(i * SLOT_H), SLOT_H); /* (else the base has it, see draw_hero) */
            if (heroes[i].portrait >= 0)
                draw_hero(&heroes[i], (WORD)(px + ITEM_DX), (WORD)(y + ITEM_DX), i);
            if (sel_hero == i)
                marker(px, y);
            flush(0, COL_W / 8, (UWORD)(i * SLOT_H), SLOT_H);
        }
        if (!castle_same) {
            restore(CASTLE_DX / 8, COL_W / 8, (UWORD)(i * SLOT_H), SLOT_H);
            if (castles[i].race >= 0)
                canvas_sprite(&fcv, BANK_LOCATORS, castle_icon(castles[i].race, castles[i].is_castle),
                              (WORD)(px + CASTLE_DX + ITEM_DX - LX), (WORD)(y + ITEM_DX - LIST_Y), FALSE);
            if (sel_castle == i)
                marker((WORD)(px + CASTLE_DX), y);
            flush(CASTLE_DX / 8, COL_W / 8, (UWORD)(i * SLOT_H), SLOT_H);
        }
        last_h[i] = heroes[i];
        last_c[i] = castles[i];
    }
    last_sh = sel_hero, last_sc = sel_castle;
    shown_ok = TRUE;
}

int panellist_hit(WORD x, WORD y)
{
    int slot;
    if (y < LIST_Y || y >= LIST_Y + LIST_SLOTS * SLOT_H)
        return -1;
    slot = (y - LIST_Y) / SLOT_H;
    if (x >= LIST_X && x < LIST_X + 56)
        return slot;
    if (x >= LIST_X + CASTLE_DX && x < LIST_X + CASTLE_DX + 56)
        return LIST_SLOTS + slot;
    return -1;
}
