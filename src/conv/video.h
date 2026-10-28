/* The game's videos (h2conv -step video): the original Smacker files (smk.h) converted to
 * CDXL for the engine's player (src/amiga/video.h), in data/video/<NAME>.cdxl.
 *
 * The videos fheroes2 plays outside the campaigns: NWCLOGO, CYLOGO and H2XINTRO at the start
 * (game_mainmenu.cpp), WIN and LOSE at the end of a game (game_over.cpp). The campaigns'
 * (campaign_data.cpp, game_newgame.cpp) are converted by name too (video_convert): INTRO, EVIL08,
 * PRISON as they are, and the pairs fheroes2 plays together (a picture loop with a narration or a
 * talking head) as one "scene" file each, named after the second video (GOOD02W, EVIL05AV,
 * MIXPOL1, CHOOSEW ...; the list and the format's additions are in video.c). They are looked for
 * as fheroes2 does (video.cpp): ANIM, ANIM2, HEROES2/ANIM and DATA under the game's drawer, and
 * under a second drawer (-anim: the game CD when the installed game has no ANIM drawer).
 *
 * The CDXL files: standard CDXL frames (header, colour map, bitplanes, audio), one chunk each,
 * in the "extended" variant ffmpeg reads too (type 0: a 24-bit colour map, the sample rate
 * and frame rate in the header). All values big-endian. A frame:
 *   0  u8  type: 0 (extended: 24-bit colour map)
 *   1  u8  info: 0 (RGB, mono, bitplanes one after the other)
 *   2  u32 size of this chunk (all of it, header included)
 *   6  u32 size of the previous chunk (0 for the first)
 *   10 u32 frame number (1, 2, ...)
 *   14 u16 width (320: smaller pictures are centred in it), 16 u16 height
 *   18 u8  0, 19 u8 bitplanes (8)
 *   20 u16 colour map bytes: 768 (256 x R, G, B, 8 bits each; every frame has its palette)
 *   22 u16 audio bytes in this chunk (8-bit signed mono)
 *   24 u16 audio sample rate (Hz), 0: no sound
 *   26 u8  frames per second (rounded)
 *   27 u16 (this port) the frame period in 0.1 ms, exact; 29 u8 (this port, the scenes) flags:
 *      1 no planes (the picture of frame u16 at 30 again), 2 a patch after the planes, 4 the
 *      sound plays once; 30 u16 that frame (else zero)
 *   32 the colour map, then the planes (plane 0 first, width / 8 bytes per row), then the audio.
 *      The RTG target's files (h2conv -t rtg): info CDXL_INFO_CHUNKY, and in the planes' place the
 *      chunky picture (width bytes per row, the same size); a patch's planes the same way. 
 * The sound runs ahead of the pictures: the first chunk carries the first lead + 1 frames of
 * sound (lead = half a second of frames), each later chunk the sound of the frame lead frames
 * later (the last ones none). Played as one stream, nothing changes; a player that reads a
 * frame late has its sound already. The first chunk is the largest of the file. */
#ifndef H2_VIDEO_H
#define H2_VIDEO_H

#include <stdint.h>

#define CDXL_HEADER 32
#define CDXL_PALETTE 768
#define CDXL_INFO_CHUNKY 0x80 /* (this port) the picture is chunky: the RTG target's files */

typedef struct {
    int width, height; /* the largest picture: bigger videos are halved (640 x 480 -> 320 x 240) */
    int max_fps;       /* at most this many frames per second (frames are dropped), 0: as the original */
} VideoOpts;

/* The videos the game plays (NULL-terminated). */
extern const char *const video_names[];

/* Convert video name (e.g. "WIN") found under the drawers dirs[0..ndirs-1] into outdir/name.cdxl.
 * Returns 0, 1 if the video is not there (not an error), negative on failure. *bytes gets the
 * file size. */
int video_convert(const char *name, const char *const *dirs, int ndirs, const char *outdir, const VideoOpts *o,
                  unsigned long *bytes);

#endif
