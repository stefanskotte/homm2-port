/* Computer players on the adventure map: fheroes2's Normal AI turn for one kingdom
 * (AI::Planner::KingdomTurn and what it calls), ported from fheroes2 (GPL-2.0-or-later):
 * ai/ai_planner_kingdom.cpp (turn order, hero roles, threats, castles in danger, hiring heroes),
 * ai/ai_planner_castle.cpp (build orders, castle development, reinforcing), ai/ai_planner_hero.cpp
 * (object validity and valuation, target selection, HeroesTurn), ai/ai_planner.cpp (resource
 * priorities, budget), ai/ai_common.cpp (valuable objects, marketplace trading, troop order),
 * ai/ai_hero_action.cpp (the AI's choices when visiting objects, meetings) and
 * world/world_pathfinding.cpp (AIWorldPathfinder: aipath.h).
 *
 * Plain C99, no floating point: fheroes2's double valuations are integers in the same units
 * (1 ~ 1 gold, 100 ~ one tile of distance); factors like 0.8 or 1.25 are applied as integer
 * ratios and log10 is a fixed-point approximation. Army strengths are army.h units (fheroes2
 * strength * 10). The places where results can differ from fheroes2 are marked "FP:" or
 * "SIMPLIFIED:" in ai.c.
 *
 * Boats and the adventure spells as fheroes2's AI uses them: boarding a boat or summoning one
 * (Summon Boat) to cross water, going ashore, buying boats at shipyards; View All at the start of
 * the turn, Dimension Door towards a target, Town Gate / Town Portal to a castle, the Set Guardian
 * spells on a mine just captured. Spells go through advspell.h (the player's rules); their
 * results reach hooks->visit like any visit's (event AE_HERO_MOVED for the teleports, the
 * changed tiles of a summoned boat or a mine's guards), a bought boat hooks->map_changed.
 *
 * The turn uses the same rules the human player has: heroes walk step by step with the move
 * point rules of path.c / fheroes2 (penalty per step, "last move"), act on objects through
 * action_visit / action_answer / action_battle_done, castles build and recruit through turn.h.
 * Questions get fheroes2's AI answers; battles go to hooks->battle.
 *
 * Call order for the game's day (fheroes2 Game::... turn loop):
 *     for each playing kingdom in colour order:
 *         human: the player's turn; AI: ai_kingdom_turn(w, color, &hooks)
 *     world_new_day(w)
 * The AI turn does not call world_new_day. It reveals the fog for its own colour in
 * hooks->fog (per step, the hero's scouting radius, as fheroes2's Heroes::Scout), and it only
 * plans with what that fog shows (fheroes2's normal AI does not cheat with the fog). */
#ifndef H2_AI_H
#define H2_AI_H

#include <stdint.h>

#include "action.h"
#include "army.h"
#include "fight.h"
#include "fog.h"
#include "world.h"

/* What a battle did. The hook only fights it and fills this in; the AI applies it, in the order
 * the visit needs (action_battle_done runs while both heroes are still on the map, heroes leave
 * the map after it): the attacking hero's army becomes `attacker`, the winner gets its
 * experience, a defending hero's army / a garrison / a monster stack keeps `defender`, a hero
 * that lost, retreated or surrendered leaves the map (world_remove_hero). */
typedef struct {
    uint8_t won;           /* the attacking hero won */
    uint8_t attacker_gone; /* the attacking hero leaves the map (lost, retreated, surrendered) */
    uint8_t defender_gone; /* the defending hero leaves the map */
    uint8_t sp_valid;      /* attacker_sp / defender_sp hold the heroes' spell points after it */
    uint8_t attacker_fled, defender_fled; /* that side retreated or surrendered (its hero keeps
                           * its artifacts: fheroes2 isLoserHeroAbandoned) */
    Army attacker;         /* survivors of the attacking hero's army */
    Army defender;         /* survivors of the defenders */
    uint32_t attacker_exp; /* experience for the attacking hero (if it won) */
    uint32_t defender_exp; /* experience for a defending hero (if it won) */
    uint16_t attacker_sp, defender_sp;
    int32_t attacker_gold; /* surrender: gold the attacker's kingdom gets (< 0: pays) from the other side */
} AiBattleOutcome;

/* Resolve a battle without a user interface (the battle engine's battle_auto, or a human
 * defender's battle screen). hero: the attacking AI hero (index into w->heroes); b: what
 * action_visit asked for (defenders, tile, castle, enemy hero). */
typedef void (*AiBattleFn)(World *w, int hero, const ActBattle *b, AiBattleOutcome *out, void *user);

/* The adventure spells the AI casts (AiTurnStats.spells). */
enum { AI_SP_VIEWALL, AI_SP_DIMENSIONDOOR, AI_SP_TOWNGATE, AI_SP_TOWNPORTAL, AI_SP_SUMMONBOAT, AI_SP_GUARDIAN, AI_SPELL_KINDS };

