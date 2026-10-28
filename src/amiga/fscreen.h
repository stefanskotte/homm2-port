/* A full 640x480x8 screen composed by the CPU in fast RAM and shown double buffered from chip
 * RAM: the castle screen's machinery (castlescreen.c) made reusable for the front end
 * (menuscreen.c). The screen code draws straight into the composite (fs_comp) and marks what
 * it changed; fs_frame() copies the marked rectangles into the chip buffer that is not shown,
 * swaps the buffers in the copper lists, waits for the next frame and reads the input.
 *
 * What the caller must provide: display_open() done, text_load() done (the texts and the
 * dialog.h dialogs), load_install() (the dialogs' BUYBUILD / SYSTEM banks through sprite_id),
 * pointer_load() if the pointer is to be shown. Chip RAM: two 338 KB buffers (fs_chip_ok);
 * fast RAM: two 338 KB surfaces (the composite and the background) plus the banks loaded.
 *
 * Display state on return from fs_close(): as castlescreen.h describes it (restore is called
 * while the screen is still on, then its memory is freed; without restore a blank list). */
#ifndef H2_FSCREEN_H
#define H2_FSCREEN_H

#include <exec/types.h>

#include "assets.h"
#include "dialog.h"

#define FS_W 640
#define FS_H 480
#ifdef H2_RTG
#define FS_PROW 80 /* RTG: chunky, FS_LINE = 640 bytes per row (one per pixel) */
#else
#define FS_PROW 88 /* bytes per plane row: the 704 pixels the display fetches */
#endif
#define FS_LINE (8 * FS_PROW)

typedef struct {
    WORD x0, y0, x1, y1; /* half open */
} FsRect;

/* An interleaved bitmap in fast RAM: row y of plane p at base + y * 8 * prow + p * prow.
 * RTG: chunky, pixel (x, y) at base + y * 8 * prow + x. */
typedef struct {
    UBYTE *mem, *base;
    UWORD prow, w, h;
} FsSurf;

/* Where pixel (x, y) of s lies: its byte in plane 0 (AGA: x a multiple of 8); a surface whose
 * base is that is a view of s from (x, y) on. */
static inline UBYTE *fs_at(const FsSurf *s, WORD x, WORD y)
{
#ifdef H2_RTG
    return s->base + (LONG)y * s->prow * 8 + x;
#else
    return s->base + (LONG)y * s->prow * 8 + (x >> 3);
#endif
}

/* Input, as the screen sees it (also what a test hook feeds in). */
enum { FS_IN_NONE, FS_IN_MOVE, FS_IN_DOWN, FS_IN_UP, FS_IN_RIGHT, FS_IN_KEY, FS_IN_RIGHT_UP };
typedef struct {
    UBYTE kind;
    UWORD code, qual; /* FS_IN_KEY: raw key code (key down) and qualifiers */
    WORD x, y;
} FsInput;

/* Test hook: called once per displayed frame with the screen's phase; may fill *in with one
 * input event and return 1. */
typedef int (*FsHookFn)(void *user, int phase, FsInput *in);

/* Raw key codes. */
#define FS_K_BACKSPACE 0x41
#define FS_K_ENTER 0x43
#define FS_K_RETURN 0x44
#define FS_K_ESC 0x45
#define FS_K_DEL 0x46
#define FS_K_UP 0x4C
#define FS_K_DOWN 0x4D
#define FS_K_RIGHT 0x4E
#define FS_K_LEFT 0x4F

BOOL fs_chip_ok(void);
/* Take the display: dir is the installed data (the banks), palette 256 x RGB8. FALSE (and
 * nothing changed) when the memory is not there; TRUE at once if it is open already (what it
 * shows stays). The composite and the background start
 * black; the first fs_frame shows the composite. */
BOOL fs_open(const char *dir, const UBYTE *palette, BOOL pointer);
/* Hand the display back (restore, or a blank list) and free everything. */
void fs_close(void (*restore)(void *user), void *user);
void fs_free(void); /* the blank copper list (at program exit) */

FsSurf *fs_comp(void); /* what is shown */
FsSurf *fs_back(void); /* a full-screen background for the screens to restore from */

void fs_mark(WORD x, WORD y, WORD w, WORD h);
void fs_mark_all(void);
/* One frame: the marked rectangles to the screen, the input read, the hook called. */
void fs_frame(void);
BOOL fs_pop(FsInput *in);
void fs_flush_input(void);
void fs_set_hook(FsHookFn hook, void *user);
void fs_set_phase(int phase);
int fs_phase(void);
WORD fs_mouse_x(void);
WORD fs_mouse_y(void);
BOOL fs_lmb(void);
BOOL fs_rmb(void); /* the right button is held */
ULONG fs_frames(void); /* display frames since fs_open */
/* The character of a key (the keymap's), 0 if none. */
int fs_key_char(UWORD code, UWORD qual);

