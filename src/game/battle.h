/* The battle rules: the 11x9 hex battlefield, units made from armies, turn order, movement,
 * melee and ranged attacks, retaliation, morale and luck, combat spells, the battle AI and the
 * battle result. Ported from fheroes2 (GPL-2.0-or-later): battle/battle_board.cpp,
 * battle_cell.cpp, battle_pathfinding.cpp, battle_troop.cpp (Battle::Unit), battle_army.cpp
 * (Battle::Force), battle_arena.cpp / battle_action.cpp (Battle::Arena), battle_main.cpp
 * (Battle::Loader: result, necromancy), spell/spell.cpp, spell_info.cpp, monster_info.cpp
 * (spell resistance) and ai/ai_battle.cpp, ai_battle_spell.cpp (AI::BattlePlanner).
 *
 * Plain C99, no floating point. Where fheroes2 computes in double precision this code uses
 * exact integer or fixed-point arithmetic; the places where results can differ are marked
 * "FP:" in the sources (see battle_unit.c for the damage formula). The random numbers come
 * from rnd.h (xorshift), so a battle with the same seed is reproducible here but does not
 * replay fheroes2's PCG32 sequence.
 *
 * The battle is driven by commands: the caller asks battle_current() whose turn it is, gets a
 * command from the player (UI) or from battle_ai_command(), and gives it to battle_command(),
 * which applies it, runs the turn order on until the next unit has to act and lists what
 * happened in BattleEvents for the renderer to animate.
 *
 * Castle sieges (battle_siege.c: walls, towers, catapult, moat, bridge, Earthquake, the
 * castle's captain) are ported from battle_arena.cpp, battle_tower.cpp, battle_catapult.cpp,
 * battle_bridge.cpp, battle_board.cpp and castle/captain.cpp; see "sieges" below for what the
 * renderer gets.
 *
 * Not supported yet (TODO): Mirror Image, spell scrolls. (A captain's mage guild spells are given by
 * the caller: fight.c trains battle_captain_stats' captain in the castle's guild.) */
#ifndef H2_BATTLE_H
#define H2_BATTLE_H

#include <stdint.h>

#include "army.h"
#include "herodata.h"

#define BATTLE_W 11      /* Board::widthInCells */
#define BATTLE_H 9       /* Board::heightInCells */
#define BATTLE_CELLS 99  /* Board::sizeInCells; cell = y * 11 + x, odd rows drawn 22 px further left */
#define BATTLE_MAX_UNITS 24 /* 2 x 5 troops, elementals and mirror images */
#define BATTLE_MAX_OBSTACLES 8
#define BATTLE_MAX_PATH 24

/* Battle::CellDirection: where a neighbouring cell lies. */
enum {
    BD_UNKNOWN = 0x00, BD_TOP_LEFT = 0x01, BD_TOP_RIGHT = 0x02, BD_RIGHT = 0x04,
    BD_BOTTOM_RIGHT = 0x08, BD_BOTTOM_LEFT = 0x10, BD_LEFT = 0x20, BD_CENTER = 0x40
};
/* Battle::AttackDirection: the side of the attacked cell the attacker stands on (the sword
 * cursor); TOP and BOTTOM are attacks of wide units from their head cell "back and down/up". */
enum {
    BA_UNKNOWN = 0x00, BA_TOP_LEFT = 0x01, BA_TOP = 0x02, BA_TOP_RIGHT = 0x04, BA_RIGHT = 0x08,
    BA_BOTTOM_RIGHT = 0x10, BA_BOTTOM = 0x20, BA_BOTTOM_LEFT = 0x40, BA_LEFT = 0x80, BA_CENTER = 0x100
};

