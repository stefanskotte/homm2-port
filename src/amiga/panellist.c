#include "panellist.h"

#include <exec/memory.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "assets.h"
#include "dialog.h"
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
    if (!(save = AllocVec((ULONG)save_bpr * save_h * 8, MEMF_ANY)))
        return FALSE;
    for (p = 0; p < 8; p++)
        for (y = 0; y < save_h; y++)
            CopyMem(planes[p] + (ULONG)(LIST_Y + y) * bpr + (UI_PANEL_PLANE_X + LIST_X) / 8,
                    save + ((ULONG)p * save_h + y) * save_bpr, save_bpr);
    return TRUE;
}

void panellist_free(void)
{
    FreeVec(save);
    save = NULL;
}

/* The palette entry closest to fheroes2's marker colour (0xA0, 0xE0, 0xE0). */
static UBYTE marker_colour(void)
{
    UWORD i;
    ULONG best = 0xFFFFFFFFUL;
    UBYTE c = 0;
    for (i = 18; i < 120; i++) {
        LONG r = pal[i * 3] - 0xA0, g = pal[i * 3 + 1] - 0xE0, b = pal[i * 3 + 2] - 0xE0;
        ULONG d = (ULONG)(r * r + g * g + b * b);
        if (d < best)
            best = d, c = (UBYTE)i;
    }
    return c;
}

/* fheroes2 IconsPanel's marker: a one pixel frame around the slot. */
static void marker(WORD x, WORD y)
{
    UBYTE c = marker_colour();
    rect_fill(cv.plane, cv.bpr, x, y, MARK_W, 1, c);
    rect_fill(cv.plane, cv.bpr, x, (WORD)(y + MARK_H - 1), MARK_W, 1, c);
    rect_fill(cv.plane, cv.bpr, x, y, 1, MARK_H, c);
    rect_fill(cv.plane, cv.bpr, (WORD)(x + MARK_W - 1), y, 1, MARK_H, c);
}

static void restore(void)
{
    int p;
    UWORD y;
    for (p = 0; p < 8; p++)
        for (y = 0; y < save_h; y++)
            CopyMem(save + ((ULONG)p * save_h + y) * save_bpr,
                    cv.plane[p] + (ULONG)(LIST_Y + y) * cv.bpr + (UI_PANEL_PLANE_X + LIST_X) / 8, save_bpr);
}

/* fheroes2 Heroes::PortraitRedraw(PORT_SMALL): bars background, the movement bar (one pixel
 * per 100 points, at most 25), the portrait, the spell points bar (one per 5 points). */
static void draw_hero(const ListHero *h, WORD x, WORD y)
{
    UWORD mob = (UWORD)((h->move_points + 50) / 100), mana = h->spell_points ? (UWORD)(h->spell_points / 5 + 1) : 0;
    LONG port = sprite_id(BANK_MINIPORT, (UWORD)PORTRAIT_INDEX(h->portrait));
    WORD pw = port >= 0 ? (WORD)sprites[port].w : 30;
    if (mob > 25)
        mob = 25;
    if (mana > 25)
        mana = 25;
    canvas_sprite(&cv, BANK_PORTXTRA, 0, x, y, FALSE);
    if (mob)
        canvas_sprite(&cv, BANK_MOBILITY, mob, x, (WORD)(y + sprites[sprite_id(BANK_MOBILITY, mob)].oy), FALSE);
    canvas_sprite(&cv, BANK_MINIPORT, (UWORD)PORTRAIT_INDEX(h->portrait), (WORD)(x + 8), y, FALSE);
    if (mana)
        canvas_sprite(&cv, BANK_MANA, mana, (WORD)(x + 8 + pw + 2), (WORD)(y + sprites[sprite_id(BANK_MANA, mana)].oy), FALSE);
}

/* fheroes2 getCastleIcnIndex. */
static UWORD castle_icon(WORD race, BOOL is_castle)
{
    return (UWORD)((race >= 0 && race < 6 ? race : 0) + (is_castle ? 9 : 15));
}

void panellist_draw(const ListHero heroes[LIST_SLOTS], const ListCastle castles[LIST_SLOTS], int sel_hero, int sel_castle)
{
    int i;
    WORD px = UI_PANEL_PLANE_X + LIST_X;
    restore();
    for (i = 0; i < LIST_SLOTS; i++) {
        WORD y = (WORD)(LIST_Y + i * SLOT_H);
        if (heroes[i].portrait >= 0)
            draw_hero(&heroes[i], (WORD)(px + ITEM_DX), (WORD)(y + ITEM_DX));
        if (castles[i].race >= 0)
            canvas_sprite(&cv, BANK_LOCATORS, castle_icon(castles[i].race, castles[i].is_castle),
                          (WORD)(px + CASTLE_DX + ITEM_DX), (WORD)(y + ITEM_DX), FALSE);
    }
    if (sel_hero >= 0)
        marker(px, (WORD)(LIST_Y + sel_hero * SLOT_H));
    if (sel_castle >= 0)
        marker((WORD)(px + CASTLE_DX), (WORD)(LIST_Y + sel_castle * SLOT_H));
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
