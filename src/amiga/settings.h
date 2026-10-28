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
 *   battle_speed = 4    # 1 (slow) .. 10 (fast)
 *   battle_auto_spells = on  # auto combat casts your heroes' spells: on | off
 *   battle_shadow_move = on  # the cells the unit can reach shaded: on | off
 *   battle_shadow_cursor = on # the cell under the pointer shaded: on | off
 *   [amiga]
 *   music_source = mod  # mod (Protracker modules) | cdcopy (the CD's music copied to the hard
 *                       # disk) | cddrive (the CD played by the drive)
 *   panel = full        # the adventure screen at the start: full | mini
 *   screen = aga        # aga (PAL 640x480 interlaced) | dblpal (AGA DblPAL, no flicker: needs a
 *                       # 27 kHz monitor or a scandoubler; at the next start)
 *   fps = off           # frames per second over the adventure map: off | on
 *   animation = full    # animated map, castle and battle details: full | reduced | low (faster
 *                       # on slow Amigas)
 *   sfx_cache = 200k    # chip RAM for the sound effects: off | 100k .. 400k (at the next start)
 *   intro = on          # the videos at the start (the logos and the intro): on | off
 *   log = off           # the game's messages to log.txt in its drawer, for reports: off | on
 *                       # (at the next start)
 *   display = auto      # the version the launcher starts: auto (RTG if installed and the card has
 *                       # a mode) | aga | rtg (HoMM2-Prefs sets it with the screen mode)
 *   rtg_mode = auto     # RTG: the graphics card's screen mode, a display ID (0x50031000) from
 *                       # HoMM2-Prefs, or auto
 *
 * New entries are one line in the table of settings.c (section, key, comment, range or names,
 * default, the field); System Options and the Amiga settings screen (optionscreen.h) show a
 * field by its entry, the battle options (battlescreen.h) the battle ones. */
#ifndef H2_SETTINGS_H
#define H2_SETTINGS_H

#include <exec/types.h>

#define SETTINGS_FILE "PROGDIR:settings.txt"

enum { MUSIC_SRC_MOD, MUSIC_SRC_CDCOPY, MUSIC_SRC_CDDRIVE }; /* SET_MUSIC_SOURCE values (audio.h MUSIC_FROM_*) */
enum { PANEL_FULL, PANEL_MINI }; /* SET_PANEL */
enum { SCREEN_AGA, SCREEN_DBLPAL }; /* SET_SCREEN: PAL interlaced, DblPAL (display.h) */
enum { DISPLAY_AUTO, DISPLAY_AGA, DISPLAY_RTG }; /* SET_DISPLAY: which version the launcher starts */
enum { ANIMD_FULL, ANIMD_REDUCED, ANIMD_LOW }; /* SET_ANIMATION: as the original, half as often, still */
#define SFX_CACHE_STEP (100UL * 1024) /* SET_SFX_CACHE: 0 off, n x 100 KB */

/* The entries, in the file's order. */
enum {
    SET_MUSIC, SET_EFFECTS, SET_HERO_SPEED, SET_ENEMY_SPEED, SET_SCROLL_SPEED, SET_BATTLES, SET_BATTLE_GRID,
    SET_BATTLE_SPEED, SET_BATTLE_AUTO_SPELLS, SET_BATTLE_SHADOW_MOVE, SET_BATTLE_SHADOW_CURSOR,
    SET_MUSIC_SOURCE, SET_PANEL, SET_SCREEN, SET_FPS, SET_ANIMATION, SET_SFX_CACHE, SET_INTRO, SET_LOG,
    SET_DISPLAY, SET_COUNT
};

/* [amiga] rtg_mode: the RTG build's screen mode (a display ID, chosen with HoMM2-Prefs; "auto" or
 * absent: RTG_MODE_AUTO, the smallest RTG mode of at least 640 x 480 with 256 colours). */
#define RTG_MODE_AUTO 0xFFFFFFFFUL /* (graphics/displayinfo.h INVALID_ID) */
ULONG settings_rtg_mode(void);
void settings_set_rtg_mode(ULONG id);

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
