/* Own copper lists for the 640x480x8 AGA display, PAL interlaced or DblPAL.
 *
 * The engine takes the display over from graphics.library (LoadView(NULL)) and runs its
 * own copper lists, one per field (DblPAL: the first one, every frame), so it can scroll the
 * map band in hardware, switch bitplane pointers mid-screen and position AGA sprites. An Intuition screen stays open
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

/* The display mode, chosen before display_open() (display_select): PAL hires interlaced, two
 * fields of 240 lines each showing every other row of the 640x480 frame; or DblPAL (27 kHz,
 * 48 Hz, super hires pixels), every row in every frame, no flicker, but only for monitors
 * (or scandoublers) that take 27 kHz; its 8-plane fetch takes about twice the chip bus time. The values are what the OS uses for each (dumped with
 * src/probe/copdump.c); DblPAL's beam timing comes from the OS's DblPAL monitor at runtime. */
enum { DISP_MODE_PAL, DISP_MODE_DBLPAL };
typedef struct {
    UBYTE mode;
    UBYTE lace;           /* two fields: line l of field f shows frame row 2 l + f */
    UBYTE rows;           /* frame rows per display line: 2 interlaced, 1 */
    UBYTE px35;           /* a screen pixel in 35 ns units (sprite positions, BPLCON1): 2 hires, 1 */
    UBYTE pointer_sprite; /* the sprite channel of the mouse pointer (pointer.h) */
    UBYTE fps_sprite;     /* the FPS counter's (fpsmeter.h) */
    UWORD diwstrt, diwstop, diwhigh, ddfstrt, ddfstop;
    UWORD early_ddfstrt, early_ddfstop; /* one 64-pixel block before the left edge, for fine scrolling */
    UWORD fetch_off;     /* bytes before a row's start where a picture's fetch begins (DblPAL: the
                          * early fetch is the standard one, the window starts 64 pixels into it) */
    UWORD bplcon0, bplcon0_off, bplcon3; /* bplcon3: colour bank 0, the sprite resolution */
    UWORD first_line;    /* vertical beam position of display line 0 (in each field) */
    UWORD lines;         /* display lines per field (frame) */
    UWORD spr_h0;        /* sprite position of screen x 0, 35 ns units */
    UWORD wrap_hpos;     /* the copper's horizontal position for pointer writes between two lines
                          * of the early fetch: after one line's last fetch, before the next's */
    UWORD hz;            /* frames per second (DblPAL: from the monitor's timing, about 47) */
    UWORD page_hpos;     /* the WAIT at the end of line 255 (511) that gets the copper into the next
                          * 256-line page: a few colour clocks before the line ends */
} DispMode;
extern DispMode disp;

#define DISP_DIWSTRT (disp.diwstrt)
#define DISP_DIWSTOP (disp.diwstop)
#define DISP_DIWHIGH (disp.diwhigh)
#define DISP_DDFSTRT (disp.ddfstrt)
#define DISP_DDFSTOP (disp.ddfstop)
#define DISP_BPLCON0 (disp.bplcon0)
#define DISP_BPLCON0_OFF (disp.bplcon0_off)
#define DISP_BPLCON3 (disp.bplcon3)
#define DISP_FIRST_LINE (disp.first_line)
#define DISP_FIELD_LINES (disp.lines)
#define DISP_ROWS (disp.rows)
#define DISP_POINTER_SPRITE (disp.pointer_sprite)
#define DISP_BPLCON1 0 /* no delay: the fetch from fetch_off on */
#define DISP_FETCH_OFF (disp.fetch_off)
/* The first frame row of field f, the modulo of a bitplane with rows of line bytes (fetch
 * bytes fetched per line), the first line of field f that shows a frame row >= y. */
#define DISP_ROW0(f) (disp.lace ? (f) : 0)
#define DISP_MOD(line, fetch) ((UWORD)(disp.rows * (line) - (fetch)))
#define DISP_LINE_AT(y, f) (disp.lace ? ((y) - (f) + 1) >> 1 : (y))