/* Unit modes: fheroes2 Battle::MonsterState bits. */
#define BU_RETALIATED      0x00000001u
#define BU_MOVED           0x00000002u
#define BU_SKIP            0x00000004u
#define BU_TELEPORT        0x00000008u /* TELEPORT_ABILITY (AI evaluation only) */
#define BU_LUCK_GOOD       0x00000100u
#define BU_LUCK_BAD        0x00000200u
#define BU_MORALE_GOOD     0x00000400u
#define BU_MORALE_BAD      0x00000800u
#define BU_TOWER           0x00000010u /* CAP_TOWER: a castle tower (BattleSiege.tu[], never on the board) */
#define BU_SUMMONED        0x00002000u /* CAP_SUMMONELEM */
#define BU_MIRROR_OWNER    0x00004000u /* CAP_MIRROROWNER: has a mirror image (mirror), for the spell's duration */
#define BU_MIRROR_IMAGE    0x00008000u /* CAP_MIRRORIMAGE: the image of unit mirror; any damage destroys it */
#define BU_BLOODLUST       0x00020000u
#define BU_BLESS           0x00040000u
#define BU_HASTE           0x00080000u
#define BU_SHIELD          0x00100000u
#define BU_STONESKIN       0x00200000u
#define BU_DRAGONSLAYER    0x00400000u
#define BU_STEELSKIN       0x00800000u
#define BU_ANTIMAGIC       0x01000000u
#define BU_CURSE           0x02000000u
#define BU_SLOW            0x04000000u
#define BU_BERSERKER       0x08000000u
#define BU_HYPNOTIZE       0x10000000u
#define BU_BLIND           0x20000000u
#define BU_PARALYZE        0x40000000u
#define BU_STONE           0x80000000u
#define BU_GOOD_MAGIC (BU_BLOODLUST | BU_BLESS | BU_HASTE | BU_SHIELD | BU_STONESKIN | BU_DRAGONSLAYER | BU_STEELSKIN)
#define BU_BAD_MAGIC (BU_CURSE | BU_SLOW | BU_BERSERKER | BU_HYPNOTIZE | BU_BLIND | BU_PARALYZE | BU_STONE)
#define BU_MAGIC (BU_GOOD_MAGIC | BU_BAD_MAGIC | BU_ANTIMAGIC)
#define BU_PARALYZE_MAGIC (BU_PARALYZE | BU_STONE)
#define BU_MIND_MAGIC (BU_BERSERKER | BU_HYPNOTIZE | BU_BLIND | BU_PARALYZE)

/* fheroes2 Spell ids (also the HeroStats.spells bit numbers). */
enum {
    SPELL_NONE, SPELL_FIREBALL, SPELL_FIREBLAST, SPELL_LIGHTNINGBOLT, SPELL_CHAINLIGHTNING,
    SPELL_TELEPORT, SPELL_CURE, SPELL_MASSCURE, SPELL_RESURRECT, SPELL_RESURRECTTRUE,
    SPELL_HASTE, SPELL_MASSHASTE, SPELL_SLOW, SPELL_MASSSLOW, SPELL_BLIND, SPELL_BLESS,
    SPELL_MASSBLESS, SPELL_STONESKIN, SPELL_STEELSKIN, SPELL_CURSE, SPELL_MASSCURSE,
    SPELL_HOLYWORD, SPELL_HOLYSHOUT, SPELL_ANTIMAGIC, SPELL_DISPEL, SPELL_MASSDISPEL,
    SPELL_ARROW, SPELL_BERSERKER, SPELL_ARMAGEDDON, SPELL_ELEMENTALSTORM, SPELL_METEORSHOWER,
    SPELL_PARALYZE, SPELL_HYPNOTIZE, SPELL_COLDRAY, SPELL_COLDRING, SPELL_DISRUPTINGRAY,
    SPELL_DEATHRIPPLE, SPELL_DEATHWAVE, SPELL_DRAGONSLAYER, SPELL_BLOODLUST, SPELL_ANIMATEDEAD,
    SPELL_MIRRORIMAGE, SPELL_SHIELD, SPELL_MASSSHIELD, SPELL_SUMMONEELEMENT, SPELL_SUMMONAELEMENT,
    SPELL_SUMMONFELEMENT, SPELL_SUMMONWELEMENT, SPELL_EARTHQUAKE, SPELL_VIEWMINES,
    SPELL_VIEWRESOURCES, SPELL_VIEWARTIFACTS, SPELL_VIEWTOWNS, SPELL_VIEWHEROES, SPELL_VIEWALL,
    SPELL_IDENTIFYHERO, SPELL_SUMMONBOAT, SPELL_DIMENSIONDOOR, SPELL_TOWNGATE, SPELL_TOWNPORTAL,
    SPELL_VISIONS, SPELL_HAUNT, SPELL_SETEGUARDIAN, SPELL_SETAGUARDIAN, SPELL_SETFGUARDIAN,
    SPELL_SETWGUARDIAN, SPELL_RANDOM, SPELL_RANDOM1, SPELL_RANDOM2, SPELL_RANDOM3, SPELL_RANDOM4,
    SPELL_RANDOM5, SPELL_PETRIFY,
    SPELL_COUNT
};