typedef struct {
    unsigned searches;      /* pathfinder runs */
    unsigned long expanded; /* tiles expanded by them (a tile can be expanded more than once) */
    unsigned long reached;  /* distinct tiles they reached */
    unsigned evaluations;   /* target selections */
    unsigned danger_searches, move_searches, uncapped_searches; /* of the searches: enemy reach, re-run
                             * before a move, second (uncapped) try of an evaluation */
    unsigned long uncapped_tiles; /* tiles expanded by the uncapped tries */
    unsigned long danger_tiles;   /* tiles expanded by the enemy reach searches */
    unsigned steps;         /* tiles walked */
    unsigned visits;        /* action_visit calls with an action */
    unsigned battles, battles_won;
    unsigned hired, lost;   /* heroes */
    unsigned built;         /* buildings */
    unsigned recruited;     /* creatures bought in castles */
    unsigned boarded, disembarked, boats_bought; /* boats */
    unsigned spells[AI_SPELL_KINDS]; /* adventure spells cast, by AI_SP_* */
} AiTurnStats;

typedef struct {
    Fog *fog;                 /* fog of war of all colours; NULL = the AI sees the whole map */
    AiBattleFn battle;        /* NULL: ai_battle_standin */
    /* Optional: hero (index) stepped from tile to tile (the hero is already on `to`): the UI may
     * animate it if the player can see it. */
    void (*hero_step)(World *w, int hero, int from, int to, void *user);
    /* Optional: the result of every action_visit / action_answer / action_battle_done step of
     * an AI hero (messages, changed tiles to redraw, events). */
    void (*visit)(World *w, int hero, int tile, const ActionResult *r, void *user);
    /* Optional: map tiles whose objects changed outside a visit (a town built up to a castle:
     * its sprite), to redraw. */
    void (*map_changed)(World *w, const int32_t *tiles, int n, void *user);
    /* Optional: hero `hero` left the map (world_remove_hero: it is marked gone, indices stay). */
    void (*hero_removed)(World *w, int hero, void *user);
    /* Optional: hero `hero` was hired (a new entry, or the slot of a gone hero reused). */
    void (*hero_added)(World *w, int hero, void *user);
    /* Optional: fheroes2 StatusPanel::drawAITurnProgress: the turn's progress, 0 (start) to 9
     * (end), at the points fheroes2 reports it; also called while the AI thinks (the same
     * value again), so the UI can animate its hourglass. */
    void (*progress)(unsigned value, void *user);
    /* Optional: a line of English describing what the AI does (for logs / debugging). */
    void (*log)(const char *text, void *user);
    /* Optional: asked after each move of a hero (its actions and battles done); nonzero ends
     * the kingdom's turn there (fheroes2 checkGameOver: the game is over). */
    int (*stop)(World *w, void *user);
    void *user;
    AiTurnStats *stats;       /* optional: filled (added to) by the turn */
    uint8_t search_days;      /* pathfinder cap in days of the hero's movement (0 = 2), see ai.c */
} AiHooks;

/* AI::Planner::KingdomTurn for the kingdom of colour (C_*). */
void ai_kingdom_turn(World *w, uint8_t color, const AiHooks *hooks);

/* The AI keeps its pathfinder caches between turns (about 30 bytes per map tile, tied to the
 * World it last played): free them when the game ends (world_free). */
void ai_release(void);

/* A battle without the battle engine: compares army strengths (the hero's attack and defense
 * included); the winner loses a share of each stack proportional to the loser's strength
 * (half of loser/winner), the loser loses everything; experience = hit points killed. */
void ai_battle_standin(World *w, int hero, const ActBattle *b, AiBattleOutcome *out, void *user);
/* The battle engine (battle.h: battle_init + battle_auto, both sides played by the battle AI),
 * in aibattle.c (set up by fight_setup, sieges included); it falls back to ai_battle_standin
 * only if the battle cannot be set up (an empty army). */
void ai_battle_engine(World *w, int hero, const ActBattle *b, AiBattleOutcome *out, void *user);
/* The same with the fight played by fn (fight.h FightFn, e.g. the battle screen for a human
 * defender; NULL: battle_auto). Returns the battle's result (valid until the next battle), NULL
 * if it fell back to ai_battle_standin. */
const BattleResult *ai_battle_fight(World *w, int hero, const ActBattle *b, AiBattleOutcome *out, FightFn fn, void *ctx);

/* --- World helpers the AI needs (candidates for world.c) --- */

/* Castle::RecruitHero: hire hero id `hero_id` (HERO_*) into castle `castle` (its entrance must
 * be free, the castle a castle, at most 8 heroes, the kingdom pays 2500 gold): placed on the
 * entrance, full move points, default army; the slot of a gone hero is reused, else a new entry
 * is added. Returns the hero's index, -1 if not possible. */
int ai_hire_hero(World *w, int castle, unsigned hero_id);

#endif
