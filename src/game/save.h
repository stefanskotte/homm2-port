/* Saved games: a game in progress written to a byte stream and read back so that continuing
 * play is bit-identical to never having saved (same random state, same AI decisions).
 *
 * The save holds the map file's name, length and CRC-32 and the seed world_load was given, then
 * only what the game changed: the map is loaded again with world_load (same file, same seed,
 * so the same random objects, castles and heroes) and the save's state is applied on top.
 *   - Whole: the globals of World (random state, day, week, hero pool, races...), the kingdoms,
 *     castles and heroes (paths included), the visit lists and artifact status of tilestate.h
 *     and the fog bits (run-length coded; the fog direction cache is rebuilt).
 *   - As differences to the freshly loaded map: map tiles (with their object parts) that
 *     mapedit.c / action.c changed, World.pass / types / hero_at entries, tilestate.h metadata.
 * Nothing is written raw from memory: every field is written byte by byte, big-endian, so a save
 * made on the host loads on the Amiga and back. The computer players keep only caches
 * (ai.c / aipath.c, rebuilt on their next turn): save_read drops them (ai_release).
 *
 * File format (version SAVE_VERSION), all integers big-endian, "v" = variable-length unsigned
 * (7 bits per byte, most significant group first, bit 7 set on all but the last byte):
 *   "H2SV" u16 version  u8 flags (1 = fog, 2 = Price of Loyalty map, 4 = hot seat: several human
 *   players, 8 = a campaign scenario)
 *   u8 name length, name bytes   u32 map CRC-32   u32 map length   u32 world_load seed
 *   u16 map width  u16 height  u32 day  (flag 8:) u8 n, n bytes of the campaign's state
 *   sections, each a tag byte: 'G' globals, 'K' kingdoms, 'C' castles, 'H' heroes,
 *   'T' tiles, 'M' tile metadata, 'V' visits, 'F' fog, 'A' adventure map state, 'E' end
 *   u32 CRC-32 of everything before it.
 * See save.c for the section layouts.
 *
 * Saving needs the freshly loaded map to compare with: save_write loads it again from the map
 * file's bytes (a second World for the moment of the save), save_write_ref takes one the caller
 * keeps. Plain C99, no Amiga calls; the Amiga side streams through the write callback. */
#ifndef H2_SAVE_H
#define H2_SAVE_H

#include <stdint.h>

#include "fog.h"
#include "world.h"

/* 2: the kingdoms' heroes for hire; 3: their focus (hot seat: each player's selection);
 * 4: the adventure map state of advmap.h ('A': puzzles, boats, the Ultimate Artifact, mine
 * guardians); 5: the monsters under the Visions spell ('A'); 6: campaign games (flag 8 and the
 * campaign's state after the header); 7: the kingdoms' visited tents as u16 (the eighth barrier
 * colour); 8: the kingdoms' handicaps. Versions 1 to 7 are read too. */
#define SAVE_VERSION 8

enum {
    SAVE_OK = 0,
    SAVE_ERR_IO = -1,      /* the write callback failed */
    SAVE_ERR_FORMAT = -2,  /* not a save, truncated, or inconsistent data */
    SAVE_ERR_VERSION = -3, /* a save of another version */
    SAVE_ERR_CRC = -4,     /* damaged (checksum) */
    SAVE_ERR_MAP = -5,     /* the map file given is not the one the game was saved on */
    SAVE_ERR_MEM = -6      /* out of memory */
};

/* The map file a game was started from. */
typedef struct {
    const char *name;    /* stored in the save (at most 255 bytes), e.g. "maps/BROKENA.MP2" */
    const uint8_t *mp2;  /* the file's bytes (as given to world_load) */
    uint32_t len;
    int expansion;       /* as given to world_load (Price of Loyalty .MX2) */
} SaveMapFile;

/* What save_peek reads from a save's header (for a load menu, and to find the map file). */
typedef struct {
    char name[256];      /* map file name, NUL-terminated */
    uint32_t map_crc, map_len;
    uint32_t seed;       /* world_load seed */
    int expansion;
    int has_fog;
    int hot_seat;        /* several human players (fheroes2 saves them as a game type of their own) */
    int campaign;        /* a campaign scenario (Game::TYPE_CAMPAIGN): its state follows */
    uint8_t campaign_len;
    uint8_t campaign_data[160]; /* campaign.h campaign_read (CAMPAIGN_SAVE_MAX) */
    unsigned w, h;
    unsigned day;
} SaveInfo;

/* Write callback: append len bytes. Return 0 on success, nonzero on failure (the save then stops
 * with SAVE_ERR_IO). The bytes come in chunks of at most 512. */
typedef int (*SaveWriteFn)(void *user, const uint8_t *data, uint32_t len);

/* Save the game. fog may be NULL (no fog of war). The map file must be the one world_load read
 * for this game; it is loaded once more for the comparison and freed again. SAVE_OK or SAVE_ERR_*. */
int save_write(const World *w, const Fog *fog, const SaveMapFile *map, SaveWriteFn fn, void *user);
/* The same with the freshly loaded World the caller keeps (world_load of the same map file,
 * expansion and save_load_seed(w), nothing done on it since). */
int save_write_ref(const World *w, const Fog *fog, const SaveMapFile *map, const World *ref, SaveWriteFn fn, void *user);
/* save_write into a malloc'ed buffer (*out, free it with free()). */
int save_write_mem(const World *w, const Fog *fog, const SaveMapFile *map, uint8_t **out, uint32_t *len);

/* Read and check a save's header (and its checksum). SAVE_OK or SAVE_ERR_*. */
int save_peek(const uint8_t *data, uint32_t len, SaveInfo *info);

/* Restore a saved game into w (whatever w held is not freed: pass an empty or freed World) and
 * fog (fog_init'ed here if the save has one; with fog NULL the save's fog is skipped). mp2: the
 * map file named in the save (save_peek). Calls ai_release(). On failure w and fog are left
 * freed. SAVE_OK or SAVE_ERR_*. */
int save_read(World *w, Fog *fog, const uint8_t *data, uint32_t len, const uint8_t *mp2, uint32_t mp2_len);
/* The same; map_checked: the caller has checked mp2 against the save's map_len and map_crc
 * already (save_peek), its checksum is not computed again. */
int save_read_ex(World *w, Fog *fog, const uint8_t *data, uint32_t len, const uint8_t *mp2, uint32_t mp2_len, int map_checked);

/* The seed world_load was given for this game (recovered from World.world_seed). */
uint32_t save_load_seed(const World *w);

/* CRC-32 (IEEE, as zip): crc = 0 to start. */
uint32_t save_crc32(uint32_t crc, const uint8_t *data, uint32_t len);

#endif
