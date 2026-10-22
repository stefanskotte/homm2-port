/* The CD drive through its exec device (scsi.device for the A1200/A4000 IDE port with an ATAPI
 * drive, a SCSI controller's device, uaescsi.device...): HD_SCSICMD with the SCSI-2 / MMC
 * commands for audio. Used by the converter (h2sound -c: copying the CD's music to the hard
 * disk) and by the game (the music played by the drive, src/amiga/cdmusic.c).
 *
 * Every command is a 10 or 12 byte one: ATAPI drives do not take the 6 byte commands.
 * On the host only the table of contents type exists (the functions fail). */
#ifndef H2_CDSCSI_H
#define H2_CDSCSI_H

#define CD_MAX_TRACKS 100
#define CD_SECTOR 2352      /* an audio sector: 588 stereo 16-bit frames, 1/75 s */
#define CD_FRAMES_PER_SECTOR 588

/* The tracks by their numbers: start and end (exclusive) as logical block addresses. */
typedef struct {
    int first, last;
    unsigned long start[CD_MAX_TRACKS], end[CD_MAX_TRACKS];
    unsigned char audio[CD_MAX_TRACKS];
} CdToc;

typedef struct CdDrive CdDrive;

/* The device and unit of spec: "HEROES2:" (a mounted volume), "CD0:" (a DOS device), or
 * "scsi.device:1" (an exec device and its unit). FALSE if there is none. */
int cd_find(const char *spec, char *dev, int devlen, unsigned long *unit);
CdDrive *cd_open(const char *dev, unsigned long unit);
void cd_close(CdDrive *d);
/* READ TOC. 0 on success. */
int cd_read_toc(CdDrive *d, CdToc *toc);
/* n audio sectors (2352 bytes, 16-bit little-endian stereo) from lba: READ CD, else READ CD-DA
 * (0xD8), else READ(10) with a 2352 byte block size. 0 on success. n <= 27. */
int cd_read_audio(CdDrive *d, unsigned long lba, unsigned n, unsigned char *buf);
/* PLAY AUDIO MSF from lba to end (exclusive): the drive plays through its own audio output. */
int cd_play(CdDrive *d, unsigned long lba, unsigned long end);
int cd_stop(CdDrive *d); /* STOP PLAY/SCAN, else PAUSE */
/* READ SUB-CHANNEL: the audio status (0x11 playing, 0x12 paused, 0x13 completed, 0x14 error,
 * 0x15 none) and the position. 0 on success. */
int cd_status(CdDrive *d, int *audio_status, unsigned long *lba);
/* The drive's output volume (audio control mode page 0x0E), 0..255 on both channels. */
int cd_set_volume(CdDrive *d, int vol);
/* The last command's SCSI status and sense key / ASC (for messages). */
const char *cd_error(CdDrive *d);

#endif
