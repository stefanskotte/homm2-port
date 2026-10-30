/* What a hero does to the adventure map object it visits, ported from fheroes2
 * (GPL-2.0-or-later): Heroes::Action and the ActionTo... functions of heroes/heroes_action.cpp,
 * Army::GetJoinSolution (army/army.cpp), Army(tile) for the guards of objects, World::CaptureObject
 * / CountCapturedMines (world/world.cpp) and the object tables of maps/mp2.cpp.
 *
 * The rules run without a user interface: every dialog fheroes2 would show comes back as an
 * ActMessage (title, English text, reward icons), a choice the player has to make as an
 * ActQuestion and a battle as an ActBattle request. The caller shows the messages in order and
 * then, if there is a question, asks it and calls action_answer(); if there is a battle request,
 * it runs the battle and calls action_battle_done(). Both continue the same visit and refill the
 * result (messages, changes) with what follows. A visit is over when action_pending() is 0.
 *
 * Effects (resources, artifacts, experience, skills, map changes) are applied to the World as
 * fheroes2 applies them; ActionResult also reports them for the UI: res_delta (the kingdom's
 * resource change in this step), changed[] (map tiles whose parts changed: redraw them; World.pass/types are
 * already updated) and `event` for screens the caller opens (castle, hero meeting...).
 *
 * Sounds: heroes_action.cpp plays sound effects (M82::...) and "musical effects" (a CD track
 * played once at the sound volume, MusicalEffectPlayer) around its dialogs. They come back as
 * data, so this code does not depend on the audio code:
 *  - ActMessage.sound (ASND_*) / .theme (a MUS_* track id of common/mus.h, 0 = MUS_UNUSED =
 *    none) belong to the dialog that message (or the question's r->q.msg) is: the caller starts
 *    them when it opens the dialog. A theme plays until the dialog is closed, then the map
 *    music resumes (MusicalEffectPlayer's scope; fheroes2 never spans two dialogs with one). If
 *    both are set, the theme is preferred and the sound is the fallback when the music pack
 *    has no such track (fheroes2 canBePlayed() else PlaySound), e.g. Magic Garden / Tree House.
 *  - ActionResult.sound plays once at the end of the step, after its messages are closed: the
 *    pickup sound of an object that fades from the map (Game::PlayPickupSound, ASND_PICKUP),
 *    the fade of a monster stack that joined / fled / lost, of a hero that lost a battle
 *    (ASND_KILLFADE). One per step; the step's later messages (action_answer) start afresh.
 * The sounds are only set on the paths where fheroes2 plays them (a reward really given...).
 *
 * Object state the MP2 file does not hold lives in tilestate.h (call tilestate_init after
 * world_load). Random numbers come from w->seed. */
#ifndef H2_ACTION_H
#define H2_ACTION_H

#include <stdint.h>

#include "army.h"
#include "kingdom.h"
#include "world.h"

#define ACT_TEXT 512     /* longest message text including the terminator */
#define ACT_REWARDS 8
#define ACT_MESSAGES 4
#define ACT_CHANGED 48

/* Reward icons (fheroes2 DialogElement kinds). */
enum {
    AR_RESOURCE,   /* id RS_*, value amount (per_day: "%{count} / day" under the icon) */
    AR_ARTIFACT,   /* id ART_* */
    AR_EXPERIENCE, /* value */
    AR_PRIMARY,    /* id PS_*, value +1 */
    AR_SECONDARY,  /* id SK_*, value level SKL_* */
    AR_SPELL,      /* id fheroes2 Spell id */
    AR_LUCK,       /* value +1 / -1 per icon (fheroes2 shows one icon per point) */
    AR_MORALE,     /* value +1 / -1 */
    AR_MONSTER     /* id MON_* (upgraded troops at a Hill Fort...), value count or 0 */
};

typedef struct {
    uint8_t kind;    /* AR_* */
    uint8_t id;
    uint8_t per_day;
    int32_t value;
} ActReward;

/* Sound effects (fheroes2 M82::...; see the Sounds note above). */
enum {
    ASND_NONE,
    ASND_PICKUP,     /* PICKUP01..07: the display picks one at random (not from the game's seed) */
    ASND_TREASURE,   /* M82::TREASURE: an artifact or spell was found */
    ASND_EXPERIENCE, /* M82::EXPERNCE: resources, a dwelling's offer, a visit that trains... */
    ASND_GOODLUCK,   /* M82::GOODLUCK */
    ASND_BADLUCK,    /* M82::BADLUCK */
    ASND_GOODMORALE, /* M82::GOODMRLE */
    ASND_BADMORALE,  /* M82::BADMRLE */
    ASND_KILLFADE,   /* M82::KILLFADE: a monster stack or hero fades away */
    ASND_TELEPORT,   /* M82::RSBRYFZL: stone liths / whirlpool with nowhere to go */
    ASND_DIG,        /* M82::DIGSOUND: digging for the Ultimate Artifact */
    ASND_COUNT
};

