/* The adventure map world: the map as read from its MP2 file plus everything on it that
 * the game changes, starting with the heroes. Plain C with no Amiga calls, so the rules
 * build and run on the host too.
 *
 * The rules follow fheroes2 (src/fheroes2/world, heroes), which documents how the
 * original game behaves. */
#ifndef H2_WORLD_H
#define H2_WORLD_H

#include <stddef.h>
#include <stdint.h>

#include "../conv/mp2.h"
#include "gamedefs.h"
#include "castle.h"
#include "herodata.h"
#include "kingdom.h"
#include "turn.h"


#define MAX_HEROES 72
#define MAX_PATH 256

typedef struct {
    uint8_t dir;      /* D_* from pass.h: the step's direction */
    uint16_t penalty; /* its movement cost */
} Step;

typedef struct {
    int16_t len, done; /* steps, and how many have been walked */
    int32_t dest;      /* destination tile index, -1 if none */
    Step steps[MAX_PATH];
} Path;

typedef struct {
    int16_t x, y;
    uint8_t color, race, portrait;
    uint8_t dir;     /* D_* the hero faces */
    uint8_t sprite;  /* fheroes2 _spriteIndex: 9 frames per direction (TOP, TOP_RIGHT, RIGHT,
                      * BOTTOM_RIGHT, BOTTOM; left directions mirror the right ones) */
    uint8_t moving;
    uint8_t gone;    /* lost in battle: no longer on the map */
    uint16_t under;  /* main object type of its tile with the hero gone */
    char name[14];
    uint32_t move_points;
    HeroStats st;    /* skills, army, artifacts (herodata.h) */
    Path path;
} Hero;

/* The map's victory and loss conditions and what the end of the game keeps track of
 * (gameover.h, fheroes2 Maps::FileInfo and GameOver::Result). */
typedef struct {
    uint8_t victory, loss;      /* VIC_*, LOSS_* (mapinfo.h); a LOSS_HERO map with a computer ally
                                 * plays as VIC_DEFEAT_OTHER_SIDE (readMP2Map) */
    uint8_t comp_also_wins;     /* the computer players may win by the victory condition too */
    uint8_t allow_normal;       /* defeating everyone wins as well */
    uint16_t vparam[2], lparam[2];
    uint8_t friends[6];         /* per colour: its own bit and its allies' (FillUnions) */
    uint8_t win_hero, loss_hero; /* HERO_* of the condition's hero (HERO_UNKNOWN: none) */
    uint8_t colors;             /* GameOver::Result::_colors: kingdoms not announced vanquished */
} GameCond;

typedef struct {
    Map map;
    uint16_t *pass;   /* per tile: passability directions and static flags (pass.h) */
    uint16_t *types;  /* per tile: the live main object type (OBJ_HERO where a hero stands) */
    int16_t *hero_at; /* per tile: hero index + 1, 0 if none */
    int nheroes;
    Hero heroes[MAX_HEROES];
    uint8_t taken[HERO_COUNT]; /* hero pool flags (HP_*) */
    uint32_t seed;             /* the game's random numbers (rnd.h) */
    uint32_t world_seed;       /* fixed for the game: week types */
    int ncastles;
    Castle castles[72];
    Kingdom kingdoms[6];       /* by colour; .playing for the players in the game */
    uint8_t race[6];           /* each kingdom's race, random ones decided */
    uint8_t human;             /* the human player's colour; with several (hot seat) the one whose
                                * turn it is, or was last (CONTROL_HUMAN marks them all) */
    uint8_t difficulty;        /* DIFF_* */
    unsigned day;              /* from 1 */
    WeekType week;
    uint8_t nrumours;          /* the map's own rumours (townrules.h world_rumour): */
    uint16_t rumour[16];       /* their info block indices; fixed by the map */
    GameCond cond;             /* gameover.h; set by world_load, fixed by the map (colors aside) */
} World;

/* Players::isFriends / ColorBase::isFriends: colour b is a or one of a's allies (World.cond.
 * friends: alliances exist on "defeat the other side" maps and for a LOSS_HERO map's computer
 * ally). Allies share their sight, never fight, and cannot step on each other's heroes and
 * castle entrances. */