/* Spell properties (spell.cpp). */
enum {
    SPF_COMBAT = 0x0001, SPF_DAMAGE = 0x0002, SPF_FRIENDS = 0x0004, SPF_ENEMIES = 0x0008,
    SPF_MASS = 0x0010, SPF_SINGLE = 0x0020, SPF_NOFOCUS = 0x0040, SPF_MIND = 0x0080,
    SPF_ELEMENTAL = 0x0100, SPF_FIRE = 0x0200, SPF_COLD = 0x0400, SPF_ALIVE = 0x0800,
    SPF_UNDEAD = 0x1000, SPF_RESTORE = 0x2000, SPF_RESURRECT = 0x4000, SPF_SUMMON = 0x8000
};
typedef struct {
    const char *name;
    uint8_t cost;      /* spell points (without artifact reductions) */
    uint8_t extra;     /* extraValue: damage per power, HP per power, speed bonus... */
    uint8_t level;     /* 1..5, 0 = not in spell books */
    uint8_t sprite;    /* SPELLS.ICN index (Spell::IndexSprite) */
    uint16_t flags;    /* SPF_* */
} SpellInfo;
extern const SpellInfo spell_table[]; /* SPELL_COUNT entries; use spell_info */
static inline const SpellInfo *spell_info(unsigned spell) { return &spell_table[spell < SPELL_COUNT ? spell : SPELL_NONE]; }
/* Spell::spellPoints(hero): the cost with the hero's artifact reductions (hero may be NULL). */
unsigned spell_cost(unsigned spell, const HeroStats *hero);

/* --- setup --- */

typedef struct {
    const HeroStats *hero; /* the commanding hero, NULL for none (monsters, unguarded garrison) */
    Army army;             /* the troops; the battle works on its own copy */
    uint8_t color;         /* C_*, for the renderer (banner colours); C_NONE for neutral monsters */
    uint8_t human;         /* controlled by a human player (else AI) */
    uint8_t spread;        /* Army::isSpreadFormation (default 1); 0 = grouped */
    int8_t morale_bonus;   /* morale from visited objects and the castle (action_morale_bonus) */
    int8_t luck_bonus;     /* luck from visited objects and the castle (action_luck_bonus) */
    uint8_t in_castle;     /* a hero defending a castle cannot retreat */
    uint8_t captain;       /* hero is the castle's captain (battle_captain_stats): it casts spells
                            * and lends its skills, but cannot retreat or surrender, gives no
                            * +500 experience and is never "lost" */
    int8_t power_bonus;    /* spell power from the castle the hero defends (Necromancer Storm +2) */
    uint8_t necro_shrines; /* the kingdom's Necromancy shrines (Skill::GetNecromancyBonus) */
    uint8_t can_rehire;    /* AI retreat logic: the hero could be hired again (not the last hero
                            * without castles; see AI::BattlePlanner::planUnitTurn) */
    uint32_t gold;         /* the kingdom's gold (surrender must be affordable) */
    uint8_t at_sea;        /* the hero fights from a boat (Heroes::SHIPMASTER): the Masthead counts */
} BattleSide;

typedef struct {
    BattleSide side[2];    /* [0] attacker (left), [1] defender (right) */
    uint16_t ground;       /* G_* (ground.h) of the battle tile: obstacles and background */
    uint8_t graveyard;     /* the tile holds a graveyard (its own obstacle set) */
    uint8_t siege;         /* the defender is in a castle (BUILD_CASTLE): walls, towers, catapult,
                            * moat, bridge, no obstacles. Needs castle_buildings and castle_race. */
    uint8_t town;          /* the battle is for a town/castle: +500 attacker experience */
    uint8_t castle_race;   /* siege: R_* of the castle (Knight: Fortifications make 3-hit walls) */
    uint8_t castle_count;  /* siege: Castle::CountBuildings (castle_count_buildings): tower strength */
    uint32_t castle_buildings; /* siege: the castle's BUILD_* bits (turrets, moat, mage guild...) */
    uint8_t difficulty;    /* DIFF_* (castle.h): AI battle logic and retreat ratio */
    uint32_t obstacle_seed;/* fheroes2 seeds obstacles with world seed + tile index: pass that
                            * for stable obstacles per tile; 0 = draw from the battle seed */
} BattleSetup;

/* --- state --- */

