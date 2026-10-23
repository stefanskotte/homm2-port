/* The game's files on AmigaDOS: the maps drawer for the scenario list, the saves drawer for
 * the load and save lists, and saved games written through a dos.library stream (fheroes2
 * Maps::getAllMapFileInfos, Game::Save / Game::Load, dialog_selectfile.cpp's file list). */
#ifndef H2_GAMEFILES_H
#define H2_GAMEFILES_H

#include <exec/types.h>

#include "../game/fog.h"
#include "../game/mapinfo.h"
#include "../game/save.h"
#include "../game/world.h"

#define GF_SAVE_EXT ".sav"
#define GF_MAX_MAPS 512
#define GF_MAX_SAVES 256

/* A saved game of the list. */
typedef struct {
    char file[40];     /* file name in the saves drawer */
    char stem[32];     /* without the extension: what the list shows */
    char map[17];      /* the map's name (from its header, when the map is there) */
    unsigned day;      /* the game's day */
    UWORD year, month, mday, hour, minute; /* the file's date */
    UBYTE hot_seat;    /* several human players (fheroes2 lists those under Multi-Player) */
    UBYTE campaign;    /* a campaign scenario (listed under Campaign) */
} SaveListEntry;

/* The playable maps in dir (.MP2, and .MX2 with expansion), sorted by name (mapinfo_compare).
 * *out is AllocVec'ed (free with gf_free); returns how many, 0 if none. */
int gf_scan_maps(const char *dir, BOOL expansion, MapListEntry **out);
/* The saves in dir, newest first. */
int gf_scan_saves(const char *dir, const char *maps_dir, SaveListEntry **out);
void gf_free(void *list);

/* dir + name into buf. */
void gf_join(char *buf, ULONG size, const char *dir, const char *name);
/* The drawer exists (made if not); FALSE if it cannot be made. */
BOOL gf_make_dir(const char *dir);
BOOL gf_exists(const char *path);
/* File names compared without case (as AmigaDOS does). */
int gf_stricmp(const char *a, const char *b);
/* How many files of dir have one of the n names (compared without case). */
int gf_count_files(const char *dir, const char *const *names, int n);

/* A whole file (AllocVec'ed, free with FreeVec), NULL if it cannot be read. */
UBYTE *gf_read(const char *path, ULONG *len);
/* save_write to path through a dos.library stream; SAVE_OK or SAVE_ERR_*. The file is gone
 * again if the save failed. */
int gf_write_save(const char *path, const World *w, const Fog *fog, const SaveMapFile *map);

/* fheroes2 Game::GetSaveFileBaseName + "_" + the day as 4 digits: the default save name. */
void gf_default_save_name(char *buf, ULONG size, const char *map_name, unsigned day);

#endif
