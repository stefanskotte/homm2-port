/* Internals shared by the battle modules (battle*.c). Not for the renderer. */
#ifndef H2_BATTLE_INT_H
#define H2_BATTLE_INT_H

#include <stdint.h>

#include "battle.h"
#include "monster.h"

/* AI values (fheroes2 doubles) in fixed point: 1000 = 1.0. */
typedef int64_t bval;
#define BV_ONE 1000

#define SIDE_NONE 2 /* current "colour" of a berserk unit: enemy of everybody */
#define NO_SLOT 0xFF

/* --- soft double (battle_unit.c): IEEE 754 binary64 arithmetic in integers, positive
 * finite values only, round to nearest even. Used where fheroes2 rounds through double and
 * the integer result depends on it (damage, surrender cost). --- */
typedef struct {
    uint64_t m; /* 0, or 2^52 <= m < 2^53 */
    int e;      /* value = m * 2^e */
} SDbl;
SDbl sd_from_u(uint64_t v);
SDbl sd_from_bits(uint64_t bits);           /* an IEEE double bit pattern (positive, normal) */
SDbl sd_mul(SDbl a, SDbl b);
SDbl sd_mul_u(SDbl a, uint32_t v);          /* a * (double)v */
SDbl sd_div_u(SDbl a, uint32_t v);          /* a / (double)v */
SDbl sd_add(SDbl a, SDbl b);
SDbl sd_scale2(SDbl a, int k);              /* exact a * 2^k */
uint32_t sd_trunc_u32(SDbl a);              /* saturating truncation */

/* --- board geometry (battle_board.c) --- */
/* The geometry as tables (battle_board.c, made at the first use), the lookups inline: the
 * battle AI's inner loops ask for them all the time. */
extern int8_t bd_nb_tab[BATTLE_CELLS][6];  /* neighbour per direction bit index (BD_TOP_LEFT = 0), -1 */
extern uint8_t bd_valid_tab[BATTLE_CELLS]; /* BD_* bits of the valid directions */
extern uint8_t bd_dist_tab[BATTLE_CELLS][BATTLE_CELLS];
extern int8_t bd_dir_index[BD_CENTER];     /* a single direction bit -> 0..5, else -1 */
extern int bd_tab_ok;
void bd_tab_init(void);
static inline int bd_valid(int i) { return i >= 0 && i < BATTLE_CELLS; }
static inline int bd_dir_valid(int i, unsigned d)
{
    if (!bd_valid(i))
        return 0;
    if (d == BD_CENTER)
        return 1;
    if (!bd_tab_ok)
        bd_tab_init();
    return d < BD_CENTER && bd_dir_index[d] >= 0 && (bd_valid_tab[i] & d);
}
static inline int bd_neighbour(int i, unsigned d) /* -1 if none */
{
    if (!bd_valid(i))
        return -1;
    if (d == BD_CENTER)
        return i;
    if (!bd_tab_ok)
        bd_tab_init();
    return d < BD_CENTER && bd_dir_index[d] >= 0 ? bd_nb_tab[i][bd_dir_index[d]] : -1;
}
static inline unsigned bd_distance(int a, int b)
{
    if (!bd_valid(a) || !bd_valid(b))
        return 0;
    if (!bd_tab_ok)
        bd_tab_init();
    return bd_dist_tab[a][b];
}
/* BD_* of b seen from a, BD_CENTER if a == b, BD_UNKNOWN */
static inline unsigned bd_direction(int a, int b)
{
    unsigned d;
    if (!bd_valid(a) || !bd_valid(b))
        return BD_UNKNOWN;
    if (a == b)
        return BD_CENTER;
    if (!bd_tab_ok)
        bd_tab_init();
    for (d = 0; d < 6; d++)
        if (bd_nb_tab[a][d] == b)
            return 1u << d;
    return BD_UNKNOWN;
}
int bd_near(int a, int b);
unsigned bd_reflect(unsigned d);
static inline int bd_left_side(unsigned d) { return (d & (BD_TOP_LEFT | BD_LEFT | BD_BOTTOM_LEFT)) != 0; }
static inline int bd_right_side(unsigned d) { return (d & (BD_TOP_RIGHT | BD_RIGHT | BD_BOTTOM_RIGHT)) != 0; }
/* positions: head and tail (-1 for one-cell units) */
unsigned pos_distance(int h1, int t1, int h2, int t2);
unsigned pos_cell_distance(int h, int t, int c);
static inline int bd_around(int c, int8_t out[6])
{
    int n = 0, d;
    if (!bd_valid(c))
        return 0;
    if (!bd_tab_ok)
        bd_tab_init();
    for (d = 0; d < 6; d++)
        if (bd_nb_tab[c][d] >= 0)
            out[n++] = bd_nb_tab[c][d];
    return n;
}
int pos_around(int h, int t, int8_t out[8]);
int bd_distance_indexes(int c, unsigned r, int8_t *out); /* without c; up to 3r(r+1) */
int pos_distance_indexes(int h, int t, unsigned r, int8_t *out); /* sorted, without h, t */
int bd_move_wide_indexes(int head, int reflect, int8_t out[4]);
unsigned bd_edge_distance(int i, int from_right); /* GetDistanceFromBoardEdgeAlongXAxis */
int bd_px_x(int i);                               /* Cell rect x */
void board_obstacles(Battle *b, unsigned ground, int graveyard, uint32_t *rng);

