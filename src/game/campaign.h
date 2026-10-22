/* The campaigns, ported from fheroes2 (GPL-2.0-or-later): campaign/campaign_data.cpp (the
 * scenarios of each campaign, their maps, texts, videos, next scenarios and awards),
 * campaign_scenariodata.cpp (the starting bonuses, their names and descriptions),
 * campaign_savedata.cpp (what a campaign keeps between scenarios: the scenarios finished, the
 * days spent, the awards, the carried-over army, the difficulty) and game/game_campaign.cpp
 * (SetScenarioBonus, applyObtainedCampaignAwards, CompleteCampaignScenario), with the places
 * where the rules look at the campaign: Army::GetJoinSolution (alliances and banes),
 * Kingdom::GetRecruits (heroes hireable as an award), Kingdom::GetIncome (resource bonuses),
 * World::CheckKingdomWins / CheckKingdomLoss (Dragon City, the sorceress villages),
 * getUltimateArtifact (the Ultimate Crown, the Sphere of Negation), Army(tile) of the Dragon
 * City, Battle::Loader (an enemy hero defeated), updateScenarioGameplayConditions (alliances)
 * and Game::getDifficulty / getCurrentScenarioDifficultyLevel.
 *
 * Campaigns: Roland and Archibald (The Succession Wars, .H2C maps), The Price of Loyalty,
 * Descendants, Wizard's Isle and Voyage Home (the expansion, .HXC maps). The maps are the
 * user's own files (MAPS drawer of the game); campaign_maps_present tells which campaigns can
 * be played.
 *
 * The state of the campaign being played is the global `campaign` (fheroes2's singleton
 * CampaignSaveData plus Settings' game type): campaign.active is set while a campaign scenario
 * is played, and the rules consult it only then. Saved games of a campaign carry it (save.c,
 * campaign_write / campaign_read). Plain C99, no Amiga calls. */
#ifndef H2_CAMPAIGN_H
#define H2_CAMPAIGN_H

#include <stddef.h>
#include <stdint.h>

#include "army.h"
#include "world.h"

enum { CAMP_ROLAND, CAMP_ARCHIBALD, CAMP_POL, CAMP_DESCENDANTS, CAMP_WIZARDS_ISLE, CAMP_VOYAGE_HOME, CAMP_COUNT };

/* ScenarioVictoryCondition / ScenarioLossCondition */
enum { CV_STANDARD, CV_CAPTURE_DRAGON_CITY, CV_OBTAIN_ULTIMATE_CROWN, CV_OBTAIN_SPHERE_NEGATION };
enum { CL_STANDARD, CL_LOSE_ALL_SORCERESS_VILLAGES };

/* ScenarioBonusData::BonusType */
enum { CB_RESOURCES, CB_ARTIFACT, CB_TROOP, CB_SPELL, CB_STARTING_RACE, CB_SKILL_PRIMARY, CB_SKILL_SECONDARY,
       CB_STARTING_RACE_AND_ARMY };
/* CampaignAwardData::AwardType */
enum { CA_CREATURE_CURSE, CA_CREATURE_ALLIANCE, CA_GET_ARTIFACT, CA_GET_SPELL, CA_CARRY_OVER_FORCES, CA_HIREABLE_HERO,
       CA_DEFEAT_ENEMY_HERO, CA_RESOURCE_BONUS };
/* CampaignDifficulty */
enum { CDIFF_DECREASED = -1, CDIFF_DEFAULT = 0, CDIFF_INCREASED = 1 };

typedef struct {
    int8_t campaign, scenario; /* -1, -1: none */
} CampId;

typedef struct {
    uint8_t type;    /* CB_* */
    uint8_t sub;     /* RS_*, ART_*, MON_*, SPELL_*, R_*, PS_*, SK_* */
    int16_t amount;  /* resources (may be negative), troops, primary points, the SKL_* level */
    uint8_t spell;   /* a spell scroll's spell */
} CampBonus;

typedef struct {
    uint8_t id, type;   /* id: per campaign (CampaignAwardData::_id), type CA_* */
    uint8_t sub;        /* MON_*, ART_*, SPELL_*, HERO_*, RS_* */
    uint8_t amount;
    uint8_t start;      /* applied from this scenario id on (_startScenarioID) */
    const char *name;   /* the custom name, NULL: from the type */
} CampAward;

