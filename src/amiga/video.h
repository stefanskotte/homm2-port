/* The game's videos: a CDXL player (the files of h2conv -step video, src/conv/video.h) on its
 * own 320 x 240 lores 256-colour display, streamed from disk.
 *
 * Each frame is read straight from the file into a chip RAM buffer (three, two when chip RAM
 * is short) and shown by a copper list of its own with the frame's palette; while one frame is
 * shown the next is read. The sound goes into a looped ring buffer on Paula (audio.h
 * audio_stream_start), the clock that drives the pictures is the time since the sound started.
 * A frame that would come too late is dropped (only its sound is read); the counts are in
 * video_stats().
 *
 * fheroes2 Video::ShowVideo: a click or a key ends a video; VIDEO_LOOP plays it again until
 * then (LOSE.SMK), VIDEO_WAIT keeps the last frame until then (WIN.SMK), plain videos end by
 * themselves (the logos). The subtitle (WIN.SMK's results) is drawn into the frames from its
 * start time on.
 *
 * The caller's display: video_play takes the display over (display_open done) and leaves it
 * blank (a list of this module's, sprites off the screen); the caller shows its own lists and
 * palette again (display_palette) afterwards. The music is stopped. All chip RAM is freed
 * again on return, but for 80 bytes (the blank list) that video_free() frees at the exit,
 * after display_blank(). */
#ifndef H2_VIDEO_H
#define H2_VIDEO_H

#include <exec/types.h>

enum { VIDEO_PLAIN = 0, VIDEO_LOOP = 1, VIDEO_WAIT = 2 };
enum { VIDEO_DONE, VIDEO_SKIPPED, VIDEO_MISSING, VIDEO_NOMEM, VIDEO_BAD };

#define VIDEO_SUB_LINES 12
typedef struct {
    int lines;
    const char *text[VIDEO_SUB_LINES];
    UBYTE font[VIDEO_SUB_LINES];   /* UI_FONT_* */
    WORD x, y;                     /* top centre in the video's pixels */
    ULONG start_ms;                /* shown from then on */
} VideoSub;

/* data/video/<name>.cdxl under dir. */
BOOL video_available(const char *dir, const char *name);
/* Play it (VIDEO_*): VIDEO_DONE, VIDEO_SKIPPED (a click or key), VIDEO_MISSING, VIDEO_NOMEM. */
int video_play(const char *dir, const char *name, int flags, const VideoSub *sub);
void video_free(void);

typedef struct {
    ULONG frames;        /* in the file */
    ULONG shown, late, dropped; /* shown later than a display frame after their time; not shown */
    ULONG loops;
    ULONG fps10;         /* frames shown per second x 10 */
    ULONG read_us, read_worst_us, read_bytes; /* reading the frames (all of them) */
    ULONG ms;            /* playing time */
    ULONG chip;          /* chip RAM used */
    UWORD buffers;
    BOOL sound;
} VideoStats;
const VideoStats *video_stats(void);

/* The next video_play ends only by a click on one of n areas (rects: x, y, w, h each, on the
 * 640 x 480 screen) or the key of its number (1, 2, ...), with the mouse pointer shown when
 * pointer is set (fheroes2's campaign choice over CHOOSE.SMK); video_area() then tells which
 * (-1: none, e.g. a test's time limit). For one video_play only. */
void video_set_areas(const WORD *rects, int n, BOOL pointer);
int video_area(void);

/* The campaigns' scenes (h2conv, src/conv/video.c): a frame may show an earlier frame's picture
 * again with a patch (the talking head), and the sound may play once while the picture loops. */

/* Tests: end VIDEO_LOOP / VIDEO_WAIT (or any video) after ms of playing (0: by input only), and
 * ask the rig for screenshots <prefix>NN at these frame numbers (non-blocking). */
void video_test(ULONG ms, const char *shot_prefix, const UWORD *shot_frames, int nshots);

#endif