typedef struct {
    uint8_t monster;   /* MON_* */
    uint8_t side;      /* army: 0 attacker, 1 defender */
    uint8_t slot;      /* army slot 0..4, 0xFF for summoned units */
    uint8_t reflect;   /* faces left (defenders); for wide units the tail is then on the right */
    int8_t head, tail; /* cells; tail -1 for one-cell units. Dead units keep their last cells
                        * (the graveyard) */
    uint16_t count;    /* alive */
    uint16_t initial;  /* at the start (_initialCount) */
    uint16_t max_count;/* _maxCount (can grow with Soul Eater) */
    uint16_t dead;     /* _deadCount */
    uint32_t hp;       /* total hit points left; the top creature has hp - (count-1)*monster hp */
    uint8_t shots;     /* left */
    uint8_t disrupt;   /* Disrupting Rays applied */
    uint8_t blind_ret; /* _blindRetaliation */
    int8_t mirror;     /* the Mirror Image partner (owner <-> image), -1 none */
    uint32_t modes;    /* BU_* */
    uint32_t aff;      /* modes with a duration (ModesAffected) */
    uint8_t dur[32];   /* duration in rounds per mode bit */
    uint16_t grave;    /* death order (0 = alive or never died): last on top of the graveyard */
} BattleUnit;

typedef struct {
    uint8_t cell;      /* main cell (two-cell obstacles also block cell + 1) */
    uint8_t cobj;      /* COBJ00xx.ICN number: 0..31 */
} BattleObstacle;

typedef struct {
    uint8_t has_hero, human, color, captain; /* captain: hero is the castle's captain */
    HeroStats hero;    /* copy; spell points are spent from hero.spell_points */
    uint8_t attack, defense, power, knowledge;
    int8_t morale, luck;
    uint8_t cast_this_round; /* Heroes::SPELLCASTED */
    uint8_t result;    /* BR_* */
    uint8_t in_castle, necro_shrines, can_rehire;
    uint32_t gold;
} BattleForce;

typedef struct {
    int8_t unit, head, tail;
    uint8_t speed, wide, flying;
    uint16_t gen;
    uint32_t cost[2 * BATTLE_CELLS]; /* node = head * 2 + (head < tail); the moat costs 65535 */
    uint8_t dist[2 * BATTLE_CELLS];
    int16_t from[2 * BATTLE_CELLS];  /* -1 none, -2 the start */
} BattlePathCache;

/* --- sieges (battle_siege.c) ---
 *
 * In a siege (BattleSetup.siege, Battle.siege.active) the right part of the board is the
 * castle: fheroes2 Arena constants. Cell numbers (y * 11 + x):
 *   walls            8 (WALL1, top), 29 (WALL2), 73 (WALL3), 96 (WALL4, bottom): impassable
 *                    until destroyed (condition 0)
 *   archer towers    19 (top: TOWER1, turret BT_LEFT if built), 85 (bottom: TOWER2, BT_RIGHT):
 *                    never passable
 *   gate towers      40 (top), 62 (bottom): the towers flanking the bridge, never passable
 *   gate / bridge    50: passable when the bridge is down or destroyed, and for the defender's
 *                    units (the bridge lowers for them) while nobody stands or lies on 49/50
 *   bridge (moat)    49: the drawbridge's cell over the moat
 *   moat             7, 18, 28, 39, 49, 61, 72, 84, 95 (49 only while the bridge is up for that
 *                    unit, or always for flyers): with BUILD_MOAT a walking unit has to stop
 *                    in it, can only attack from where it stands, and has defense - 3
 *   catapult         77 (the attacker's catapult stands there; impassable)
 *   the central tower (the keep, BT_CENTER) stands behind the board (port at 560,170)
 * Inside the walls (battle_is_castle_cell) are 8-10, 20-21, 29-32, 41-43, 51-54, 63-65,
 * 73-76, 86-87, 96-98. A siege has no obstacles (nobst 0, covr 0); the castle cells are
 * Battle.obj 0x40 (blocked) like the hidden parts of obstacles, so draw them from BattleSiege.
 *
 * Every round the catapult shoots (BE_CATAPULT, when the attacker's first unit of the round is
 * about to act) and the towers (BE_TOWER: keep, left turret, right turret, when the defender's
 * first unit is about to act); both come before that unit's BE_TURN, or at the end of the
 * round if no unit of that side can act. Shooters outside the walls do half damage to units
 * inside (Arena::IsShootingPenalty: not with Archery or the Golden Bow, not through a broken
 * wall section; battle_shot_penalty for the cursor). */

/* fheroes2 CastleDefenseStructure */
enum {
    BS_NONE, BS_WALL1, BS_WALL2, BS_WALL3, BS_WALL4,
    BS_TOWER1,              /* the top archer tower (cell 19), carries the left turret */
    BS_TOWER2,              /* the bottom archer tower (cell 85), carries the right turret */
    BS_BRIDGE,              /* the drawbridge (cells 49/50) */
    BS_CENTRAL_TOWER,       /* the keep */
    BS_TOP_BRIDGE_TOWER,    /* cell 40 (Earthquake only) */
    BS_BOTTOM_BRIDGE_TOWER, /* cell 62 (Earthquake only) */
    BS_COUNT
};
/* fheroes2 TowerType: index into BattleSiege.tower / tu */
enum { BT_LEFT, BT_CENTER, BT_RIGHT };
/* BattleSiege.tower[] */
enum { BTS_NONE, BTS_ACTIVE, BTS_DESTROYED };
/* BattleSiege.bridge */
enum { BRIDGE_UP, BRIDGE_DOWN, BRIDGE_DESTROYED };