/* Message styles. */
enum {
    AMS_DIALOG, /* a standard message box (fheroes2 showStandardTextMessage / showMessage) */
    AMS_STATUS  /* the status panel shows the resource found (OBJ_RESOURCE pickup) */
};

typedef struct {
    uint16_t object;  /* object type the message is about (MP2 type; 0 if none) */
    uint8_t variant;  /* which of that object's messages (see the AV_* comments in action.c) */
    uint8_t style;    /* AMS_* */
    uint8_t sound;    /* ASND_* played when the dialog opens (fallback of theme if both) */
    uint8_t theme;    /* MUS_* musical effect for the dialog's duration, 0 = none */
    char title[48];   /* the dialog header, usually MP2::StringObject; may be empty */
    char text[ACT_TEXT];
    uint8_t nrewards;
    ActReward rewards[ACT_REWARDS];
} ActMessage;

/* Questions. */
enum {
    AQ_NONE,
    AQ_YES_NO,       /* choice 1 = yes, 0 = no */
    AQ_GOLD_OR_EXP,  /* Dialog::SelectGoldOrExp: choice 1 = keep the gold (value_a), 0 = experience (value_b) */
    AQ_RECRUIT,      /* Dialog::RecruitMonster: choice = how many (0..max) of monster to recruit; cost per unit in cost[] */
    AQ_SKILL,        /* Arena: choice = PS_ATTACK, PS_DEFENSE or PS_POWER */
    AQ_TEXT          /* Dialog::inputString (the Sphinx's riddle): answered with action_answer_text */
};

typedef struct {
    uint8_t kind;      /* AQ_* */
    ActMessage msg;    /* the question's text and icons */
    uint32_t value_a, value_b;
    uint8_t monster;   /* AQ_RECRUIT */
    uint32_t max;      /* AQ_RECRUIT: available (the UI limits it further by the funds) */
    int32_t cost[RS_COUNT]; /* AQ_RECRUIT: price of one */
} ActQuestion;

/* A battle the caller has to run: the visiting hero attacks `army` (monsters of the object, a
 * castle's garrison or another hero's army). */
typedef struct {
    uint8_t active;
    Army army;          /* the defenders (for a hero: a copy of its army) */
    int32_t tile;       /* where the battle takes place (fheroes2 Battle::Loader's map index) */
    int16_t castle;     /* castle index, -1 */
    int16_t enemy_hero; /* hero index, -1 */
} ActBattle;

/* Screens the caller opens (the visit continues without waiting for them). */
enum {
    AE_NONE,
    AE_OPEN_CASTLE,    /* event_arg: castle index (the hero has learnt the guild's spells) */
    AE_MEET_HERO,      /* event_arg: the other hero's index (Heroes::MeetingDialog) */
    AE_MARKETPLACE,    /* Trading Post: Dialog::Marketplace(kingdom, fromTradingPost = true) */
    AE_THIEVES_GUILD,  /* Oracle: Dialog::ThievesGuild(true) */
    AE_PUZZLE,         /* Obelisk: the kingdom's puzzle map dialog */
    AE_CLEAR_FOG,      /* Observation tower: ClearFog(event_arg tile, radius 20 (OBSERVATION_TOWER), colour) */
    AE_BOARD_BOAT,     /* the hero moved onto a boat (ActionToBoat); event_arg: the tile it left */
    AE_DISEMBARK,      /* the hero went ashore (ActionToCoast), its boat stays; event_arg: the boat's tile */
    AE_HERO_MOVED,     /* the hero was moved elsewhere (a spell); event_arg: the tile it left */
    AE_VIEW_WORLD,     /* the view world screen (a View spell); event_arg: VW_* (advspell.h) */
    AE_MAGI_EYES,      /* Hut of the Magi: ClearFog(each Eye of the Magi, 9 (MAGI_EYES), colour) (advmap_eyes_of_magi) */
    AE_MAGELLAN,       /* Magellan's Maps bought: the fog of every water tile goes for the colour */
    AE_PRISONER,       /* a hero freed from a jail joins the kingdom; event_arg: his index (Heroes::Recruit:
                        * the caller reveals the fog around him and adds him to the lists) */
    AE_TELEPORT        /* stone liths / a whirlpool took the hero elsewhere (fade out, in); event_arg: the
                        * tile it left */
};

#define MAGELLAN_GOLD 1000 /* PaymentConditions::getMagellansMapsPurchasePrice */

