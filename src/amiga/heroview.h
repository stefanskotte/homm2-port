/* How a hero looks on the adventure map: its body, flag and shadow sprites and where they
 * go for the current frame, as a Mover for the tile composer. */
#ifndef H2_HEROVIEW_H
#define H2_HEROVIEW_H

#include <exec/types.h>

#include "../game/pass.h"
#include "../game/world.h"
#include "mapcomp.h"

/* anim_index: the adventure map animation tick, which waves the flags of standing heroes. */
void hero_mover(const World *w, const Hero *h, ULONG anim_index, Mover *m);

#endif
