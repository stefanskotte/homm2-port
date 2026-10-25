/* Music and sound effects on Paula, through Frank Wille's ptplayer (third_party/ptplayer,
 * OS-friendly build: audio.device channels, ciab.resource timers). The replay runs in the
 * CIA-B timer interrupts, so the game loop pays nothing per frame.
 *
 * Music: the user's Protracker modules (data/music/NN.mod) as named for each of fheroes2's
 * MUS tracks in data/music/tracks.txt (written by h2sound, editable). One module at a time:
 * its patterns stay in fast RAM, its samples go to chip RAM; the previous one is freed first.
 * Sound effects: the original .82M samples from data/sfx.bin (see src/conv/h2sound.c), by
 * fheroes2's M82 ids, loaded on demand into an LRU cache in one chip RAM block (200 KB by
 * default). Effects take at most two channels while music plays, all four without music.
 *
 * Everything degrades silently: without the data, audio.device, ciab.resource or chip RAM
 * the calls do nothing and the game runs as before. All calls are for the main task only. */
#ifndef H2_AUDIO_H
#define H2_AUDIO_H

#include <exec/types.h>

#include "../common/m82.h"
#include "../common/mus.h"

#define AUDIO_SFX_BUDGET (200UL * 1024) /* default chip RAM for the effect cache */
#define AUDIO_CHIP_RESERVE (300UL * 1024) /* chip RAM the effect cache leaves to the screens */

/* Channel hints for sfx_play: Paula's channels 0 and 3 are on the left, 1 and 2 right. */
#define SFX_ANY (-1)
#define SFX_LEFT (-2)
#define SFX_RIGHT (-3)
/* Priorities (1..127): a sound replaces a lower or equal one on its channel. */
#define SFX_PRI_LOW 16
#define SFX_PRI_NORMAL 64
#define SFX_PRI_HIGH 112

/* Set before audio_open: chip RAM for the effect cache (0: no effects). */
void audio_set_sfx_budget(ULONG bytes);
/* Starts the player; dir is the installed data (sfx.bin, music/). TRUE if any sound works:
 * effects (sfx.bin) and/or music (music/tracks.txt). */
BOOL audio_open(const char *dir);
void audio_close(void);

/* Play the module of a MUS_* track, looped, from where that track was left (fheroes2
 * RESUME_AND_PLAY_INFINITE: terrains, castles, COMPUTER_TURN). The same module already
 * playing: nothing. A terrain theme without a module falls back on GRASS; other tracks
 * without one are silent (the music stops). Loading a module takes a moment (see stats). */
void music_play(int track);
void music_restart(int track);    /* looped, from the start (REWIND_AND_PLAY_INFINITE: battles) */
void music_play_once(int track);  /* once, then silence (PLAY_ONCE: BATTLEWIN, BATTLELOSE) */
/* Once, then the looped track that played before resumes (PLAY_ONCE in a MusicRestorer:
 * NEW_WEEK, NEW_MONTH, the object themes). Needs audio_poll() (or any audio call) now and
 * then to notice the end. */
void music_play_event(int track);
/* music_play without the wait (the map's terrain themes as a hero walks): a module that is not
 * loaded yet is read a piece at a time by audio_load_step in the frames' spare time; the old
 * one stops at once, the new one starts when it is in. Any other music call settles it. */
void music_play_async(int track);
/* Read on at the module music_play_async asked for until max_us after t0 (E-clock now());
 * TRUE while there is more to read. */
BOOL audio_load_step(ULONG t0, ULONG max_us);
void audio_poll(void); /* cheap: call once per frame or so */
void music_stop(void); /* and free its chip RAM */
void music_volume(int vol); /* 0..64 (default 64): the music only, not the effects */
BOOL music_playing(void);
int music_track(void); /* the track asked for last (MUS_*), MUS_UNUSED after music_stop */
BOOL music_available(int track); /* a module is mapped for it, or the CD's music has it */

/* Where the music comes from (the Amiga settings' music source): the Protracker modules, the
 * game CD's music copied to the hard disk (data/cdaudio), or the CD played by the drive (see
 * cdmusic.h). A track the CD source cannot play comes from the modules. Set before audio_open
 * or any time: what plays goes on from the new source. */
enum { MUSIC_FROM_MOD, MUSIC_FROM_DISK, MUSIC_FROM_DRIVE };
void audio_set_music_source(int src);
int audio_music_source(void); /* what plays the music: the source set, or MOD where it has nothing */

/* Play effect id (M82_*) on channel (0..3 or SFX_ANY / SFX_LEFT / SFX_RIGHT) with priority
 * 1..127. Loads it if it is not cached (blocking: a few ms). Returns a handle (> 0) for
 * sfx_playing, 0 if it was not played. */
ULONG sfx_play(int id, int channel, int pri);
BOOL sfx_playing(ULONG handle); /* still sounding */
void sfx_stop(ULONG handle);
void sfx_volume(int vol); /* 0..64 (default 64) */
BOOL sfx_preload(int id); /* into the cache now (e.g. while a screen is set up) */
BOOL sfx_available(int id);

/* A video's sound (video.c): bytes of 8-bit samples at chip (even address, the first word
 * zero: ptplayer's idle word, not played) looped on the left and right channels at 22 kHz
 * until audio_stream_stop; the music and the effects stop. FALSE: no sound (no player, the
 * effects volume 0). audio_stream_rate: the samples per second Paula plays. */
BOOL audio_stream_start(UBYTE *chip, ULONG bytes);
void audio_stream_stop(void);
ULONG audio_stream_rate(void);

/* Figures for tests and the memory report. */
typedef struct {
    BOOL player, sfx, music;   /* ptplayer installed, sfx.bin opened, tracks.txt read */
    BOOL cd_tracks;            /* data/cdaudio has the CD's music */
    ULONG chip_cache;          /* chip RAM of the effect cache (allocated at audio_open) */
    ULONG cache_used, cached;  /* bytes and effects in it */
    ULONG loads, load_bytes, load_us, worst_load_us; /* effects loaded from disk */
    ULONG hits, evictions, refused;
    ULONG mod_chip, mod_fast;  /* the module playing: samples (chip), header + patterns (fast) */
    ULONG mod_load_us;         /* its loading time */
    ULONG mod_loads;           /* modules loaded so far */
    UWORD period;              /* Paula period for 22050 Hz (161 PAL, 162 NTSC) */
} AudioStats;
const AudioStats *audio_stats(void);

/* ptplayer's state (for the sound test). */
UBYTE audio_song_pos(void);
UWORD audio_pattern_pos(void);
BYTE audio_channel_sfx(int ch); /* priority of the effect on channel ch, 0: none */

#endif