#define SIEGE_CELL_CATAPULT 77
#define SIEGE_CELL_GATE 50
#define SIEGE_CELL_BRIDGE 49

typedef struct {
    uint8_t active;         /* a siege; everything below is 0 otherwise */
    uint8_t moat;           /* BUILD_MOAT: the moat cells slow and weaken units */
    uint8_t wall_max;       /* initial wall condition: 3 with Knight Fortifications, else 2 */
    /* Condition per structure (BS_*), the sprite stage for the renderer:
     *  WALL1..4: wall_max (intact) .. 1 (damaged), 0 = destroyed (rubble, passable);
     *  TOWER1/TOWER2 (the archer tower cells 19/85): 2 intact, 1 upper part destroyed (also
     *    the turret on it, see tower[]);
     *  TOP/BOTTOM_BRIDGE_TOWER (40/62): 2 intact, 1 damaged by Earthquake;
     *  BRIDGE: 1, 0 = destroyed; CENTRAL_TOWER: 1, 0 = destroyed. */
    uint8_t cond[BS_COUNT];
    uint8_t tower[3];       /* BT_*: BTS_NONE (not built), BTS_ACTIVE, BTS_DESTROYED. The keep
                             * always exists in a castle; the turrets need BUILD_LEFT/RIGHTTURRET */
    uint8_t bridge;         /* BRIDGE_* (down: lowered for a defender unit on 49/50) */
    uint8_t catapult;       /* the attacker has a catapult (it has a hero): shots per round */
    uint8_t cat_double;     /* chance (%) of a double-damage shot (Ballistics) */
    uint8_t cat_miss;       /* the catapult can miss (25%): no Ballistics */
    uint8_t tower_bonus;    /* attack bonus of the tower archers: mage guild level */
    uint8_t cat_acted, towers_acted; /* this round */
    uint16_t tower_count[3];/* archers in each tower (Tower: min(buildings, 20), turrets half, >= 1) */
    BattleUnit tu[3];       /* the towers as units (BU_TOWER, side 1, not on the board) */
} BattleSiege;

typedef struct {
    BattleUnit u[BATTLE_MAX_UNITS];
    uint8_t nunits;
    int8_t at[BATTLE_CELLS];   /* unit index on each cell, -1 */
    uint8_t obj[BATTLE_CELLS]; /* Cell::GetObject: 0 free, 0x40 blocked, 0x80 + n COBJ00n0 here */
    uint8_t nobst;
    BattleObstacle obst[BATTLE_MAX_OBSTACLES];
    uint8_t covr;              /* COVR00xx.ICN number 1..24 drawn over the board, 0 = none */
    uint16_t ground;
    BattleForce f[2];
    uint16_t round;            /* Arena::GetTurnNumber, from 1 */
    int8_t cur;                /* the unit to act, -1 when the battle is over */
    uint8_t last_side;         /* army of the last unit that acted (0xFF none) */
    uint8_t over;
    uint8_t town, difficulty;
    uint8_t turns_left;        /* AI: rounds left without deaths before the attacker retreats */
    uint32_t dead_prev[2];
    uint32_t rng;
    uint16_t gen, grave_seq;
    uint32_t used_spells[3];   /* spells cast in the battle (for Eagle Eye, TODO) */
    uint32_t surrender_gold;
    uint8_t pc_next;
    BattlePathCache pc[2];     /* pathfinder results (mutable cache, also for const queries) */
    BattleSiege siege;
} Battle;

/* --- events --- */