/* A scenario's videos: up to two sequences played one after the other (VideoSequence); each
 * is one video file of the installed data (data/video/<name>.cdxl; h2conv makes the loop and
 * the narration or talking head of fheroes2's pairs into one file named after the second). */
#define CAMP_VIDEOS 2

typedef struct {
    const char *name, *desc, *file;
    CampId next[2];
    uint8_t nnext;
    uint8_t victory, loss;           /* CV_*, CL_* */
    const char *start_video[CAMP_VIDEOS], *end_video[CAMP_VIDEOS];
    CampBonus bonus[3];
    uint8_t nbonus;
} CampScenario;

#define CAMP_MAX_FINISHED 16
#define CAMP_MAX_AWARDS 16

typedef struct {
    uint8_t active;                       /* a campaign scenario is being played (TYPE_CAMPAIGN) */
    CampId current;
    int8_t bonus;                         /* the bonus chosen for it, -1 none */
    uint8_t nfinished;
    CampId finished[CAMP_MAX_FINISHED];
    int8_t finished_bonus[CAMP_MAX_FINISHED];
    uint16_t days[CAMP_MAX_FINISHED];     /* days each finished scenario took */
    uint8_t nawards;
    uint8_t awards[CAMP_MAX_AWARDS];      /* award ids obtained (_obtainedCampaignAwards) */
    Troop carry[ARMY_SLOTS];              /* carry-over forces */
    int8_t difficulty, min_difficulty;    /* CDIFF_* */
} CampaignState;

extern CampaignState campaign;

/* --- the campaigns --- */

const char *campaign_name(int camp); /* "Roland" .. "Voyage Home" */
int campaign_scenario_count(int camp);
const CampScenario *campaign_scenario(CampId id); /* NULL if out of range */
static inline CampId camp_id(int c, int s) { CampId i; i.campaign = (int8_t)c; i.scenario = (int8_t)s; return i; }
static inline int camp_eq(CampId a, CampId b) { return a.campaign == b.campaign && a.scenario == b.scenario; }
/* getStartingScenarios: the scenarios no other one leads to. Returns the count. */
int campaign_starting(int camp, CampId out[4]);
/* getScenariosAfter */
int campaign_after(CampId id, CampId out[2]);
int campaign_is_last(CampId id);     /* no scenario after it */
int campaign_is_betrayal(CampId id); /* the scenario switches to the other campaign */
/* Every map of the campaign is there: exists(name, user) tells for a map file name. The
 * Succession Wars need Roland's and Archibald's, the expansion its four campaigns. */
int campaign_maps_present(int camp, int (*exists)(const char *file, void *user), void *user);
/* fheroes2 Game::isSuccessionWarsCampaignPresent / isPriceOfLoyaltyCampaignPresent (the maps). */
int campaign_sw_present(int (*exists)(const char *file, void *user), void *user);
int campaign_pol_present(int (*exists)(const char *file, void *user), void *user);

/* --- bonuses and awards --- */

/* ScenarioBonusData::getName / getDescription; CampaignAwardData::getName / getDescription. */
void campaign_bonus_name(const CampBonus *b, char *out, size_t n);
void campaign_bonus_desc(const CampBonus *b, char *out, size_t n);
void campaign_award_name(const CampAward *a, char *out, size_t n);
void campaign_award_desc(const CampaignState *s, const CampAward *a, char *out, size_t n);
/* getCampaignAwardData: the awards a scenario gives. */
int campaign_scenario_awards(CampId id, CampAward out[3]);
/* getObtainedCampaignAwards: the awards of the finished scenarios that were obtained, then the
 * campaign's extra ones (the Battle Garb). */
int campaign_obtained_awards(const CampaignState *s, CampAward *out, int max);

/* --- the state --- */

void campaign_reset(CampaignState *s);
void campaign_set_current(CampaignState *s, CampId id, int bonus);
static inline int campaign_starting_state(const CampaignState *s) { return s->nfinished == 0; } /* isStarting */
unsigned campaign_days(const CampaignState *s);                /* getDaysPassed */
unsigned campaign_difficulty_percent(const CampaignState *s);  /* getCampaignDifficultyPercent */
const char *campaign_difficulty_name(int d);                    /* "Decreased" .. "Increased" */
const char *campaign_difficulty_desc(int d);
/* setDifficulty(d, reset) */
void campaign_set_difficulty(CampaignState *s, int d, int reset_min);
/* The campaign's final score (days x difficulty percent / 100) and its high score monster
 * (HighScoreDataContainer::getMonsterByDay). */