typedef struct {
    int nmsg;
    ActMessage msg[ACT_MESSAGES];
    ActQuestion q;
    ActBattle battle;
    uint8_t event;          /* AE_* */
    int32_t event_arg;
    int32_t res_delta[RS_COUNT]; /* the kingdom's funds changed by this much in this step */
    int nchanged;
    int32_t changed[ACT_CHANGED]; /* map tiles to redraw */
    uint8_t hero_changed;   /* the hero's stats, army, artifacts or move points changed */
    uint8_t object_gone;    /* the object was removed from the map */
    uint8_t hero_lost;      /* the hero dies without a battle (the Daemon Cave, the Sphinx: BattleLose):
                             * the caller removes him as after a lost battle, once the messages are shown */
    uint8_t sound;          /* ASND_* to play once after this step's messages (see Sounds) */
    /* Private: where the visit continues. */
    uint8_t pend;
    uint16_t pend_type;
    int16_t hero;
    int32_t tile;
    uint32_t pend_a, pend_b;
} ActionResult;

/* Heroes::Action for the object on `tile`. The hero stands on the tile or, for objects it does
 * not step on (action_stay_in_front), next to it. The object type is World.types[tile] (with a
 * hero there: OBJ_HERO; for the hero's own tile the type under it). Returns 1 if there was an
 * action (out filled), 0 if nothing happens there. */
int action_visit(World *w, int hero, int tile, ActionResult *out);

/* 1 while the visit waits for action_answer (a question) or action_battle_done (a battle). */
static inline int action_pending(const ActionResult *r) { return r->pend != 0; }

/* The player's answer to r->q (see AQ_*). Clears r's messages, changed tiles and event and
 * continues the visit. Returns 1 if it continued. */
int action_answer(World *w, ActionResult *r, int choice);

/* The text typed for an AQ_TEXT question (the Sphinx's riddle; may be empty). Continues the
 * visit as action_answer does. */
int action_answer_text(World *w, ActionResult *r, const char *text);

/* The battle of r->battle is over. won: the attacking hero won. left: what remains of the
 * defenders (NULL = nothing). The battle's experience, casualties and a lost hero are the
 * battle's business (fheroes2 BattleLose, IncreaseExperience); this applies what the object
 * does after it: removes a defeated monster, captures the castle or mine, gives the prize... */
int action_battle_done(World *w, ActionResult *r, int won, const Army *left);

/* isNeedStayFrontObject: the hero acts on `tile` from the tile next to it instead of stepping
 * on it (pickups, monsters, boats, enemy castles with defenders, heroes, a hero on a boat going
 * ashore). */
int action_stay_in_front(const World *w, int hero, int tile);

/* Army::GetJoinSolution of the monster stack on tile for the hero (as ActionToMonster decides):
 * AJ_FREE, AJ_MONEY (*count of them for *gold), AJ_FLEE or AJ_FIGHT. */
enum { AJ_FIGHT, AJ_FREE, AJ_MONEY, AJ_FLEE, AJ_ALLIANCE, AJ_BANE }; /* the last two: campaign awards */
int action_join_solution(const World *w, int hero, int tile, uint32_t *count, uint32_t *gold);

/* World::CountCapturedMines for each resource: out[RS_*] = sawmills (wood), alchemist labs
 * (mercury) and mines of each resource the colour owns, for kingdom_income(). */
void action_mines_owned(const World *w, uint8_t color, uint8_t out[RS_COUNT]);
/* Lighthouses the colour owns (herostats_max_move_points_ex). */
unsigned action_lighthouses_owned(const World *w, uint8_t color);
/* World::ColorCapturedObject: the owner of a capture object or dwelling (C_NONE if none). */
uint8_t action_owner(const World *w, int tile);

/* World::CaptureObject(tile, color): set the owner and its flag sprites. changed tiles are
 * appended to r (may be NULL). For a castle the castle changes colour too. */
void action_capture(World *w, int tile, uint8_t color, ActionResult *r);

/* The luck and morale bonuses of the objects the hero visited (getObjectLuckModifiers /
 * getObjectMoraleModifiers over the hero's Visit::LOCAL list). */
int action_luck_bonus(const World *w, int hero);
int action_morale_bonus(const World *w, int hero);
/* The same term by term (getObjectMoraleModifiers' list): the distinct object types visited
 * that change luck / morale, with their effects; returns how many (at most max). */
int action_luck_terms(const World *w, int hero, unsigned *types, int *effects, int max);
int action_morale_terms(const World *w, int hero, unsigned *types, int *effects, int max);

/* World::NewDay / NewWeek for map objects: call after the day counter advanced. new_week also
 * clears the Stables bonus of every hero (HeroStats.visited_stables). */
void action_new_day(World *w);
void action_new_week(World *w);

/* Map::info sign / bottle text (MapSign::LoadFromMP2), or one of fheroes2's default texts. */
const char *action_sign_text(const World *w, int tile);

/* The artifacts with a curse (Artifact::containsCurses) the hero carries: the Alchemist's Tower. */
unsigned action_cursed_artifacts(const HeroStats *s);

/* The object's name (MP2::StringObject). */
const char *action_object_name(unsigned type);

#endif
