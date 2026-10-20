/* The marks that show a hero's route on the adventure map. */
#ifndef H2_ROUTE_H
#define H2_ROUTE_H

/* ROUTE.ICN image for a step in direction from (D_*) followed by a step in direction to,
 * over a tile of movement cost cost; 0 (the destination cross) if there is no next step. */
unsigned route_mark_index(unsigned from, unsigned to, unsigned cost);

#endif