static inline int world_friends(const World *w, unsigned a, unsigned b)
{
    return a < 6 && b < 6 && (a == b || (w->cond.friends[a] >> b & 1) != 0);
}

/* The game setup's choices (fheroes2 Players / Game::getDifficulty as the scenario info screen
 * leaves them): the human player's colour (or, hot seat, the human players' colours), each
 * colour's race where the map leaves it random, the game difficulty. */
typedef struct {
    uint8_t human;      /* C_*: one of the map's human colours */
    uint8_t humans;     /* hot seat (fheroes2 Game::TYPE_HOTSEAT): bit per C_* of the human
                         * players, the map's human colours only; 0: one human player, human */
    uint8_t race[6];    /* R_KNIGHT..R_NECROMANCER, or R_RANDOM: drawn at load (as for the map's own) */
    uint8_t difficulty; /* DIFF_* */
    uint8_t force_race; /* bit per C_*: race[c] even where the map fixes the race (a campaign
                         * bonus, fheroes2 Players::SetPlayerRace) */
    uint8_t handicap[6];/* HANDICAP_* (kingdom.h) per colour; the human players' only count */
} WorldSetup;

/* Read the map and place what is on it. expansion: a Price of Loyalty (.MX2) map, which may
 * use the expansion's heroes. 0 on success. world_load is world_load_setup without a setup: the
 * first human colour plays, random races are drawn, difficulty normal. */
int world_load(World *w, const uint8_t *mp2, size_t len, int expansion, uint32_t seed);
int world_load_setup(World *w, const uint8_t *mp2, size_t len, int expansion, uint32_t seed, const WorldSetup *setup);
/* The hero's movement points for a whole day where it stands. */
uint32_t world_max_move_points(const World *w, const Hero *h);
/* The next day begins (fheroes2 World::NewDay): weekly growth, income, rested heroes. */
void world_new_day(World *w);
/* Kingdom::ActionNewDayResourceUpdate's events (EventDate): the map's daily events for colour on
 * day w->day, at the beginning of its turn (not when a save is loaded): each changes the funds
 * (Resource::CalculateEventResourceUpdate: never below 0). computer: a computer player (only
 * the events meant for them too). fn (may be NULL) gets each event's text and the change, for
 * the message a human player sees. Returns how many there were. */
typedef void (*DayEventFn)(const char *text, const int32_t delta[7], void *user);
int world_day_events(World *w, uint8_t color, int computer, DayEventFn fn, void *user);
/* Hero i is gone (lost a battle): off the map, back in the pool. */
void world_remove_hero(World *w, int i);
/* The Ultimate Artifact (UltimateArtifact::getPosition, GetArtifact; advmap.h placed it): its
 * tile (-1 if the map has nowhere for it) and the artifact (ART_*, 0 if none). */
void world_ultimate(const World *w, int *tile, unsigned *artifact);
/* How many castles and towns colour owns. */
void world_count_castles(const World *w, uint8_t color, int *castles, int *towns);
/* Kingdom::GetIncome (kingdom_income with the colour's castles and mines): per day, RS_*. */
void world_kingdom_income(const World *w, uint8_t color, int32_t out[RS_COUNT]);
void world_free(World *w);

static inline int world_index(const World *w, int x, int y) { return y * w->map.w + x; }

/* Players::HumanColors: bit per C_* of the kingdoms a human plays (vanquished ones too). */
static inline uint8_t world_human_colors(const World *w)
{
    uint8_t m = 0;
    int c;
    for (c = 0; c < 6; c++)
        if (w->kingdoms[c].control == CONTROL_HUMAN)
            m |= (uint8_t)(1u << c);
    return m;
}
/* The turn order (fheroes2 SortPlayers: the human players first, each group by colour): the
 * next human colour after `after` (C_NONE: the first) whose kingdom is still in the game,
 * C_NONE when the computer players come next. */
int world_next_human(const World *w, int after);
/* A hot seat game: more than one human player. */
static inline int world_hot_seat(const World *w)
{
    uint8_t m = world_human_colors(w);
    return (m & (m - 1)) != 0;
}

#endif