enum {
    BE_ROUND,         /* a = new round number (units' durations went down, trolls regenerated) */
    BE_TURN,          /* unit's turn begins */
    BE_MORALE_GOOD,   /* unit acts again */
    BE_MORALE_BAD,    /* unit loses its turn */
    BE_LUCK_GOOD,     /* unit's next strike does double damage */
    BE_LUCK_BAD,      /* unit's next strike does half damage */
    BE_MOVE,          /* unit walks: path[] = successive head cells (a wide unit stepping onto its
                       * own tail turns around); a, b = final head, tail */
    BE_FLY,           /* unit flies to head a, tail b */
    BE_FACE,          /* unit now faces a = reflect (left) */
    BE_ATTACK,        /* unit strikes target (BEF_RANGED / BEF_RETALIATION / BEF_DOUBLE);
                       * a = attacked cell, b = BD_* direction (melee) */
    BE_DAMAGE,        /* unit takes value damage from target (attacker or -1 for a spell),
                       * value2 = killed; BEF_DIED if the stack died */
    BE_HALVING,       /* unit (Genie) destroys half the enemy stack target */
    BE_DRAIN,         /* unit regains value2 creatures (Vampire Lord drain, Ghost soul eater) */
    BE_SPELL,         /* a = spell, b = target cell (-1); unit = monster casting it after an
                       * attack, or -1 for the hero of side */
    BE_RESIST,        /* unit resisted spell a */
    BE_SPELL_APPLY,   /* spell a affects unit (mode, cure: value = HP restored, resurrect:
                       * value2 = creatures raised) */
    BE_TELEPORT,      /* unit moved to head a, tail b by Teleport */
    BE_SUMMON,        /* unit appears: a summoned elemental, or (target >= 0) the mirror image
                       * of target (it slides out of it) */
    BE_DIED,          /* unit's stack is dead (a mirror image vanishes: hit, its owner died, or
                       * the spell ran out) */
    BE_SKIP,          /* unit skips its turn */
    BE_EXPIRE,        /* a spell on unit ran out: value = BU_* mode removed */
    BE_RETREAT,       /* side's hero retreats */
    BE_SURRENDER,     /* side's hero surrenders, paying value gold */
    BE_OVER,          /* the battle is over: side = winner (0xFF none) */
    /* sieges: */
    BE_CATAPULT,      /* one catapult shot (side 0): a = target BS_*, b = 1 hit / 0 miss,
                       * value = damage if hit (1, 2 = double damage), value2 = cond[a] after
                       * the shot (BattleSiege.cond: a destroyed turret leaves its archer tower
                       * at 1); BEF_DESTROYED: this shot destroyed it (a BE_DESTROYED follows). The shots of one volley come one after the other; animate
                       * each (Catapult::GetTargetPosition: battle_siege_target_point). */
    BE_TOWER,         /* a tower shoots: a = tower BT_*, unit = the unit hit, value = damage,
                       * value2 = killed, BEF_DIED if the stack died (a BE_DIED follows) */
    BE_EARTHQUAKE,    /* after BE_SPELL(Earthquake): one per structure damaged, a = BS_*,
                       * value = damage, value2 = cond[a] after; BEF_DESTROYED as BE_CATAPULT.
                       * The archer tower cells and the gate towers (2 -> 1) are only damaged */
    BE_DESTROYED,     /* structure a (BS_*) destroyed: a wall section becomes passable rubble, a
                       * turret / the keep stops shooting (tower[] = BTS_DESTROYED, the archer
                       * tower cell loses its top), the bridge is gone for good (gate passable) */
    BE_BRIDGE         /* the drawbridge moves for unit: a = BRIDGE_DOWN (lowered before it steps
                       * onto 49/50) or BRIDGE_UP (raised again once 49/50 are free); value = the
                       * number of steps of the unit's BE_MOVE path done before it (a BE_BRIDGE
                       * DOWN comes before that BE_MOVE / BE_FLY, a BE_BRIDGE UP after it) */
};
#define BEF_RANGED      0x01
#define BEF_RETALIATION 0x02
#define BEF_DOUBLE      0x04
#define BEF_DIED        0x08
#define BEF_DESTROYED   0x10 /* BE_CATAPULT / BE_EARTHQUAKE: the structure was destroyed */

typedef struct {
    uint8_t type, flags;
    int8_t unit, target;
    uint8_t side;
    uint8_t npath;
    int16_t a, b;
    uint32_t value, value2;
    int8_t path[BATTLE_MAX_PATH];
} BattleEvent;

#define BATTLE_MAX_EVENTS 96
typedef struct {
    int n;             /* events recorded */
    int lost;          /* events dropped for lack of room */
    BattleEvent ev[BATTLE_MAX_EVENTS];
} BattleEvents;

/* --- commands --- */

