/* kitpanel.h - the virtual kit in the window: the machine (kitvm), the picture of its board (kitboard),
 * the information beside it (kitview), mouse, keyboard, serial cable and sound. The Windows and the
 * Linux window both use it the same way:
 *   every 30 ms    kitsim_tick, then kitsim_draw: which parts of the picture changed
 *   when painting  the board's pixels (kitsim_board) at kitsim_board_at, and kitsim_info
 *   mouse, keys    kitsim_mouse_..., kitsim_key */
#ifndef KITPANEL_H
#define KITPANEL_H
#include "kitboard.h"
#include "kitview.h"

/* an assembled program: bytes at 1000H and the source line of each instruction (lines may be
   NULL); free with kitui_free_program */
typedef struct { unsigned char *code; int len; int *lines; } KitUiProgram;
void kitui_free_program(KitUiProgram *p);

typedef struct {
    KitVm *vm;
    KitBoard *board;
    KitUiProgram prog;      /* the editor's program, when it is in the kit */
    char *source;           /* the text it was made from */
    KitPanel panel;         /* what the information shows */
    int big;                /* 1 = big displays instead of the board */
    void (*sound)(const short *pcm, int n);     /* takes the speaker's sound (22050 Hz), or NULL */

    /* inside */
    int w, h;
    double ui, info_z;
    KitRect at_board, at_info;
    KitVmView soft;         /* brightness without flicker, for the board */
    int held;               /* part held with the mouse */
    double drag_x, drag_y, drag_v;
    unsigned long typed;    /* keys held with the PC's keyboard */
    unsigned char queue[64];            /* keypad keys on their way to the kit, one after the other */
    int queued, finger;                 /* finger: the key that is down now, or BP_NONE */
    double finger_t;                    /* since when */
    int finger_up;                      /* the hand has let it go already */
    unsigned long long start, start_insns;      /* clock when the program was started */
    int was_rom, ticks, info_due, exact;
    int mine;               /* the editor's program was started, not one from the keypad or the cable */
    unsigned long info_key;
} KitSimCtl;

void kitsim_open(KitSimCtl *s);                    /* a kit with its power on */
void kitsim_close(KitSimCtl *s);

/* put a program into the kit's RAM and stand before its first instruction; takes over prog */
void kitsim_load(KitSimCtl *s, KitUiProgram *prog, const char *source);
int  kitsim_same_source(const KitSimCtl *s, const char *source);     /* loaded from this text? */
void kitsim_run(KitSimCtl *s);                     /* paused: go on; otherwise start the program again */
void kitsim_step(KitSimCtl *s);                    /* one instruction; from the start when it had ended */
void kitsim_pause(KitSimCtl *s);
void kitsim_reset(KitSimCtl *s);                   /* the kit's RESET button */
void kitsim_go_on(KitSimCtl *s);                   /* leave Pause */

void kitsim_size(KitSimCtl *s, int w, int h, double ui);     /* pixels; ui: 1 = 96 dpi */
void kitsim_tick(KitSimCtl *s, double seconds);    /* real time that has passed */
/* bring the board's picture up to date: returns the rectangles of the panel to paint again
   (the information is one of them when it changed, then *info = 1) */
int  kitsim_draw(KitSimCtl *s, KitRect *r, int cap, int *info);
const unsigned *kitsim_board(const KitSimCtl *s, KitRect *at);       /* its pixels, NULL = none */
void kitsim_info(KitSimCtl *s, const KitDraw *d);  /* draw everything that is not the board */

/* mouse, pixels of the panel. 1 = the serial cable was clicked: the window chooses the port */
int  kitsim_mouse_down(KitSimCtl *s, int x, int y);
void kitsim_mouse_move(KitSimCtl *s, int x, int y);          /* x < 0: the mouse has left */
void kitsim_mouse_up(KitSimCtl *s);
void kitsim_wheel(KitSimCtl *s, int x, int y, double up);
int  kitsim_can_click(const KitSimCtl *s);                   /* something to click under the mouse? */
/* a key of the PC's keyboard: letter, digit, + - : or 13 (Enter), 8 (Backspace). 1 = used */
int  kitsim_key(KitSimCtl *s, int ch, int down);
void kitsim_keyboard(KitSimCtl *s, int on);                  /* the PC's keyboard types on the kit */

#endif
