/* kitview.h - what stands beside the board of the virtual kit: state, registers, ports, stepping motor,
 * LCD and help for the keyboard; or, instead of the board, all displays in big ("big displays").
 * Drawn the same way by the Windows (GDI+) and the Linux (cairo) window: the window gives a few
 * drawing functions. */
#ifndef KITVIEW_H
#define KITVIEW_H
#include "kitvm.h"

#define KV_NONE 0xFF000000u                 /* "no fill" / "no outline" colour */
#define KV_BACK 0xF2F4F7                    /* background of the panel */
enum { KV_BOLD = 1, KV_MONO = 2, KV_CENTER = 4, KV_RIGHT = 8 };

typedef struct {
    void *ctx;
    /* colours are 0xRRGGBB; coordinates in pixels of the panel */
    void (*rect)(void *ctx, double x, double y, double w, double h, double radius, unsigned fill, unsigned line);
    void (*circle)(void *ctx, double cx, double cy, double r, unsigned fill, unsigned line, double width);
    void (*poly)(void *ctx, const double *xy, int n, unsigned fill);           /* at most 8 corners */
    /* y = top of the text; size = font height in pixels */
    void (*text)(void *ctx, double x, double y, const char *s, double size, int flags, unsigned color);
    void (*image)(void *ctx, int x, int y, int w, int h, const unsigned *px);  /* 0x00RRGGBB, w * h */
} KitDraw;

typedef struct {
    KitVmView v;            /* registers, displays, ports */
    KitSwitches sw;
    int have;               /* the editor's program is in the kit's RAM */
    int paused;             /* standing still between two instructions (Pause, Step) */
    double speed;           /* 1.0 = the real kit's speed */
    double seconds;         /* kit time since the program was started */
    int line;               /* source line at CS:IP, 0 = not known */
    char line_text[100];    /* that line */
    int hot;                /* part of the board under the mouse, or -1 */
    int keyboard;           /* the PC's keyboard types on the kit */
    int cable;              /* serial cable plugged in */
} KitPanel;

/* is a program running in real time (not paused, not stopped, not the monitor)? */
int kitview_running(const KitPanel *p);

/* information beside (tall = 1) or below (tall = 0) the board, in the rectangle x, y, w, h.
   z = size of its letters and lines, 1 = made for 96 dpi (tall: the largest z it may use) */
void kitview_info(const KitDraw *d, double x, double y, double w, double h, double z, int tall, const KitPanel *p);
/* height of the part below the board: only the state and the hint, or with registers too */
double kitview_low(double z, int with_registers);

/* all displays in big, instead of the board */
void kitview_draw(const KitDraw *d, double w, double h, const KitPanel *p);

/* "1x (real kit)", "1/100x (slow motion)" ... */
void kitview_speed_text(double speed, char *buf, int size);

#endif