enum {
    BC_MOVE,       /* cell: destination head cell (battle_move_head turns a clicked cell into it) */
    BC_ATTACK,     /* melee or, for archers that are not blocked, a shot: target = unit index,
                    * cell = head cell to attack from (-1 = where the unit stands), tcell = the
                    * attacked cell of the target (-1 = its head / automatic), dir = BD_* from
                    * the attacking cell towards tcell (-1 = automatic). For a shot only target
                    * and tcell matter (Lich: the cell aimed at). See battle_attack_command. */
    BC_SKIP,       /* skip the unit's turn (HoMM2 has no Wait / Defend: DEFEND is SKIP) */
    BC_CAST,       /* the hero casts spell at cell (Teleport: cell = unit's cell, dest = cell to
                    * go to). Does not end the unit's turn. */
    BC_RETREAT,
    BC_SURRENDER
};
#define BC_SHOOT BC_ATTACK
#define BC_DEFEND BC_SKIP

typedef struct {
    uint8_t type;
    int8_t target, cell, tcell, dir;
    uint8_t spell;
    int8_t dest;
    uint8_t then;  /* BC_RETREAT / BC_SURRENDER after this command (AI farewell spell), 0 none */
} BattleCommand;

enum {
    BATTLE_OK = 0,
    BATTLE_ERR_INVALID = -1,     /* the command is not possible now */
    BATTLE_ERR_UNSUPPORTED = -2, /* a rule that is not implemented (siege, Mirror Image...) */
    BATTLE_ERR_OVER = -3         /* the battle is over */
};

/* --- result --- */

enum { BR_LOSS = 0x01, BR_RETREAT = 0x02, BR_SURRENDER = 0x04, BR_WINS = 0x80 };

typedef struct {
    uint8_t winner;          /* 0 attacker, 1 defender, 0xFF none */
    uint8_t res[2];          /* BR_* per side */
    uint32_t exp[2];         /* experience each side's hero gains (Result::attackerExperience..),
                              * for herostats_add_experience */
    Army army[2];            /* survivors in their original slots (Force::syncOriginalArmy) */
    uint16_t killed[2][ARMY_SLOTS]; /* creatures lost per original slot */
    uint16_t spell_points[2];/* the heroes' spell points left */
    uint32_t necro_dead;     /* numOfDeadUnitsForNecromancy of the losing army */
    uint16_t raised;         /* Skeletons the winner's Necromancy raises (already in army[w]) */
    uint32_t surrender_gold; /* paid by the surrendering side to the other */
    uint8_t hero_lost[2];    /* the side's hero lost without retreating or surrendering: it is
                              * gone from the map; its artifacts go to the winning hero
                              * (fight_transfer_artifacts). Never set for a captain. */
    uint32_t used_spells[3]; /* spells cast by either side */
    uint32_t learned[3];     /* spells the winner's Eagle Eye learns (not yet in its book) */
} BattleResult;

/* --- API --- */

/* Set up a battle (Arena constructor and Force placement, obstacles; the first unit's turn).
 * The battle draws its random numbers from its own state seeded from *seed (which advances).
 * ev (may be NULL) receives the events before the first unit's turn (morale).
 * Returns BATTLE_OK, BATTLE_ERR_INVALID if an army is empty. */
int battle_init(Battle *b, const BattleSetup *s, uint32_t *seed, BattleEvents *ev);

/* The unit whose turn it is (NULL when the battle is over) and its index. */
const BattleUnit *battle_current(const Battle *b);
static inline int battle_current_index(const Battle *b) { return b->cur; }
/* The current unit is controlled by the AI (its side is not human, or it is berserk). */
int battle_current_is_ai(const Battle *b);

/* Unit queries. */
int battle_unit_valid(const BattleUnit *u);                     /* alive */
unsigned battle_unit_speed(const Battle *b, int unit);         /* Unit::GetSpeed(true, false): with Haste/Slow */
unsigned battle_unit_attack(const Battle *b, int unit);        /* with hero and spells */
unsigned battle_unit_defense(const Battle *b, int unit);
unsigned battle_unit_top_hp(const Battle *b, int unit);        /* hit points of the top creature */
int battle_unit_morale(const Battle *b, int unit);             /* Unit::GetMorale: -3..3 */
int battle_unit_luck(const Battle *b, int unit);               /* Unit::GetLuck: -3..3 */
int battle_unit_flying(const Battle *b, int unit);
int battle_unit_can_shoot(const Battle *b, int unit);          /* archer with shots, not blocked */
int battle_unit_at(const Battle *b, int cell);                 /* unit index on a cell, -1 */

/* For the current unit, per cell: bit 0 = moving there is possible (Position::GetReachable),
 * bit 1 = an enemy that can be attacked (shot, or melee from some direction), bit 2 = the unit
 * itself. Returns the number of cells with bit 0. */