/* --- units (battle_unit.c) --- */
static inline const MonsterInfo *um(const BattleUnit *u) { return monster_info(u->monster); }
static inline int u_valid(const BattleUnit *u) { return u->count > 0; }
static inline int u_has(const BattleUnit *u, uint32_t mf) { return (um(u)->flags & mf) != 0; }
static inline int u_wide(const BattleUnit *u) { return u_has(u, MF_DOUBLE_HEX_SIZE); }
static inline int u_archer(const BattleUnit *u) { return u->shots > 0; }
static inline int u_mode(const BattleUnit *u, uint32_t m) { return (u->modes & m) != 0; }
static inline int u_immovable(const BattleUnit *u) { return u_mode(u, BU_BLIND | BU_PARALYZE_MAGIC); }
static inline int u_affected_by_morale(const BattleUnit *u) { return !u_has(u, MF_UNDEAD | MF_ELEMENTAL); }
static inline const BattleUnit *U(const Battle *b, int i) { return &b->u[i]; }
const HeroStats *u_commander(const Battle *b, const BattleUnit *u);
int u_cur_side(const BattleUnit *u);              /* GetCurrentColor: SIDE_NONE if berserk */
int u_cur_or_army_side(const BattleUnit *u);
int u_flying(const BattleUnit *u);
unsigned u_speed2(const BattleUnit *u, int skip_standing, int skip_moved);
static inline unsigned u_speed(const BattleUnit *u) { return u_speed2(u, 0, 0); }
unsigned u_attack(const Battle *b, const BattleUnit *u);
unsigned u_defense(const Battle *b, const BattleUnit *u);
int u_morale(const Battle *b, const BattleUnit *u);
int u_luck(const Battle *b, const BattleUnit *u);
int u_hand_fighting(const Battle *b, const BattleUnit *u);
int u_hand_fighting2(const BattleUnit *a, const BattleUnit *d);
int u_double_attack(const Battle *b, const BattleUnit *u);
int u_retaliation_allowed(const BattleUnit *u);
unsigned u_monster_hp(const BattleUnit *u);
int u_have_damage(const BattleUnit *u);
uint32_t u_missing_hp(const BattleUnit *u);
uint32_t u_count_from_hp(const BattleUnit *u, uint32_t hp);
uint32_t u_calc_damage(const Battle *b, const BattleUnit *a, const BattleUnit *e, uint32_t base);
uint32_t u_min_damage(const Battle *b, const BattleUnit *a, const BattleUnit *e);
uint32_t u_max_damage(const Battle *b, const BattleUnit *a, const BattleUnit *e);
uint32_t u_potential_damage(const Battle *b, const BattleUnit *a, const BattleUnit *e);
uint32_t u_get_damage(Battle *b, const BattleUnit *a, const BattleUnit *e);
uint32_t u_how_many_killed(const BattleUnit *u, uint32_t dmg);
uint32_t u_estimate_retaliation(const BattleUnit *u, uint32_t taken);
bval u_threat(const Battle *b, const BattleUnit *attacker, const BattleUnit *defender);
bval u_strength(const Battle *b, const BattleUnit *u);         /* Troop::GetStrength, milli */
bval u_monster_strength(const Battle *b, const BattleUnit *u); /* one creature */
void u_add_affection(BattleUnit *u, uint32_t mode, unsigned duration);
void u_remove_affection(BattleUnit *u, uint32_t mode);
void u_replace_affection(BattleUnit *u, uint32_t old_mode, uint32_t mode, unsigned duration);
uint32_t u_apply_damage_raw(Battle *b, int ui, uint32_t dmg);  /* _applyDamage: killed */
uint32_t u_resurrect(BattleUnit *u, uint32_t points, int allow_exceed, int temporary);
void u_set_random_morale(Battle *b, BattleUnit *u);
void u_set_random_luck(Battle *b, BattleUnit *u);
int u_spell_caster(const BattleUnit *u, unsigned *spell, unsigned *percent);

