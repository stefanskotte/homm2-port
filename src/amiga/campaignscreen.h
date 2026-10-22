/* The campaign screens, a port of fheroes2 (GPL-2.0-or-later) game/game_campaign.cpp
 * (Game::SelectCampaignScenario: the scenario screen with its description, the awards, the
 * bonus choice, the map of the campaign's scenarios, the difficulty dialog setCampaignDifficulty)
 * and game/game_newgame.cpp (Game::NewPriceOfLoyaltyCampaign: the expansion's campaign choice),
 * drawn with the original art (CAMPBKGG / CAMPBKGE / X_CMPBKG, CAMPXTRG / CAMPXTRE / X_CMPEXT,
 * the CTRACK / X_TRACK maps, X_CMPBTN, X_IVY; h2conv -step menu) on the fscreen.h full screen.
 * The rules and the campaign's state are src/game/campaign.h's.
 *
 * The caller opens the screen (fs_open) and fills fs_back() with what lies behind (anything:
 * these screens are full size). The hook of fs_set_hook sees the CS_PHASE_* phases. */
#ifndef H2_CAMPAIGNSCREEN_H
#define H2_CAMPAIGNSCREEN_H

#include <exec/types.h>

#include "../game/campaign.h"
#include "fscreen.h"

enum { CS_PHASE_SCREEN = 60, CS_PHASE_CHOICE, CS_PHASE_DIFFICULTY, CS_PHASE_DIALOG };

/* Game::NewPriceOfLoyaltyCampaign on X_IVY: the expansion's four campaigns (fheroes2 plays a
 * video of the one under the pointer; here the picture stays). CAMP_* chosen, -1 (Esc) none. */
int campaign_choose_expansion(void);

/* What the scenario screen hands back. */
enum { CS_START, CS_CANCEL, CS_RESELECT };
/* Plays one video of the campaign (data/video/<name>.cdxl) for the screen's View Intro and its
 * start; the screen is drawn again afterwards. */
typedef void (*CsVideoFn)(const char *name, void *user);
/* Game::SelectCampaignScenario for s->current: restart (fheroes2 allowToRestart, from a game
 * being played): the Restart button instead of Okay and no video at the start. CS_START: Okay /
 * Restart, s->bonus and s->difficulty set to the choice (fheroes2 asks first when the
 * difficulty changed); CS_RESELECT: another of the next scenarios was clicked (now
 * s->current; call again); CS_CANCEL. */
int campaign_screen(CampaignState *s, BOOL restart, CsVideoFn video, void *user);
/* The videos of View Intro (playPreviousScenarioVideo, playCurrentScenarioVideo): the end
 * videos of the last scenario finished, the start videos of the current one. */
void campaign_play_end_videos(const CampaignState *s, CampId id, CsVideoFn video, void *user);
void campaign_play_start_videos(const CampaignState *s, CsVideoFn video, void *user);

/* For test scripts: the centre of what can be clicked on the campaign screens. */
enum {
    CP_OKAY,       /* Okay or Restart */
    CP_CANCEL, CP_VIEW_INTRO, CP_DIFFICULTY,
    CP_BONUS,      /* arg: 0..2 */
    CP_SCENARIO,   /* arg: the selectable scenario's index (the scenarios after the last one won) */
    CP_DIFF_CHOICE, /* arg: CDIFF_* in the difficulty dialog */
    CP_DIFF_OK,
    CP_EXPANSION   /* arg: 0 Price of Loyalty, 1 Voyage Home, 2 Wizard's Isle, 3 Descendants */
};
BOOL campaign_pos(int what, int arg, WORD *x, WORD *y);

#endif
