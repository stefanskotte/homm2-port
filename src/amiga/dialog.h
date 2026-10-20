/* The game's message dialogs: the standard frame (BUYBUILD), a yellow title, wrapped white
 * text, a row of icons with captions (resources, artifacts, skills) and the OK button, laid
 * out as fheroes2's Dialog::FrameBox / Dialog::Message do.
 *
 * A dialog is drawn into a canvas in fast RAM: the caller fills the canvas with what lies
 * under the dialog on screen (the frame has shadows and gaps), calls dialog_render(), and
 * shows the canvas; closing it just redraws the map below. */
#ifndef H2_DIALOG_H
#define H2_DIALOG_H

#include <exec/types.h>

typedef struct {
    UBYTE *plane[8];
    UWORD w, h, bpr; /* w a multiple of 16 */
    UBYTE *mem;
} Canvas;

/* Sprite image index of bank at (x, y) of the canvas (plus the sprite's own offsets if
 * offsets), through its mask, shadows darkened. */
void canvas_sprite(Canvas *cv, UWORD bank, UWORD index, WORD x, WORD y, BOOL offsets);
/* The same for a sprite record of the caller's own (its top left at x, y, offsets ignored). */
void canvas_blit(Canvas *cv, const void *sprite_rec, WORD x, WORD y);

#define DLG_MAX_ICONS 8
#define DLG_MAX_LINES 24

typedef struct {
    UWORD bank, index;   /* sprite (BANK_* or map ICN type, image index) */
    char caption[16];    /* under it, small font */
} DlgIcon;

enum { DLG_OK, DLG_YES_NO, DLG_OK_CANCEL, DLG_NO_BUTTONS };
enum { DLG_NONE = -1, DLG_BUTTON_OK = 0, DLG_BUTTON_YES = 0, DLG_BUTTON_NO = 1, DLG_BUTTON_CANCEL = 1 };

typedef struct {
    const char *title; /* NULL for none */
    const char *body;
    int nicons;
    DlgIcon icons[DLG_MAX_ICONS];
    int buttons;       /* DLG_OK, DLG_YES_NO, DLG_OK_CANCEL, DLG_NO_BUTTONS (right-click info) */
    WORD top_h;        /* room above the title for the caller's picture (Dialog.top_y), 0: none */
    UBYTE icons_wrap;  /* more than 4 icons: two rows (fheroes2 Resource::BoxSprite) */
} DlgSpec;

typedef struct {
    Canvas cv;
    WORD x, y;           /* top left on a 640 x 480 screen */
    WORD area_x, area_y; /* the text area, canvas relative */
    WORD area_w, area_h;
    int nlines;
    char lines[DLG_MAX_LINES][64];
    WORD title_h, body_y, icons_y, icon_h;
    WORD top_y;          /* canvas line where the top_h picture room starts */
    WORD button_x[2], button_y, button_w, button_h;
    int nbuttons, pressed;
    const DlgSpec *spec;
} Dialog;

/* Size and place the dialog for a screen of screen_h lines (the map band); allocate its
 * canvas. FALSE if out of memory. */
BOOL dialog_layout(Dialog *d, const DlgSpec *s, WORD screen_h);
/* Draw it over the canvas contents. */
void dialog_render(Dialog *d);
/* The button under screen point (sx, sy), or DLG_NONE. */
int dialog_hit(const Dialog *d, WORD sx, WORD sy);
/* Show button b pressed (or none: DLG_NONE) and draw it again. */
void dialog_press(Dialog *d, int b);
void dialog_free(Dialog *d);

#endif