/* placing units on the board (battle.c); every change bumps b->gen (pathfinder cache) */
void unit_lift(Battle *b, int ui);
void unit_put(Battle *b, int ui);
void unit_set_pos(Battle *b, int ui, int head, int tail);
void unit_set_reflect(Battle *b, int ui, int reflect);
void unit_face_x(Battle *b, int ui, int x);  /* UpdateDirection(rect): face towards pixel x */
void unit_face_default(Battle *b, int ui);   /* UpdateDirection(): attackers right, defenders left */
int unit_rect_x(const BattleUnit *u);

/* --- positions and pathfinder (battle_path.c) --- */
/* Position::GetPosition: 1 if the unit could stand with a cell at dst (head/tail out). */
int pos_get(const Battle *b, int ui, int dst, int *head, int *tail);
/* Position::GetReachable (speed < 0: this turn with the unit's own speed). */
int pos_reachable(const Battle *b, int ui, int dst, int speed, int *head, int *tail);
int bpath_reachable(const Battle *b, int ui, int head, int tail, int on_turn);
unsigned bpath_cost(const Battle *b, int ui, int head, int tail);
unsigned path_dist(const Battle *b, int ui, int head, int tail);
int bpath_build(const Battle *b, int ui, int head, int tail, int8_t *out); /* path length */
int bpath_closest(const Battle *b, int ui, int head, int tail, int *oh, int *ot);
int bpath_all_moves(const Battle *b, int ui, uint8_t mask[BATTLE_CELLS]);  /* heads */
int can_attack_from_cell(const Battle *b, int ui, int from);
int can_attack_target_from(const Battle *b, int ai, int ti, int dst);

