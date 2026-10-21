/* The player's settings: fheroes2's configuration (Settings, fheroes2.cfg) as far as this
 * port has the options, and the Amiga's own, kept in a small text file in the install drawer
 * (PROGDIR:settings.txt by default). Read at startup, written when System Options changes
 * something.
 *
 * The file: lines "key = value" under "[section]" headers, "#" starts a comment. Unknown keys
 * and bad values are ignored (the default stays), keys may come in any order. Values are
 * numbers or one of the names an entry lists. The game writes all the entries back with a
 * comment each, so the file documents itself:
 *
 *   [game]
 *   music = 10          # music volume, 0 (off) .. 10
 *   effects = 10        # sound effects volume, 0 (off) .. 10
 *   hero_speed = 5      # 1 .. 10 (10: jump from tile to tile)
 *   enemy_speed = 5     # 0 (don't show the computer players' moves) .. 10 (jump)
 *   scroll_speed = 2    # 1 (slow) .. 4 (very fast)
 *   battles = manual    # manual | auto (the computer fights your battles)
 *   battle_grid = on    # on | off
 *   [amiga]
 *   music_source = mod  # mod (Protracker modules; CD and MIDI to come)
 *   panel = full        # the adventure screen at the start: full | mini
 *   screen = aga        # aga (OCS and RTG to come)
 *
 * New entries are one line in the table of settings.c (section, key, comment, range or names,
 * default, the field); System Options shows a field by its entry. */
#ifndef H2_SETTINGS_H
#define H2_SETTINGS_H

#include <exec/types.h>

#define SETTINGS_FILE "PROGDIR:settings.txt"

enum { MUSIC_SRC_MOD };          /* SET_MUSIC_SOURCE values */
enum { PANEL_FULL, PANEL_MINI }; /* SET_PANEL */
enum { SCREEN_AGA };             /* SET_SCREEN */

/* The entries, in the file's order. */
enum {
    SET_MUSIC, SET_EFFECTS, SET_HERO_SPEED, SET_ENEMY_SPEED, SET_SCROLL_SPEED, SET_BATTLES, SET_BATTLE_GRID,
    SET_MUSIC_SOURCE, SET_PANEL, SET_SCREEN,
    SET_COUNT
};

/* Load path (defaults first; a missing file keeps them). TRUE if the file was read. */
BOOL settings_load(const char *path);
/* Write all entries to the path given to settings_load. TRUE on success. */
BOOL settings_save(void);

int settings_get(int id);
/* Set (clamped to its range); TRUE if the value changed. */
BOOL settings_set(int id, int value);
/* The next value (wraps around: what a click on an option does). */
void settings_cycle(int id);
int settings_min(int id);
int settings_max(int id);
/* The value as the file names it ("mini", "on"), NULL for plain numbers. */
const char *settings_value_name(int id);
const char *settings_key(int id);

#endif