unsigned campaign_score(const CampaignState *s);
unsigned campaign_day_monster(unsigned days);
const char *campaign_day_monster_name(unsigned days);

/* --- playing a scenario --- */

/* Game::getDifficulty for the current scenario: its fixed difficulty (or the map's own,
 * map_difficulty DIFF_*) plus the campaign difficulty, DIFF_EASY..DIFF_IMPOSSIBLE. */
int campaign_game_difficulty(const CampaignState *s, int map_difficulty);
/* The game setup a scenario starts with (the map's human colour, the difficulty, the bonus's
 * starting race forced on the human kingdom: SetPlayerRace). info: the map header bytes. */
void campaign_setup(const CampaignState *s, const uint8_t *info, WorldSetup *setup);
/* After world_load_setup of the scenario: the chosen bonus but the race (SetScenarioBonus) and
 * the obtained awards (applyObtainedCampaignAwards). The betrayal scenario first drops every
 * award (removeAllAwards); the minimum difficulty is set (setDifficulty). Marks the state
 * active. Returns the hero the bonus went to (-1 none). */
int campaign_start_scenario(CampaignState *s, World *w, int restart);
/* CompleteCampaignScenario's state part: the scenario finished with its days, its awards
 * (carry-over forces from the human kingdom's first hero, artifacts assembled into the Battle
 * Garb), then the first next scenario current (unless it was the last). Returns 1 if the
 * campaign is over. */
int campaign_complete(CampaignState *s, const World *w);
/* Its two halves: the scenario finished with its days (what fheroes2's "_Complete" save holds),
 * then the awards and the next scenario. campaign_completed_save: a state saved between them
 * (the current scenario is the last one finished: COMPLETE_CAMPAIGN_SCENARIO_FROM_LOAD_FILE). */
void campaign_mark_finished(CampaignState *s, const World *w);
int campaign_complete_awards(CampaignState *s, const World *w);
int campaign_completed_save(const CampaignState *s);

/* --- what the rules ask (only when campaign.active) --- */

int campaign_is_active(void);
const CampScenario *campaign_current(void);
/* getUltimateArtifact: ART_ULTIMATE_CROWN / ART_SPHERE_NEGATION for those scenarios, else def. */
unsigned campaign_ultimate_artifact(unsigned def);
/* updateScenarioGameplayConditions: every computer player allied (World.cond.friends). */
void campaign_update_conditions(World *w);
/* CheckKingdomWins in a Dragon City scenario: *cond GO_WINS_SIDE or GO_NONE; 0 if the scenario
 * has the standard condition. */
int campaign_kingdom_wins(const World *w, int color, uint32_t *cond);
/* CheckKingdomLoss: GO_LOSS_ALL when the kingdom has lost all its sorceress towns. */
uint32_t campaign_kingdom_loss(const World *w, int color);
/* Army(tile) of the Dragon City: 2 dragons a stack in the Dragon City scenario, else 1. */
unsigned campaign_dragon_city_count(void);
/* GetJoinSolution's campaign part for a human player's hero: CJ_ALLIANCE (the monster joins,
 * or flees when there is no room: *text the message) or CJ_BANE (it flees), CJ_NONE. */
enum { CJ_NONE, CJ_ALLIANCE, CJ_BANE };
int campaign_join(const World *w, int hero, unsigned monster, const char **join_text, const char **flee_text);
/* Kingdom::GetIncome's campaign bonus of a human kingdom, added to income[RS_*]. */
void campaign_income(const World *w, int color, int32_t income[RS_COUNT]);
/* Kingdom::GetRecruits: the hero a human kingdom is offered first in the first week (an award),
 * HERO_UNKNOWN if none; campaign_hireable: such a hero may be hired. */
unsigned campaign_special_recruit(const World *w, int color);
int campaign_hireable(unsigned hero_id);
/* setEnemyDefeatedAward: a computer player's hero was defeated in battle (not fled). */
void campaign_hero_defeated(const World *w, int hero);

/* --- saved games --- */

/* The state in a byte stream (at most CAMPAIGN_SAVE_MAX bytes); campaign_read: 0 on success. */
#define CAMPAIGN_SAVE_MAX 160
int campaign_write(const CampaignState *s, uint8_t *out);
int campaign_read(CampaignState *s, const uint8_t *in, int len);

#endif
