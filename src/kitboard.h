/* kitboard.h - the picture of the MDA-8086 board (VER 9.1, as in the lab) from above, and everything
 * on it that a hand can touch. The machine behind it is kitvm. */
#ifndef KITBOARD_H
#define KITBOARD_H
#include "kitvm.h"

/* parts that can be touched: 0..KK_COUNT-1 = keys and buttons (kitvm.h), then */
enum {
    BP_NONE = -1,
    BP_POWER = KK_COUNT, BP_SPEAKER, BP_MODE,
    BP_P2A, BP_P2B, BP_P2C, BP_P6, BP_P8,
    BP_DIP1, BP_DIP2, BP_DIP3, BP_DIP4,
    BP_VR1, BP_VR2, BP_TH1, BP_SERIAL,
    BP_COUNT
};

typedef struct {
    KitVmView v;                 /* what the displays and LEDs show */
    KitSwitches sw;
    unsigned long keys;          /* keys and buttons held down, bit n = KK_ n */
    int cable;                   /* the serial cable is plugged in */
    int hot;                     /* part under the mouse, or BP_NONE */
} KitBoardLook;

typedef struct { int x, y, w, h; } KitRect;
typedef struct KitBoard KitBoard;

#define BOARD_W 876.0            /* size of the picture in its own unit (1/70 inch) */
#define BOARD_H 766.0

KitBoard *board_new(void);
void board_free(KitBoard *b);

/* Bring the picture (w x h pixels, the board is centred in it) up to date. Returns how many
   rectangles changed (at most cap; when more did, one that holds them all). back = colour around it */
int board_draw(KitBoard *b, int w, int h, unsigned back, const KitBoardLook *look, KitRect *changed, int cap);
const unsigned *board_pixels(const KitBoard *b);         /* 0x00RRGGBB, top row first */

int board_hit(const KitBoard *b, double x, double y);    /* part at a pixel, or BP_NONE */
void board_place(const KitBoard *b, int part, KitRect *r);   /* where a part is, in pixels */
const char *board_hint(int part);                        /* one line about it */

/* the LCD alone, in its own picture (px: w * h) */
void board_lcd(unsigned *px, int w, int h, const KitVmView *v, double vr1, int power);

#endif
