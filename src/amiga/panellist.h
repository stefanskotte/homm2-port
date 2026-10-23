/* The panel's lists of the player's heroes and castles (fheroes2 Interface::HeroesIcons /
 * CastleIcons): four slots each, a hero shown as its small portrait between its movement
 * and spell point bars, a castle as its race's town or castle icon, the selected one framed.
 * Drawn by the CPU straight into the panel bitmap. */
#ifndef H2_PANELLIST_H
#define H2_PANELLIST_H

#include <exec/types.h>

#define LIST_SLOTS 4

typedef struct {
    WORD portrait;          /* MINIPORT index (hero portrait id), -1 for an empty slot */
    UWORD move_points, spell_points;
} ListHero;

typedef struct {
    WORD race;              /* R_*, -1 for an empty slot */
    BOOL is_castle;
} ListCastle;

/* planes: the full panel bitmap (8 planes, bpr bytes per row). Saves the empty slots. */
BOOL panellist_init(UBYTE *const planes[8], UWORD bpr, UWORD height);
void panellist_free(void);
/* sel_hero / sel_castle: the slot to frame, -1 for none. */
void panellist_draw(const ListHero heroes[LIST_SLOTS], const ListCastle castles[LIST_SLOTS], int sel_hero, int sel_castle);
/* The panel's list area may have been drawn over: the next panellist_draw writes all of it
 * (otherwise only what changed since the last one). */
void panellist_invalidate(void);
/* Which slot a panel picture point is on: 0..3 heroes, 4..7 castles, -1 none. */
int panellist_hit(WORD x, WORD y);

#endif
