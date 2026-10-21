/* Own copper lists for the 640x480x8 PAL interlaced AGA display.
 *
 * The engine takes the display over from graphics.library (LoadView(NULL)) and runs its
 * own copper lists, one per field, so it can scroll the map band in hardware, switch
 * bitplane pointers mid-screen and position AGA sprites. An Intuition screen stays open
 * underneath only to own the input. A vertical-blank server starts the list that matches
 * the field of each frame; the caller builds lists and hands them over with
 * display_show(), which takes effect at the next frame. */
#ifndef H2_DISPLAY_H
#define H2_DISPLAY_H

#include <exec/types.h>

/* Custom chip register offsets used in copper MOVEs. */
#define R_DIWSTRT 0x08E
#define R_DIWSTOP 0x090
#define R_DDFSTRT 0x092
#define R_DDFSTOP 0x094
#define R_BPLPT 0x0E0 /* + 4 * plane, high word; + 2 for the low word */
#define R_BPLCON0 0x100
#define R_BPLCON1 0x102
#define R_BPLCON2 0x104
#define R_BPLCON3 0x106
#define R_BPL1MOD 0x108
#define R_BPL2MOD 0x10A
#define R_BPLCON4 0x10C
#define R_SPRPT 0x120 /* + 4 * sprite */
#define R_COLOR 0x180
#define R_DIWHIGH 0x1E4
#define R_FMODE 0x1FC

/* What the OS uses for PAL hires-lace 640x480x8 (dumped with src/probe/copdump.c). */
#define DISP_DIWSTRT 0x2C81
#define DISP_DIWSTOP 0x1CC1
#define DISP_DIWHIGH 0x2100
#define DISP_DDFSTRT 0x0038
#define DISP_DDFSTOP 0x00D8
#define DISP_BPLCON0 0x8214 /* hires, colour, 8 planes, interlace */
#define DISP_BPLCON0_OFF 0x8204
#define DISP_FIRST_LINE 0x2C /* vertical beam position of display line 0 in each field */
#define DISP_FIELD_LINES 240

typedef struct {
    UWORD *start, *p, *end;
    BOOL past255; /* a WAIT for line 255 has been emitted */
} Cop;

void cop_init(Cop *c, UWORD *buf, ULONG words);
void cop_move(Cop *c, UWORD reg, UWORD val);
/* Wait for beam line vpos (absolute, may exceed 255) and horizontal position hpos. */
void cop_wait(Cop *c, UWORD vpos, UWORD hpos);
void cop_ptr(Cop *c, UWORD reg, const void *p); /* high + low word MOVEs */
void cop_end(Cop *c);

BOOL display_open(void);
void display_close(void);
/* A blank display from a list of display.c's own, sprites off: before the caller frees its
 * chip RAM and calls display_close() last, so the system's view (rebuilt by display_close)
 * is allocated in one free area instead of between the caller's buffers. */
void display_blank(void);
/* graphics.library's View away again (another program's screen closing brings one back). */
void display_retake(void);
/* Make lof/shf the lists for the long and short field, from the next frame on. */
void display_show(const UWORD *lof, const UWORD *shf);
/* Load the 256-entry palette (8-bit RGB triplets) straight into the colour registers. */
void display_palette(const UBYTE *rgb);
/* Wait for the next vertical blank; returns the number of frames since display_open(). */
ULONG display_wait_frame(void);
ULONG display_frames(void);
/* Diagnostics: frames that arrived as long frames before the server set the field. */
ULONG display_long_frames_seen(void);

/* The window that receives the input while the display is taken over. */
struct Window *display_window(void);

#endif