#define BRC_MOVE 1
#define BRC_ATTACK 2
#define BRC_SELF 4
int battle_reachable(const Battle *b, uint8_t cells[BATTLE_CELLS]);
/* The head cell the current unit moves its head to when the player clicks cell (wide units
 * may put their tail there), -1 if it cannot go there. */
int battle_move_head(const Battle *b, int cell);
/* The attack directions (BA_* bits) from which the current unit can attack the enemy on cell
 * (Interface::GetBattleCursor); 0 if none (or the unit shoots: see battle_unit_can_shoot). */
unsigned battle_attack_dirs(const Battle *b, int cell);
/* Build the BC_ATTACK command for attacking the enemy on cell from side dir (BA_*), or for
 * shooting at it (dir ignored). 1 if valid. */
int battle_attack_command(const Battle *b, int cell, unsigned dir, BattleCommand *out);
/* Whether the current side's hero can cast spell now (book, points, once per round, Sphere of
 * Negation, a target somewhere) and, with cell >= 0, at that cell. */
int battle_can_cast(const Battle *b, unsigned spell, int cell);
/* The surrender price for the current side (Force::GetSurrenderCost), 0 if it cannot surrender. */
uint32_t battle_surrender_cost(const Battle *b);
int battle_can_retreat(const Battle *b);

/* Apply a command for the current unit / side and run the battle on to the next unit that
 * has to act. ev (may be NULL) is cleared and receives what happened in order. */
int battle_command(Battle *b, const BattleCommand *cmd, BattleEvents *ev);

/* The AI's command for the current unit (AI::BattlePlanner::BattleTurn). Deterministic, does
 * not change the battle. Returns BATTLE_OK or BATTLE_ERR_OVER. */
int battle_ai_command(const Battle *b, BattleCommand *out);
/* Settings::BattleAutoSpellcast: in auto combat the AI casts the human heroes' spells too
 * (default on). The computer players' heroes always may. */
void battle_set_auto_spellcast(int on);

/* 1 if the battle is over, with r (may be NULL) filled in: winner, experience, survivors,
 * Necromancy (the raised Skeletons are added to the winner's army in r). */
int battle_over(const Battle *b, BattleResult *r);

/* Resolve a battle without UI, both sides by the AI (AI vs AI, quick combat). log (may be
 * NULL) is called with each command's events. Returns the number of commands applied. */
typedef void (*BattleLogFn)(const Battle *b, const BattleCommand *cmd, const BattleEvents *ev, void *ctx);
int battle_auto(Battle *b, BattleResult *r, BattleLogFn log, void *ctx);

/* --- sieges --- */

/* Captain::LoadDefaults for a castle of race R_*: the captain's primary skills (Knight and
 * Barbarian 1/1/1/1, the others 0/0/2/2), a spell book with the race's initial spell (Sorceress
 * Bless, Warlock Curse, Wizard Stoneskin, Necromancer Haste), full spell points (Captain::
 * ActionAfterBattle restores them after every battle). No artifacts, no secondary skills.
 * name: the castle's name (fheroes2 shows "Captain of <castle>"), may be NULL. */
void battle_captain_stats(HeroStats *out, unsigned race, const char *name);

/* Catapult::GetTargetPosition: the screen point (640x480 battle screen) a catapult shot at
 * target (BS_*) lands on when it hits, or the point it lands on when it misses. */
void battle_siege_target_point(unsigned target, int hit, int *x, int *y);
/* Tower::GetPortPosition: where tower t (BT_*) shoots from. */
void battle_tower_port(unsigned t, int *x, int *y);
/* Board::isMoatIndex for the current unit (and the moat built), Board::isCastleIndex,
 * Board::isOutOfWallsIndex. */
int battle_is_moat_cell(const Battle *b, int cell);
int battle_is_castle_cell(int cell);
int battle_is_out_of_walls_cell(int cell);
/* Arena::IsShootingPenalty: the current unit's shot at the unit on cell is halved by the
 * castle walls (the broken-arrow cursor). */
int battle_shot_penalty(const Battle *b, int cell);

/* --- board geometry (Battle::Board) --- */
int battle_cell_valid(int cell);
int battle_cell_dir_valid(int cell, unsigned dir);
int battle_cell_neighbour(int cell, unsigned dir);  /* -1 if none */
unsigned battle_cell_direction(int from, int to);   /* BD_*, BD_CENTER if equal */
unsigned battle_cell_distance(int a, int b);
unsigned battle_reflect_dir(unsigned dir);
/* Cell::SetArea with area (0, 0): the cell's rectangle in the 640x480 battle screen (44x52). */
void battle_cell_rect(int cell, int *x, int *y);

#endif