/* --- spells (battle_spell.c) --- */
static inline int sp_has(unsigned spell, uint16_t f) { return (spell_info(spell)->flags & f) != 0; }
unsigned sp_damage(unsigned spell);       /* Spell::Damage */
unsigned sp_restore(unsigned spell);
unsigned sp_resurrect(unsigned spell);
unsigned hero_spell_power(const Battle *b, int side);
unsigned hero_spell_duration_bonus(const HeroStats *h); /* EVERY_COMBAT_SPELL_DURATION */
uint32_t spell_damage_hero(const Battle *b, unsigned spell, int side); /* fheroes2::getSpellDamage */
uint32_t spell_resurrect_points(const Battle *b, unsigned spell, int side);
uint32_t spell_summon_count(const Battle *b, unsigned spell, int side);
uint32_t u_magic_resist(const Battle *b, const BattleUnit *u, unsigned spell, int hero_side);
int u_allow_spell(const Battle *b, const BattleUnit *u, unsigned spell, int hero_side, int force_ally);
uint32_t u_spell_damage(const Battle *b, const BattleUnit *u, unsigned spell, uint32_t power, int hero_side, uint32_t chain_step);
int hero_knows_spell(const Battle *b, int side, unsigned spell);
int spellcast_disabled(const Battle *b);  /* Sphere of Negation */
int spell_disabled(const Battle *b, int side, unsigned spell);  /* isDisableCastSpell */
int free_position_near_hero(const Battle *b, int side);
int grave_last_resurrectable(const Battle *b, int cell, unsigned spell, int side);
int grave_can_resurrect(const Battle *b, int cell, unsigned spell, int side);
typedef struct { int8_t unit; uint8_t resist; uint32_t damage, killed; } SpellTarget;
int spell_targets(Battle *b, int side, unsigned spell, int dst, int roll_resist, SpellTarget *out);
void spell_apply(Battle *b, int side, unsigned spell, int dst, SpellTarget *t, int n, BattleEvents *ev);
void spell_apply_unit(Battle *b, int ui, unsigned spell, int hero_side, SpellTarget *t, BattleEvents *ev);
int spell_summon(Battle *b, int side, unsigned spell, BattleEvents *ev);
int spell_mirror(Battle *b, int side, int cell, BattleEvents *ev);
void mirror_destroy(Battle *b, int image, BattleEvents *ev);

/* --- arena (battle.c) --- */
BattleEvent *ev_add(BattleEvents *ev, unsigned type, int unit);
int arena_enemy_side(int side);
uint32_t force_dead_total(const Battle *b, int side);
int force_has_monster(const Battle *b, int side, unsigned monster);
int can_retreat_side(const Battle *b, int side);
int can_surrender_side(const Battle *b, int side);
uint32_t surrender_cost_side(const Battle *b, int side);
void units_remove_dead(Battle *b, BattleEvents *ev);

/* --- sieges (battle_siege.c) --- */
static inline int u_tower(const BattleUnit *u) { return (u->modes & BU_TOWER) != 0; }
enum { SW_CATAPULT, SW_EARTHQUAKE }; /* SiegeWeaponType */
void siege_setup(Battle *b, const BattleSetup *s);
int siege_castle_index(int c);                        /* Board::isCastleIndex */
int siege_out_of_walls_index(int c);                  /* Board::isOutOfWallsIndex */
int siege_unit_out_of_walls(const BattleUnit *u);     /* Unit::isOutOfCastleWalls */
/* Board::isMoatIndex with the moat built (all of fheroes2's uses check isMoatBuilt) */
int siege_moat(const Battle *b, int c, const BattleUnit *u);
int siege_shooting_penalty(const Battle *b, const BattleUnit *a, const BattleUnit *d);
void siege_set_passability(Battle *b, const BattleUnit *u); /* Bridge::SetPassability */
int siege_bridge_need_down(const Battle *b, const BattleUnit *u, int dst);
int siege_bridge_allow_up(const Battle *b);
void siege_bridge_move(Battle *b, int ui, unsigned state, int step, BattleEvents *ev);
void siege_turn_actions(Battle *b, int cur, BattleEvents *ev); /* catapult and towers in Turns */
int siege_condition(const Battle *b, unsigned target, int weapon); /* getCastleDefenseStructureCondition */
void siege_earthquake(Battle *b, int side, BattleEvents *ev);
void siege_earthquake_range(unsigned power, unsigned *lo, unsigned *hi); /* getEarthquakeDamageRange */
int siege_any_tower(const Battle *b);                 /* Arena::isAnyTowerPresent */

/* --- AI (battle_ai.c) --- */
int ai_command(Battle *b, BattleCommand *out);

#endif
