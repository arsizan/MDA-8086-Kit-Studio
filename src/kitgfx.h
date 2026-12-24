/* kitgfx.h - a small drawing library: smooth shapes, light, shadows and stroke-font text in a
 * 32-bit picture. The board of the virtual kit is drawn with it, so it looks exactly the same
 * on Windows and Linux. Coordinates and sizes are in the picture's own unit (see s, ox, oy). */
#ifndef KITGFX_H
#define KITGFX_H

typedef struct {
    unsigned *px;                    /* 0x00RRGGBB, top row first, no gaps */
    int w, h;
    double s, ox, oy;                /* pixel = unit * s + ox (oy) */
    double tx;                       /* width of text, 1 = as in the font */
    unsigned char *mask;             /* w * h bytes for lines and text, all 0 between calls */
} Gfx;

/* what a shape is filled with */
enum { GP_FLAT, GP_LINE, GP_ROUND };
typedef struct {
    int kind;
    unsigned c0, c1;                 /* colours 0xRRGGBB */
    double a0, a1;                   /* how much they cover, 0..1 */
    double x0, y0, x1, y1;           /* GP_LINE: from (x0,y0) = c0 to (x1,y1) = c1;
                                        GP_ROUND: centre (x0,y0) = c0, distance x1 = c1 */
} GfxPaint;

GfxPaint gp_flat(unsigned c);
GfxPaint gp_thin(unsigned c, double a);                                      /* see-through */
GfxPaint gp_down(unsigned top, unsigned bottom, double y0, double y1);       /* top to bottom */
GfxPaint gp_line(unsigned a, unsigned b, double x0, double y0, double x1, double y1);
GfxPaint gp_ball(unsigned mid, unsigned edge, double cx, double cy, double r);
GfxPaint gp_glow(unsigned c, double a, double cx, double cy, double r);      /* fades to nothing */

unsigned gfx_mix(unsigned a, unsigned b, double k);                          /* k = 0: a, 1: b */

int  gfx_make(Gfx *g, int w, int h);                                         /* 0 = no memory */
void gfx_drop(Gfx *g);
void gfx_copy(Gfx *to, const Gfx *from, int x, int y, int w, int h);         /* pixels; same size */

void gfx_rect(Gfx *g, double x, double y, double w, double h, double r, GfxPaint p);
void gfx_frame(Gfx *g, double x, double y, double w, double h, double r, double lw, GfxPaint p);
void gfx_disc(Gfx *g, double cx, double cy, double r, GfxPaint p);
void gfx_oval(Gfx *g, double cx, double cy, double rx, double ry, GfxPaint p);
void gfx_ring(Gfx *g, double cx, double cy, double r, double lw, GfxPaint p);
void gfx_poly(Gfx *g, const double *xy, int n, GfxPaint p);
void gfx_lines(Gfx *g, const double *xy, int n, int closed, double lw, GfxPaint p);
void gfx_seg(Gfx *g, double x0, double y0, double x1, double y1, double lw, GfxPaint p);
void gfx_shadow(Gfx *g, double x, double y, double w, double h, double r, double blur, double a);

/* text: size = height of a capital letter, lw = pen; turn = 0, 90 (reads downwards) or -90
   (upwards). (x, y) is the middle of the text, or its start / end at half height. */
enum { GF_SANS, GF_SERIF };
enum { GT_MID, GT_START, GT_END };
void gfx_text(Gfx *g, int font, double x, double y, double size, double lw, int turn, int where,
              const char *s, GfxPaint p);
double gfx_text_width(int font, double size, const char *s);

#endif
