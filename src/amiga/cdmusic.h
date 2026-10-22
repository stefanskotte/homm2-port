/* The game CD's music, the two ways the Amiga settings' music source offers besides the
 * Protracker modules (audio.c chooses; these are its back ends):
 *
 * Copied to the hard disk (data/cdaudio/NN.h2a, written by the installer's h2sound -c; see
 * src/common/h2ca.h): streamed to Paula's channels 0 (left) and 1 (right) at 22 kHz as two
 * looped ptplayer effects over small chip RAM rings (8 KB each). A reader process reads (and
 * decodes, for ADPCM) whole blocks into a FIFO in fast RAM (about two seconds); a
 * vertical-blank interrupt copies from it into the rings just ahead of where Paula plays,
 * which it knows from the E-clock (Paula's clock is 5 E-clock ticks, so they never drift
 * apart). Effects keep channels 2 and 3.
 *
 * Played by the CD drive (SCSI-2 PLAY AUDIO MSF, cdscsi.h): the CD whose volume is HEROES2,
 * through the drive's own audio output (it must be wired to the Amiga's audio or a mixer). No
 * CPU, no chip RAM; the end of a track is noticed by time, then confirmed with READ
 * SUB-CHANNEL, and looped tracks start again.
 *
 * Both take the CD's track numbers, which are fheroes2's MUS ids. Main task only. */
#ifndef H2_CDMUSIC_H
#define H2_CDMUSIC_H

#include <exec/types.h>

#define CDM_VOLUME "HEROES2" /* the game CD's volume name */

/* ---- copied to the hard disk */
/* The tracks in dir/cdaudio (dir: the installed data). TRUE if there are any. */
BOOL cdm_disk_open(const char *dir);
BOOL cdm_disk_has(int track);
/* Play a track from frame start (a sample position at 22050 Hz), looped or once, at
 * volume 0..64. FALSE if it cannot (the music stays off). */
BOOL cdm_disk_play(int track, ULONG start, BOOL loop, int vol);
void cdm_disk_stop(void); /* and free its memory */
BOOL cdm_disk_playing(void);
BOOL cdm_disk_ended(void); /* a track played once has finished */
ULONG cdm_disk_pos(void);  /* the frame playing now, in the track */
void cdm_disk_volume(int vol);
void cdm_disk_close(void); /* ends the reader process */

/* ---- played by the drive */
/* The game CD in a drive: TRUE if found (cdm_drive_open looks once; again after close). */
BOOL cdm_drive_open(void);
BOOL cdm_drive_has(int track);
BOOL cdm_drive_play(int track, ULONG start, BOOL loop, int vol); /* start: in 1/75 s (sectors) */
void cdm_drive_stop(void);
BOOL cdm_drive_playing(void);
BOOL cdm_drive_ended(void); /* also loops a looped track (call now and then) */
ULONG cdm_drive_pos(void);  /* sectors into the track */
void cdm_drive_volume(int vol);
void cdm_drive_close(void);
const char *cdm_drive_name(void); /* "scsi.device unit 1", for messages */

/* Figures for the tests. */
typedef struct {
    ULONG plays, underruns;          /* tracks started, frames of silence because the FIFO was empty */
    ULONG read_bytes, read_us, reads; /* the reader's file reads */
    ULONG decode_us;                 /* its ADPCM decoding */
    ULONG worst_read_us;
    ULONG fifo_min;                  /* the fewest blocks the FIFO held while playing */
    ULONG chip, fast;                /* memory while playing: the rings, the FIFO */
    ULONG vbl_calls, vbl_us;         /* the interrupt's work */
    int codec, channels;             /* of the track playing */
    ULONG drive_cmds;                /* SCSI commands to the drive */
    int drive_status;                /* the last READ SUB-CHANNEL audio status */
} CdmStats;
const CdmStats *cdm_stats(void);

#endif