/* <name>.obj banks of the installed data, loaded on first use. */
const SpriteRec *fs_sprite(const char *bank, unsigned index);
void fs_bank_drop(const char *name);

/* Drawing into a surface. Sprites: top left at (x, y), or with offsets the sprite's own
 * offsets added; through the mask, shadow pixels darkened. Clipped to the surface. */
void fs_put(const FsSurf *s, const SpriteRec *r, WORD x, WORD y, BOOL offsets);
void fs_draw(const FsSurf *s, const char *bank, unsigned index, WORD x, WORD y, BOOL offsets);
/* An opaque sprite's image rows copied straight in (backgrounds; x a multiple of 8). */
void fs_blit_opaque(const FsSurf *s, const SpriteRec *r, WORD x, WORD y);
/* A mirrored copy of sprite r (image, mask, shadow; offsets x negated) in *mem (AllocVec, freed
 * by the caller; TRUE at once if *mem is set already). */
BOOL fs_mirror(const SpriteRec *r, SpriteRec *out, UBYTE **mem);
/* Darken (x, y, w, h): the shadow half of the palette (plane 7 set), e.g. a disabled button. */
void fs_darken(const FsSurf *s, WORD x, WORD y, WORD w, WORD h);
void fs_text(const FsSurf *s, WORD x, WORD y, const char *t, int font, int colour);
void fs_text_clip(const FsSurf *s, const FsRect *c, WORD x, WORD y, const char *t, int font, int colour);
void fs_text_centre(const FsSurf *s, WORD x, WORD w, WORD y, const char *t, int font, int colour);
void fs_fill(const FsSurf *s, WORD x, WORD y, WORD w, WORD h, UBYTE colour);
/* The palette entry nearest to an RGB colour (among the art's 18..127: no cycling, no shadow). */
UBYTE fs_nearest(UBYTE r, UBYTE g, UBYTE b);
/* Rectangle (x, y, w, h) of src to the same place of dst (both full-screen surfaces). */
void fs_copy(const FsSurf *dst, const FsSurf *src, WORD x, WORD y, WORD w, WORD h);

/* A dialog.h dialog over the screen until a button is clicked (Return: OK / Yes, Esc: No /
 * Cancel); phase is given to the hook meanwhile. Returns DLG_BUTTON_*. One without buttons (a
 * right-click's information) goes at the next click or when the right button is let go. */
int fs_dialog(const DlgSpec *spec, int phase);
/* The same with the caller's parts: picture (if set) draws into the dialog's canvas after it
 * is rendered (and whenever it is drawn again); input (if set) sees each input first and
 * returns FS_DLG_PASS (the dialog handles it), FS_DLG_REDRAW (taken; the dialog is rendered
 * again, then picture) or a result (>= 0) that closes the dialog. */
#define FS_DLG_PASS (-1)
#define FS_DLG_REDRAW (-2)
int fs_dialog_ex(const DlgSpec *spec, int phase, void (*picture)(Dialog *d, void *user),
                 int (*input)(Dialog *d, const FsInput *in, void *user), void *user);
/* The same drawn into the composite and shown, without waiting (a loading message): it stays
 * until the screen draws over it. */
void fs_message(const DlgSpec *spec);
BOOL fs_is_open(void);
/* The mouse pointer sprite on the screen or not (a loading screen has none). */
void fs_set_pointer(BOOL on);
BOOL fs_pointer(void);
/* The palette faded: level 0 (black) .. 256 (the palette of fs_open), the colour registers
 * set at once (the copper's colour 0 and cycling entries from the next frame). fs_open starts
 * at 256. fs_fade_to: from the level now to level in frames display frames (fs_frame each). */
void fs_fade(int level);
int fs_fade_level(void);
void fs_fade_to(int level, int frames);
/* The whole composite into both buffers and shown, without waiting for a frame: a picture
 * for the display before display_open (it is shown from its first frame on). */
void fs_present(void);
/* The same for rows y .. y + h only (the rest black): a picture that is mostly black. */
void fs_present_rows(WORD y, WORD h);
/* The centre of button b (DLG_BUTTON_*) of the dialog open now; FALSE if none. */
BOOL fs_dialog_button_pos(int b, WORD *x, WORD *y);
/* The dialog open now (fs_dialog's), NULL if none: its place and layout for test scripts. */
const Dialog *fs_dialog_open(void);

#endif
