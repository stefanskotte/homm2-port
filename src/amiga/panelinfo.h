/* The dynamic texts of the bottom panel and the mini strip: resources, date, the selected
 * hero. Each field of layout.h (UI_PANEL_FIELDS, UI_MINI_FIELDS) keeps a fast-RAM copy of
 * its background as loaded from panel.bin / mini.bin, which are converted without the
 * texts; a field is redrawn (background back, then the text) only when its text changes.
 * Needs text_load first. */
#ifndef H2_PANELINFO_H
#define H2_PANELINFO_H

#include <exec/types.h>

enum { RES_WOOD, RES_MERCURY, RES_ORE, RES_SULFUR, RES_CRYSTAL, RES_GEMS, RES_GOLD, RES_COUNT };

typedef struct {
    const char *hero_name; /* NULL: no hero selected, the hero fields stay empty */
    const char *hero_info; /* e.g. "Knight, level 1" (may be NULL) */
    UWORD move, move_max;  /* movement points (the max is not shown yet) */
    UWORD mana, mana_max;
    UWORD army;            /* units in the hero's army */
    UWORD month, week, day;
    UWORD castles, towns;
    LONG res[RES_COUNT];   /* the six resources are shown abbreviated (12K, 3M) as fheroes2 does */
} PanelInfo;

/* Remember where the panels' planes are and save the fields' backgrounds: call once the
 * planes hold panel.bin / mini.bin (and the radar), before any text is drawn. mini may be
 * NULL. bpr: bytes per plane row (UI_PANEL_PLANE_BPR). */
BOOL panelinfo_init(UBYTE *const panel[8], UWORD panel_bpr, UBYTE *const mini[8], UWORD mini_bpr);
void panelinfo_free(void);
/* Redraw the fields whose text differs from what they show. */
void panelinfo_draw(const PanelInfo *pi);
/* The same, drawing at most max_fields fields that changed; FALSE: more are left for the next
 * call (with the same or a newer pi). */
BOOL panelinfo_draw_some(const PanelInfo *pi, int max_fields);
/* Make the next panelinfo_draw redraw every field. */
void panelinfo_invalidate(void);
/* fheroes2 StatusPanel::_drawAITurns in the panel's status box (where the date is): the stone,
 * the hourglass with the crest of colour (C_*), its sand for progress (0..9) and the falling
 * grains (grains: map animation ticks since the progress was 0). While it is up the date
 * fields are not drawn. colour < 0: the box as it was, the date again (at the next
 * panelinfo_draw). Needs the STONBACK, HOURGLAS and BRCREST banks (else only the stone, or
 * nothing). */
void panelinfo_ai_turn(int colour, unsigned progress, ULONG grains);
/* Sample values: 0 the converter's preview texts, 1 others (longer numbers, day 2...),
 * 2 no hero selected. Draws them. */
void panelinfo_selftest(int variant);

#endif