/* Pick the mode before display_open() (and before building sprites or copper lists): want is
 * DISP_MODE_*, or -1 for the default; the environment variable HOMM2SCREEN (pal | dblpal)
 * overrides it (the test rig). DblPAL falls back to PAL when the OS has no DblPAL monitor
 * (DEVS:Monitors/DblPAL not loaded). Returns the mode chosen. */
int display_select(int want);
/* BPLCON1 for the picture moved right by d screen pixels (0..63; the early fetch's fine scroll). */
UWORD display_bplcon1(UWORD d);
/* The OS has the DblPAL monitor (640x480 non-interlaced). */
BOOL display_dblpal_available(void);
/* Display window registers for beam lines v0 (first) .. v1 (the first after), horizontally
 * as the mode's. */
void display_diw(UWORD v0, UWORD v1, UWORD *strt, UWORD *stop, UWORD *high);

typedef struct {
    UWORD *start, *p, *end;
    UWORD page; /* the WAITs compare 8 bits of the line: the 256-line page they are in */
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
void display_clear(UBYTE pen); /* RTG: the whole screen, a bigger mode's surround too, in that pen */
/* graphics.library's View away again (another program's screen closing brings one back). */
/* Whether Intuition sends the mouse here: this screen in front, this window active (the log). */
const char *display_input_state(void);
/* Called by display_wait_frame before it waits (the game: the wait cursor back to the arrow). */
extern void (*display_frame_hook)(void);
void display_retake(void);
/* Make lof/shf the lists for the long and short field, from the next frame on (DblPAL: lof). */
void display_show(const UWORD *lof, const UWORD *shf);
/* Load the 256-entry palette (8-bit RGB triplets) straight into the colour registers. */
void display_palette(const UBYTE *rgb);
/* Wait for the next vertical blank; returns the number of frames since display_open(). */
ULONG display_wait_frame(void);
ULONG display_frames(void);
/* Diagnostics: frames that arrived as long frames before the server set the field. */
ULONG display_long_frames_seen(void);
/* Frames whose vertical-blank server ran too late to restart the copper (the latest line it ran
 * at in *worst_line): interrupts held off, by a disk driver for one. */
ULONG display_late_frames(UWORD *worst_line);

/* The window that receives the input while the display is taken over. */
struct Window *display_window(void);

#ifdef H2_RTG
/* The RTG build (rtgdisplay.c, docs/rtg.md): a graphics card's 640x480x8 screen. The copper
 * functions above do nothing there; the game writes chunky rectangles instead. */
struct RastPort *display_rp(void);
/* Who draws the whole screen: each screen that takes it over claims it (a new number); one that
 * finds display_epoch() changed since its claim draws everything again (the map after a castle). */
ULONG display_claim(void);
ULONG display_epoch(void);
/* Rows of w pixels (pitch bytes apart) from src to (x, y) of the screen. */
void display_write(const UBYTE *src, ULONG pitch, WORD x, WORD y, WORD w, WORD h);
/* The screen's [x0, x1) x [y0, y1) moved by (-dx, -dy) on the card (ScrollRaster's sense); the
 * strip it leaves is the caller's to write. */
void display_scroll(WORD dx, WORD dy, WORD x0, WORD y0, WORD x1, WORD y1);
/* Palette entries first .. first + n - 1 from rgb (256 x RGB8, indexed from 0). */
void display_palette_range(const UBYTE *rgb, UWORD first, UWORD n);
/* The mouse pointer, drawn by the game: w x h palette indices where opaque[] is nonzero (pix
 * NULL: none), its hot spot at (hot_x, hot_y); moved; drawn again where it moved or was written
 * over (once per frame, after the frame's writes). */
void display_pointer_set(const UBYTE *pix, const UBYTE *opaque, UWORD w, UWORD h, WORD hot_x, WORD hot_y);
void display_pointer_move(WORD x, WORD y);
void display_pointer_show(BOOL on);
void display_pointer_update(void);
/* The adventure map's panel picture whose plane 0 is plane0 changed in (x, y, w, h), plane
 * pixels: scroll.c writes that to the screen with its next frame (panelinfo.c, panellist.c
 * call it). */
void panel_changed(const UBYTE *plane0, WORD x, WORD y, WORD w, WORD h);
#endif

#endif
