/* kitboard.c - the board of the virtual kit, seen from above (see kitboard.h).
 *
 * Positions come from the maker's drawing of the board (VER 9.1), colours from a photo of the kit in
 * the lab. Unit: 1/70 inch, so the pins of a chip are 7 apart. Everything that never changes is
 * drawn once per size (static_board); the parts that move or light up are painted over it. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kitboard.h"
#include "kitgfx.h"

#define OX 54.0                  /* unit coordinates of the picture's corner */
#define OY 50.0

#define SILK    0xDDF0E7
#define PCB     0x0C5A44
#define PCB_DK  0x084635
#define PCB_LT  0x12705A
#define CHIP    0x2D2E35
#define METAL   0xC9CED3

struct KitBoard {
    Gfx base, pic;
    int w, h, ready;
    unsigned back;
    KitBoardLook was;
};

/* ------------------------------------------------------------------ small helpers */
static unsigned seed;
static double rnd(double a, double b)                    /* the same "random" board every time */
{
    seed = seed * 1103515245u + 12345u;
    return a + (b - a) * (double)((seed >> 16) & 0x7FFF) / 32767.0;
}

static void silk(Gfx *g, double x, double y, double size, int turn, int where, const char *s)
{ gfx_text(g, GF_SANS, x, y, size, size < 5 ? 0.62 : 0.78, turn, where, s, gp_thin(SILK, 0.95)); }

static void title(Gfx *g, double x, double y, const char *s)
{ gfx_text(g, GF_SERIF, x, y, 7.7, 0.85, 0, GT_MID, s, gp_flat(0xEAF6F0)); }

static void outline(Gfx *g, const double *xy, int n, double lw)
{ gfx_lines(g, xy, n, 1, lw, gp_thin(SILK, 0.95)); }

/* a section: a box with cut corners */
static void section(Gfx *g, double x0, double y0, double x1, double y1)
{
    double c = 4, q[16];
    q[0] = x0 + c; q[1] = y0; q[2] = x1 - c; q[3] = y0; q[4] = x1; q[5] = y0 + c; q[6] = x1; q[7] = y1 - c;
    q[8] = x1 - c; q[9] = y1; q[10] = x0 + c; q[11] = y1; q[12] = x0; q[13] = y1 - c; q[14] = x0; q[15] = y0 + c;
    outline(g, q, 8, 1.5);
}

static void via(Gfx *g, double x, double y)
{
    gfx_disc(g, x, y, 1.45, gp_flat(0xC4D3CC));
    gfx_disc(g, x, y, 0.62, gp_flat(0x44524C));
}

static void screw(Gfx *g, double x, double y, double r)
{
    double a = 0.6, k = r * 0.55;
    gfx_shadow(g, x - r + 1, y - r + 1.6, 2 * r, 2 * r, r, 2.2, 0.55);
    gfx_disc(g, x, y, r, gp_ball(0xE9E6E3, 0x8E8782, x - r * 0.35, y - r * 0.35, r * 1.5));
    gfx_ring(g, x, y, r - 0.2, 0.6, gp_thin(0x55504C, 0.7));
    gfx_seg(g, x - k * cos(a), y - k * sin(a), x + k * cos(a), y + k * sin(a), r * 0.26, gp_thin(0x4A423E, 0.85));
    gfx_seg(g, x + k * sin(a), y - k * cos(a), x - k * sin(a), y + k * cos(a), r * 0.26, gp_thin(0x4A423E, 0.85));
    gfx_disc(g, x - r * 0.42, y - r * 0.45, r * 0.18, gp_thin(0xFFFFFF, 0.7));
}

/* ------------------------------------------------------------------ parts of the board */
typedef struct {
    float x, y;                  /* corner of the printed outline (pins included) */
    unsigned char pins, wide;    /* 600 mil */
    const char *name; float nx, ny;
    const char *text;
    float cx, cy;                /* its 104 capacitor, 0 = none */
} Chip;

static const Chip CHIP_AT[] = {
    { 250.5f, 120.3f, 40, 1, "U29", 252.5f, 116.0f, "8255A", 296.0f, 112.5f },
    { 492.2f, 127.5f, 40, 1, "U30", 515.0f, 120.5f, "8255A", 0, 0 },
    { 261.2f, 302.5f, 40, 1, "U1", 280.0f, 295.5f, "8086", 299.5f, 295.5f },
    { 330.8f, 302.5f, 20, 0, "U2", 329.5f, 295.5f, "74LS373", 348.5f, 295.5f },
    { 372.8f, 302.5f, 20, 0, "U4", 371.0f, 295.5f, "74LS373", 390.5f, 295.5f },
    { 414.8f, 302.5f, 20, 0, "U5", 414.5f, 295.5f, "74LS245", 432.2f, 295.5f },
    { 330.8f, 400.5f, 20, 0, "U3", 329.5f, 393.5f, "74LS373", 348.5f, 393.5f },
    { 372.8f, 400.5f, 18, 0, "U13", 369.5f, 393.5f, "8284A", 390.5f, 393.5f },
    { 414.8f, 400.5f, 20, 0, "U6", 413.5f, 393.5f, "74LS245", 432.2f, 393.5f },
    { 457.0f, 302.5f, 28, 1, "U7", 476.5f, 295.5f, "27C256", 496.0f, 295.5f },
    { 513.2f, 302.5f, 28, 1, "U9", 531.0f, 295.5f, "62256", 552.0f, 295.5f },
    { 457.0f, 428.3f, 28, 1, "U8", 476.5f, 421.5f, "27C256", 496.0f, 421.5f },
    { 513.2f, 428.3f, 28, 1, "U10", 530.2f, 421.5f, "62256", 552.0f, 421.5f },
    { 576.2f, 295.5f, 24, 0, "U16", 574.0f, 288.2f, "22V10", 593.8f, 288.5f },
    { 611.2f, 302.5f, 14, 0, "U19", 616.5f, 287.3f, "74LS32", 629.0f, 295.5f },
    { 646.2f, 302.5f, 14, 0, "U23", 653.2f, 287.3f, "74LS02", 663.8f, 295.5f },
    { 576.2f, 393.5f, 14, 0, "U22", 572.5f, 386.5f, "74LS32", 593.8f, 386.5f },
    { 611.2f, 393.5f, 14, 0, "U18", 623.5f, 376.5f, "74LS32", 629.0f, 386.5f },
    { 646.2f, 393.5f, 14, 0, "U21", 656.2f, 376.5f, "74LS32", 663.8f, 386.5f },
    { 261.2f, 476.8f, 14, 0, "U34", 273.2f, 460.0f, "74LS20", 279.0f, 470.0f },
    { 296.2f, 476.8f, 14, 0, "U37", 308.2f, 461.5f, "74LS73A", 313.8f, 470.0f },
    { 688.2f, 302.5f, 28, 1, "U14", 703.5f, 295.5f, "8251A", 726.8f, 295.5f },
    { 744.2f, 302.5f, 16, 0, "U15", 754.5f, 287.3f, "MAX232", 761.5f, 295.5f },
    { 121.5f, 302.5f, 16, 0, "U33", 160.5f, 304.5f, "DAC0800", 0, 0 },
    { 170.2f, 309.5f, 8, 0, "U36", 184.0f, 302.8f, "LM741", 0, 0 },
    { 170.2f, 393.5f, 18, 0, "U38", 184.0f, 386.8f, "LM3915", 0, 0 },
    { 163.2f, 560.5f, 14, 0, "U32", 161.0f, 550.3f, "74HC14", 181.0f, 553.8f },
    { 219.2f, 560.5f, 14, 0, "U40", 224.5f, 547.0f, "74LS07", 237.0f, 554.0f },
    { 254.0f, 560.5f, 14, 0, "U41", 255.5f, 547.0f, "74LS07", 271.8f, 554.0f },
    { 198.2f, 630.5f, 40, 1, "U45", 222.5f, 624.0f, "8255A", 0, 0 },
    { 268.2f, 638.0f, 20, 0, "U46", 259.5f, 633.0f, "74LS245", 285.5f, 631.0f },
    { 268.2f, 721.5f, 14, 0, "U44", 264.0f, 714.8f, "74LS32", 285.5f, 715.0f },
    { 394.0f, 659.0f, 20, 0, "U31", 397.0f, 645.0f, "ADC0804", 411.5f, 652.0f },
    { 449.8f, 560.5f, 24, 1, "U50", 467.2f, 553.5f, "8253", 488.8f, 553.8f },
    { 506.5f, 560.5f, 28, 1, "U42", 523.5f, 553.5f, "8259A", 544.5f, 553.8f },
    { 576.2f, 470.2f, 20, 0, "U24", 577.6f, 463.0f, "74LS244", 593.8f, 463.0f },
    { 611.2f, 470.2f, 14, 0, "U25", 612.6f, 463.0f, "74LS74", 629.0f, 463.0f },
    { 646.2f, 470.2f, 14, 0, "U26", 647.4f, 463.0f, "74LS121", 663.8f, 463.0f },
    { 688.2f, 470.2f, 16, 0, "U27", 689.4f, 463.0f, "CD4532", 705.8f, 463.0f },
};

static void cap104(Gfx *g, double x, double y, int upright)
{
    double hw = upright ? 4 : 10.3, hh = upright ? 10.3 : 4;
    gfx_frame(g, x - hw, y - hh, 2 * hw, 2 * hh, 4, 0.8, gp_thin(SILK, 0.95));
    if (upright) { gfx_disc(g, x, y - 7, 1.7, gp_flat(METAL)); gfx_disc(g, x, y + 7, 1.7, gp_flat(METAL)); }
    else { gfx_disc(g, x - 7, y, 1.7, gp_flat(METAL)); gfx_disc(g, x + 7, y, 1.7, gp_flat(METAL)); }
    if (upright) {
        gfx_shadow(g, x - 2.6, y - 4.6, 7, 11, 3, 1.4, 0.45);
        gfx_oval(g, x, y, 3.4, 5.6, gp_ball(0xEBB878, 0xB97A35, x - 1, y - 2, 6.5));
    } else {
        gfx_shadow(g, x - 4.6, y - 2.4, 11, 7, 3, 1.4, 0.45);
        gfx_oval(g, x, y, 5.6, 3.4, gp_ball(0xEBB878, 0xB97A35, x - 2, y - 1, 6.5));
    }
}

/* small brown disc capacitor, upright */
static void cap_disc(Gfx *g, double x, double y)
{
    gfx_frame(g, x - 3.4, y - 7.3, 6.8, 14.6, 3.4, 0.8, gp_thin(SILK, 0.95));
    gfx_shadow(g, x - 2.5, y - 4, 6.4, 10, 3, 1.4, 0.45);
    gfx_oval(g, x, y, 2.9, 5.1, gp_ball(0xC5764A, 0x8A4222, x - 1, y - 1.5, 6));
}

static void chip_body(Gfx *g, double x, double y, double w, double h)
{
    gfx_shadow(g, x + 0.4, y + 1, w + 1.6, h + 2.4, 1, 2.2, 0.5);
    gfx_rect(g, x, y, w, h, 0.8, gp_line(0x3D3E46, 0x26272D, x, y, x + w, y + h * 0.4));
    gfx_seg(g, x + 0.6, y + 0.6, x + w - 0.6, y + 0.6, 0.6, gp_thin(0x6C6E78, 0.8));
    gfx_seg(g, x + 0.6, y + 0.6, x + 0.6, y + h - 0.6, 0.6, gp_thin(0x5A5C66, 0.7));
    gfx_seg(g, x + 0.6, y + h - 0.5, x + w - 0.6, y + h - 0.5, 0.6, gp_thin(0x141418, 0.8));
}

static void chip(Gfx *g, const Chip *c)
{
    int n = c->pins / 2, i;
    double notch[26];
    double W = c->wide ? 49.4 : 28.5, B = c->wide ? 38 : 18.4, x = c->x, y = c->y, h = n * 7.0;
    double bx = x + (W - B) / 2, mid = x + W / 2, size;
    gfx_frame(g, x, y, W, h, 0, 0.8, gp_thin(SILK, 0.95));
    for (i = 0; i < n; i++) {
        double py = y + 3.5 + i * 7;
        gfx_disc(g, bx - 3.0, py, 1.9, gp_flat(0xB9CFC5)); gfx_disc(g, bx + B + 3.0, py, 1.9, gp_flat(0xB9CFC5));
        gfx_rect(g, bx - 3.4, py - 1.8, B + 6.8, 3.6, 0.6, gp_down(0xF6F8F9, 0xA4AAB0, py - 1.8, py + 1.8));
        gfx_rect(g, bx - 3.4, py - 0.6, 1.3, 1.2, 0, gp_thin(0x70767D, 0.6));
        gfx_rect(g, bx + B + 2.1, py - 0.6, 1.3, 1.2, 0, gp_thin(0x70767D, 0.6));
    }
    chip_body(g, bx, y - 0.6, B, h + 1.2);
    for (i = 0; i <= 12; i++) { notch[2 * i] = mid + 2.8 * cos(3.14159265 * i / 12); notch[2 * i + 1] = y - 0.6 + 2.8 * sin(3.14159265 * i / 12); }
    gfx_poly(g, notch, 13, gp_flat(0x121215));
    gfx_disc(g, bx + 3.2, y + 3.4, 0.9, gp_thin(0x15151A, 0.9));                          /* pin 1 */
    size = c->wide ? 7 : 6.4;
    if (gfx_text_width(GF_SANS, size, c->text) * g->tx > h - 6) size *= (h - 6) / (gfx_text_width(GF_SANS, size, c->text) * g->tx);
    gfx_text(g, GF_SANS, mid, y + h / 2 + 1, size, 0.85, 90, GT_MID, c->text, gp_thin(0xB9BDC6, 0.9));
    silk(g, c->nx, c->ny, c->ny == 463.0f ? 5.4 : 6.6, 0, GT_MID, c->name);
    if (c->cx > 0) cap104(g, c->cx, c->cy, 0);
}

/* resistor with colour rings; value as two digits and the number of zeros */
static void resistor(Gfx *g, double x, double y, int upright, int d1, int d2, int zeros)
{
    static const unsigned ring[10] = { 0x1E1B1A, 0x7A3E1D, 0xC8281E, 0xE8791E, 0xE9C52B, 0x3C8C3F, 0x2D5FB0, 0x7C4A9E, 0x85898C, 0xF2F2F2 };
    int i, v[4];
    double a = 14, b = 8.9, t = 2.5;
    v[0] = d1; v[1] = d2; v[2] = zeros;
    if (upright) {
        gfx_seg(g, x, y - a, x, y + a, 0.9, gp_flat(0xBFC5C9));
        gfx_disc(g, x, y - a, 1.6, gp_flat(METAL)); gfx_disc(g, x, y + a, 1.6, gp_flat(METAL));
        gfx_shadow(g, x - t + 0.4, y - b, 2 * t + 1.6, 2 * b + 1.4, 2, 1.2, 0.45);
        gfx_rect(g, x - t, y - b, 2 * t, 2 * b, 2, gp_line(0xEBCBA2, 0xB98E62, x - t, 0, x + t, 0));
        for (i = 0; i < 4; i++)
            gfx_rect(g, x - t, y - b + 2.6 + i * 3.6 + (i == 3 ? 1 : 0), 2 * t, 1.5, 0, gp_thin(i < 3 ? ring[v[i]] : 0xB08D3B, 0.9));
    } else {
        gfx_seg(g, x - a, y, x + a, y, 0.9, gp_flat(0xBFC5C9));
        gfx_disc(g, x - a, y, 1.6, gp_flat(METAL)); gfx_disc(g, x + a, y, 1.6, gp_flat(METAL));
        gfx_shadow(g, x - b, y - t + 0.4, 2 * b + 1.4, 2 * t + 1.6, 2, 1.2, 0.45);
        gfx_rect(g, x - b, y - t, 2 * b, 2 * t, 2, gp_down(0xEBCBA2, 0xB98E62, y - t, y + t));
        for (i = 0; i < 4; i++)
            gfx_rect(g, x - b + 2.6 + i * 3.6 + (i == 3 ? 1 : 0), y - t, 1.5, 2 * t, 0, gp_thin(i < 3 ? ring[v[i]] : 0xB08D3B, 0.9));
    }
}

static void diode(Gfx *g, double x, double y)
{
    gfx_seg(g, x - 9, y, x + 9, y, 0.9, gp_flat(0xBFC5C9));
    gfx_disc(g, x - 9, y, 1.6, gp_flat(METAL)); gfx_disc(g, x + 9, y, 1.6, gp_flat(METAL));
    gfx_rect(g, x - 5, y - 1.8, 10, 3.6, 1.6, gp_down(0xD98A5A, 0x8E3B1E, y - 1.8, y + 1.8));
    gfx_rect(g, x + 1.6, y - 1.8, 1.5, 3.6, 0, gp_flat(0x222222));
}

/* standing electrolytic capacitor */
static void elco(Gfx *g, double x, double y, double r)
{
    gfx_ring(g, x, y, r + 1.2, 0.8, gp_thin(SILK, 0.95));
    gfx_shadow(g, x - r + 1, y - r + 1.4, 2 * r + 1, 2 * r + 1, r, 2.2, 0.5);
    gfx_disc(g, x, y, r, gp_ball(0x3C5C9A, 0x1B2C55, x - 1.5, y - 2, r * 1.3));
    gfx_rect(g, x + r * 0.55, y - r * 0.5, r * 0.32, r, 0.6, gp_thin(0xCBD5E6, 0.75));
    gfx_disc(g, x, y, r * 0.7, gp_ball(0xF4F5F6, 0xA9AEB6, x - 1.5, y - 1.5, r));
    gfx_seg(g, x - r * 0.4, y, x + r * 0.4, y, 0.5, gp_thin(0x7B828C, 0.6));
    gfx_seg(g, x, y - r * 0.4, x, y + r * 0.4, 0.5, gp_thin(0x7B828C, 0.6));
}

/* transistor in a D-shaped case; y = the flat side */
static void to92(Gfx *g, double x, double y)
{
    double q[26 * 2];
    int i;
    for (i = 0; i <= 24; i++) {
        double a = 3.14159265 * i / 24;
        q[2 * i] = x + 12.5 * cos(a);
        q[2 * i + 1] = y - 12.2 * sin(a);
    }
    outline(g, q, 25, 0.8);
    for (i = 0; i <= 24; i++) {
        double a = 3.14159265 * i / 24;
        q[2 * i] = x + 8.6 * cos(a);
        q[2 * i + 1] = y - 1.4 - 8.6 * sin(a);
    }
    gfx_shadow(g, x - 7.6, y - 9, 17.4, 10, 4, 2, 0.5);
    gfx_poly(g, q, 25, gp_line(0x4A4B52, 0x1D1D21, x - 6, y - 9, x + 6, y));
    gfx_seg(g, x - 8, y - 1.6, x + 8, y - 1.6, 0.6, gp_thin(0x6B6C74, 0.7));
}

/* black resistor network, upright */
static void sip(Gfx *g, double x, double y, double h)
{
    double i;
    gfx_shadow(g, x - 2.6, y, 7.6, h + 2, 1, 2, 0.5);
    gfx_rect(g, x - 3, y, 6, h, 0.6, gp_line(0x3A3A40, 0x18181B, x - 3, 0, x + 3, 0));
    gfx_disc(g, x, y + 2.6, 0.8, gp_thin(0xD8D8D8, 0.8));
    for (i = y + 7; i < y + h - 2; i += 7) gfx_seg(g, x - 1.6, i, x + 1.6, i, 0.4, gp_thin(0x60616A, 0.5));
}

/* row(s) of pins */
static void pin(Gfx *g, double x, double y, unsigned c)
{
    gfx_rect(g, x - 1.35, y - 1.35, 2.7, 2.7, 0.4, gp_line(gfx_mix(c, 0xFFFFFF, 0.45), gfx_mix(c, 0x000000, 0.25), x - 1, y - 1, x + 1.3, y + 1.3));
}

static void box_header(Gfx *g, double x, double y, double w, double h, double notch, int rows)
{
    int i;
    double cy = y + h / 2, cx = x + w / 2;
    gfx_shadow(g, x, y + 1, w + 4, h + 3, 1, 3, 0.55);
    gfx_rect(g, x, y, w, h, 1, gp_line(0x3B3C43, 0x1F2024, x, y, x + w, y));
    gfx_rect(g, x + 2.6, y + 3, w - 5.2, h - 6, 0.6, gp_line(0x101013, 0x1C1D21, x, y, x + w, y + h));
    gfx_rect(g, x - 0.3, notch, 3.4, 14, 0, gp_flat(0x101013));
    gfx_frame(g, x + 0.4, y + 0.4, w - 0.8, h - 0.8, 1, 0.5, gp_thin(0x70727C, 0.7));
    for (i = 0; i < rows; i++) {
        double py = cy + (i - (rows - 1) / 2.0) * 7;
        pin(g, cx - 3.5, py, 0xD9B65A);
        pin(g, cx + 3.5, py, 0xD9B65A);
    }
}

static void push_base(Gfx *g, double x, double y)        /* small push button without its knob */
{
    int i;
    gfx_disc(g, x - 7, y - 21, 2.6, gp_ball(0xF3F4F6, 0x8E949C, x - 8, y - 22, 3.5));
    gfx_disc(g, x + 7, y - 21, 2.6, gp_ball(0xF3F4F6, 0x8E949C, x + 6, y - 22, 3.5));
    gfx_shadow(g, x - 16, y - 16, 34, 34, 2, 2.6, 0.55);
    gfx_rect(g, x - 16.5, y - 16.5, 33, 33, 1.5, gp_flat(0x24262C));
    gfx_rect(g, x - 15, y - 15, 30, 30, 1.2, gp_line(0xD3D8E6, 0x9AA1B2, x - 15, y - 15, x + 15, y + 15));
    for (i = 0; i < 4; i++) {
        double rx = x + (i & 1 ? 11.6 : -11.6), ry = y + (i & 2 ? 11.6 : -11.6);
        gfx_disc(g, rx, ry, 2.2, gp_flat(0x1D1F25));
        gfx_disc(g, rx - 0.5, ry - 0.5, 0.8, gp_thin(0x7D8190, 0.8));
    }
}

/* ------------------------------------------------------------------ what never changes */
static void wood(Gfx *g, double x, double y, double w, double h, unsigned c, int along_x)
{
    double i;
    gfx_rect(g, x, y, w, h, 0, gp_flat(c));
    for (i = 0; i < (along_x ? h : w); i += rnd(0.6, 1.6)) {
        unsigned k = rnd(0, 1) > 0.5 ? 0x7A5638 : 0xEBCFAE;
        double a = rnd(0.02, 0.16), p = rnd(0, 0.5), q = rnd(0.5, 1);
        if (along_x) gfx_rect(g, x + w * p, y + i, w * (q - p), 0.8, 0, gp_thin(k, a));
        else gfx_rect(g, x + i, y + h * p, 0.8, h * (q - p), 0, gp_thin(k, a));
    }
}

/* places without print or parts: only there the copper shows its holes */
static const short FREE[][4] = {
    { 78, 250, 245, 275 }, { 76, 108, 108, 180 }, { 76, 200, 110, 246 }, { 98, 71, 200, 84 }, { 314, 271, 480, 276 },
    { 592, 72, 690, 94 }, { 720, 72, 820, 92 }, { 834, 72, 880, 104 }, { 832, 300, 852, 325 }, { 76, 302, 98, 364 },
    { 76, 452, 118, 466 }, { 104, 414, 118, 450 }, { 76, 516, 100, 536 }, { 76, 586, 106, 612 }, { 207, 306, 214, 532 },
    { 245, 306, 249, 532 }, { 313, 306, 329, 390 }, { 313, 400, 329, 455 }, { 361, 306, 371, 374 }, { 403, 306, 413, 374 },
    { 445, 306, 455, 374 }, { 332, 376, 450, 386 }, { 361, 402, 371, 470 }, { 403, 402, 413, 470 }, { 445, 402, 455, 470 },
    { 330, 474, 368, 484 }, { 410, 474, 452, 484 }, { 458, 403, 560, 414 }, { 566, 300, 575, 380 }, { 606, 354, 676, 369 },
    { 508, 304, 512, 400 }, { 508, 430, 512, 524 }, { 328, 512, 342, 534 }, { 442, 500, 455, 534 }, { 739, 304, 743, 364 },
    { 776, 310, 782, 372 }, { 688, 403, 702, 408 }, { 571, 472, 575, 554 }, { 606, 472, 610, 538 }, { 641, 472, 645, 520 },
    { 690, 530, 712, 540 }, { 774, 530, 790, 554 }, { 208, 558, 217, 612 }, { 249, 558, 253, 612 }, { 444, 560, 448, 640 },
    { 501, 560, 505, 640 }, { 558, 560, 563, 660 }, { 134, 640, 144, 780 }, { 184, 640, 190, 780 }, { 251, 645, 266, 704 },
    { 250, 775, 300, 794 }, { 134, 621, 148, 640 }, { 312, 690, 316, 736 }, { 376, 735, 392, 742 }, { 356, 774, 434, 794 },
    { 580, 783, 870, 795 }, { 508, 726, 511, 790 }, { 446, 646, 449, 664 },
};
#define NFREE ((int)(sizeof FREE / sizeof FREE[0]))

static int is_free(double x, double y)
{
    int i;
    for (i = 0; i < NFREE; i++) if (x > FREE[i][0] && y > FREE[i][1] && x < FREE[i][2] && y < FREE[i][3]) return 1;
    return 0;
}

/* some copper: bundles of tracks with a 45 degree step, and holes at their ends */
static void tracks(Gfx *g, double x0, double y0, double x1, double y1, int bundles)
{
    int b, i;
    for (b = 0; b < bundles; b++) {
        int n = 2 + (int)rnd(0, 5.9), up = rnd(0, 1) > 0.5 ? 1 : -1;
        double pit = 2.1, len = rnd(0.25, 0.8) * (x1 - x0), ax = rnd(x0, x1 - len), ay = rnd(y0 + 14, y1 - 14 - n * pit);
        double k = rnd(0.25, 0.75) * len, step = rnd(3, 9) * up;
        if (ay + step < y0 + 3 || ay + step + n * pit > y1 - 3) step = 0;
        for (i = 0; i < n; i++) {
            double d = i * pit * 0.42 * up, q[8], e = rnd(0, 7), f = rnd(0, 7);
            q[0] = ax + e; q[1] = ay + i * pit;
            q[2] = ax + k - d; q[3] = q[1];
            q[4] = q[2] + fabs(step); q[5] = q[1] + step;
            q[6] = ax + len - f; q[7] = q[5];
            if (q[6] < q[4]) q[6] = q[4];
            gfx_lines(g, q, 4, 0, 0.85, gp_thin(0x2F9A79, 0.5));
            if (is_free(q[0], q[1])) via(g, q[0], q[1]);
            if (is_free(q[6], q[7])) via(g, q[6], q[7]);
        }
    }
}

static void pour(Gfx *g, double x, double y, double w, double h)
{ gfx_rect(g, x, y, w, h, 3, gp_thin(0x17876A, 0.30)); }

static void static_pcb(Gfx *g)
{
    static const double serial[] = { 832, 197.2, 894, 197.2, 898, 201.2, 898, 324.5, 894, 328.5, 829, 328.5, 824.5, 333,
        824.5, 448.2, 820.5, 452.2, 687, 452.2, 683, 448.2, 683, 285.5, 687, 281.5, 823.5, 281.5, 828, 277, 828, 201.2 };
    static const double cpu[] = { 258, 281.5, 675.3, 281.5, 679.3, 285.5, 679.3, 448.2, 675.3, 452.2, 570, 452.2, 565.8, 456.5,
        565.8, 534.2, 561.8, 538.2, 258, 538.2, 254, 534.2, 254, 285.5 };
    static const double pit[] = { 445.3, 541.5, 561.8, 541.5, 565.8, 545.5, 565.8, 717.8, 561.8, 721.8, 509, 721.8, 504.8, 726,
        504.8, 793.2, 500.8, 797.2, 445.3, 797.2, 441.3, 793.2, 441.3, 545.5 };
    int i, k;
    /* the wooden case, open at the top; the board lies in it */
    wood(g, OX, OY, BOARD_W, BOARD_H, 0xC4A07C, 1);
    wood(g, OX, OY, 12.5, BOARD_H, 0xBF9A76, 0);
    wood(g, 904, OY, OX + BOARD_W - 904, BOARD_H, 0xB99470, 0);
    gfx_seg(g, OX, OY, 66.5, 62.5, 0.8, gp_thin(0x5A3E28, 0.6));
    gfx_seg(g, OX, OY + BOARD_H, 66.5, 801, 0.8, gp_thin(0x5A3E28, 0.6));
    gfx_rect(g, 65.8, 61.8, 839, 740, 0.6, gp_flat(0x4B3524));
    gfx_shadow(g, 68, 66, 834, 733, 0, 3, 0.8);
    gfx_rect(g, 68.8, 64.6, 832.8, 734, 0, gp_line(PCB_DK, PCB, 68, 64, 200, 300));
    /* copper */
    seed = 8086;
    pour(g, 74, 72, 38, 150); pour(g, 74, 240, 170, 34); pour(g, 240, 70, 60, 34); pour(g, 312, 70, 180, 24);
    pour(g, 590, 70, 80, 70); pour(g, 770, 70, 50, 60); pour(g, 830, 72, 64, 36); pour(g, 868, 130, 28, 58);
    pour(g, 74, 300, 40, 66); pour(g, 74, 376, 26, 50); pour(g, 74, 430, 44, 34); pour(g, 74, 474, 58, 30);
    pour(g, 832, 336, 62, 64); pour(g, 832, 480, 62, 74); pour(g, 832, 408, 40, 60); pour(g, 780, 286, 40, 90);
    pour(g, 104, 622, 44, 20); pour(g, 312, 740, 120, 54); pour(g, 444, 776, 56, 18); pour(g, 256, 440, 70, 24);
    tracks(g, 76, 68, 304, 278, 11);      tracks(g, 312, 262, 556, 278, 1);
    tracks(g, 74, 284, 200, 368, 4);     tracks(g, 74, 374, 200, 466, 4);    tracks(g, 74, 474, 200, 614, 6);
    tracks(g, 256, 284, 676, 452, 30);   tracks(g, 256, 440, 562, 536, 14);   tracks(g, 686, 284, 822, 450, 7);
    tracks(g, 208, 544, 436, 614, 5);    tracks(g, 76, 622, 302, 794, 14);   tracks(g, 312, 622, 436, 794, 9);
    tracks(g, 444, 640, 562, 720, 5);    tracks(g, 572, 458, 822, 556, 8);   tracks(g, 830, 200, 896, 326, 2);
    tracks(g, 560, 780, 890, 796, 1);
    for (i = 0; i < NFREE; i++) {
        double w = FREE[i][2] - FREE[i][0], h = FREE[i][3] - FREE[i][1];
        for (k = (int)(w * h / 170 + rnd(0.2, 1.4)); k > 0; k--)
            via(g, FREE[i][0] + 1.5 + rnd(0, 1) * (w - 3), FREE[i][1] + 1.5 + rnd(0, 1) * (h - 3));
    }
    /* sections */
    section(g, 72.3, 67.8, 306.5, 278.3);  section(g, 310, 67.8, 556, 278.3);    section(g, 558.6, 67.8, 583.5, 278.3);
    section(g, 587, 67.8, 824.5, 278.3);   section(g, 828, 67.8, 898, 193.8);    section(g, 72.3, 281.5, 201.8, 368.8);
    section(g, 72.3, 372.5, 201.8, 468.5); section(g, 72.3, 471.5, 201.8, 615.5); section(g, 205, 281.5, 250.8, 538.3);
    section(g, 569.5, 455.5, 824.5, 557.3); section(g, 205, 541.5, 437.8, 615.5); section(g, 72.3, 618.3, 304.8, 797.3);
    section(g, 308.5, 618.3, 437.8, 797.3); section(g, 828, 331.8, 898, 402.3);  section(g, 828, 405.8, 898, 473.5);
    section(g, 828, 476.8, 898, 557.3);
    outline(g, serial, 16, 1.5); outline(g, cpu, 12, 1.5); outline(g, pit, 12, 1.5);
    /* the keys' places */
    for (k = 0; k < 4; k++)
        for (i = k == 3 ? -1 : 0; i < 6; i++) {
            double x = 570.8 + i * 52.5, y = 569.3 + k * 52.5, q[10];
            q[0] = x + 7; q[1] = y; q[2] = x + 52.5; q[3] = y; q[4] = x + 52.5; q[5] = y + 52.5;
            q[6] = x; q[7] = y + 52.5; q[8] = x; q[9] = y + 7;
            outline(g, q, 5, 0.8);
        }
}

static void hole(Gfx *g, double x, double y, int with_screw)
{
    gfx_ring(g, x, y, 8.7, 1.5, gp_flat(SILK));
    if (with_screw) screw(g, x, y, 6.3);
    else { gfx_disc(g, x, y, 5.2, gp_flat(0x8A6B50)); gfx_ring(g, x, y, 5.2, 0.8, gp_flat(0x3A5A4C)); }
}

/* pin header without caps */
static void header(Gfx *g, double x, double y, int cols, int rows)
{
    int i, j;
    gfx_shadow(g, x - 3, y - 3, cols * 7 + 2, rows * 7 + 2, 0.5, 2, 0.5);
    gfx_rect(g, x - 3.5, y - 3.5, cols * 7.0, rows * 7.0, 0.5, gp_flat(0x202126));
    for (j = 0; j < rows; j++)
        for (i = 0; i < cols; i++) pin(g, x + i * 7, y + j * 7, 0xC8CCD2);
}

static void static_parts(Gfx *g)
{
    static const char *const stat[12] = { "A14", "A15", "A16", "A17", "A18", "A19", "RD", "WR", "ROM", "RAM", "M/IO", "INTA" };
    static const unsigned char r12[10][4] = { { 6, 1, 0, 3 }, { 8, 3, 3, 2 }, { 9, 3, 3, 2 }, { 10, 3, 3, 2 }, { 11, 3, 3, 2 },
        { 12, 3, 3, 2 }, { 13, 3, 3, 2 }, { 2, 1, 0, 1 }, { 1, 1, 0, 4 }, { 0, 0, 0, 0 } };
    char s[16];
    int i;

    for (i = 0; i < (int)(sizeof CHIP_AT / sizeof CHIP_AT[0]); i++) chip(g, &CHIP_AT[i]);

    /* I/O PORT */
    title(g, 167, 92.8, "I/O PORT");
    gfx_frame(g, 114.2, 116.7, 35.3, 55.8, 0, 0.8, gp_thin(SILK, 0.95));
    silk(g, 122.5, 188, 3.6, 0, GT_MID, "RED"); silk(g, 123, 193.4, 3.6, 0, GT_MID, "LED11");
    silk(g, 146.5, 188, 3.6, 0, GT_MID, "GREEN"); silk(g, 147, 193.4, 3.6, 0, GT_MID, "LED12");
    silk(g, 123, 236.8, 3.6, 0, GT_MID, "LED13"); silk(g, 122.5, 242, 3.6, 0, GT_MID, "YELLOW");
    silk(g, 147, 236.8, 3.6, 0, GT_MID, "LED14"); silk(g, 147, 242, 3.6, 0, GT_MID, "RED");
    silk(g, 170, 237, 6.6, 0, GT_MID, "P4"); silk(g, 233, 237, 6.6, 0, GT_MID, "P3");
    silk(g, 201.5, 237, 3.6, 0, GT_MID, "330*12");
    cap_disc(g, 247, 162.5);
    silk(g, 247, 148, 3.4, 90, GT_MID, "471"); silk(g, 247, 177, 3.4, 90, GT_MID, "C03");
    /* ribbon cable between P4 and P3 */
    gfx_shadow(g, 164, 122, 78, 108, 2, 6, 0.6);
    for (i = 0; i < 2; i++) {
        double x = i ? 222.5 : 159.5;
        gfx_rect(g, x, 116.7, 21, 111.8, 1.5, gp_line(0x33343B, 0x1B1C20, x, 0, x + 21, 0));
        gfx_rect(g, x - 1, 113.6, 23, 6, 1, gp_flat(0x26272C));
        gfx_rect(g, x - 1, 225.5, 23, 6, 1, gp_flat(0x26272C));
    }
    gfx_rect(g, 171, 122.5, 79, 100.5, 1, gp_line(0x5F6262, 0x8D9090, 171, 0, 196, 0));
    gfx_rect(g, 196, 122.5, 27, 100.5, 0, gp_line(0x8D9090, 0x626565, 196, 0, 223, 0));
    for (i = 0; i < 30; i++) {
        double y = 122.5 + i * 3.35;
        gfx_rect(g, 171, y + 2.5, 79, 0.85, 0, gp_thin(0x2B2D2D, 0.6));
        gfx_rect(g, 171, y + 0.5, 79, 0.7, 0, gp_thin(0xC2C6C6, 0.28));
    }
    gfx_rect(g, 171, 122.3, 79, 1.8, 0, gp_thin(0xB43A3A, 0.85));
    for (i = 0; i < 2; i++) {
        double x = i ? 226 : 163;
        gfx_shadow(g, x, 118, 13, 110, 1, 3, 0.5);
        gfx_rect(g, x, 116.7, 13.5, 111.8, 1, gp_line(0x47484F, 0x232429, x, 0, x + 13.5, 0));
        gfx_seg(g, x + 1, 118, x + 1, 227, 0.6, gp_thin(0x7A7C85, 0.6));
        gfx_rect(g, x + 5, 166, 5, 14, 0.6, gp_flat(0x17181B));
    }

    /* DOT MATRIX */
    title(g, 431.5, 89.8, "DOT MATRIX (8 X 8)");
    gfx_shadow(g, 315, 101, 166, 169, 1, 4, 0.6);
    gfx_rect(g, 315.2, 101.2, 163.8, 167.6, 1, gp_flat(0xAEB3C4));
    gfx_rect(g, 315.2, 101.2, 163.8, 164.2, 1, gp_line(0x33333B, 0x222228, 315, 101, 479, 265));
    cap_disc(g, 488.4, 169.5);
    silk(g, 488.4, 155, 3.4, 90, GT_MID, "471"); silk(g, 488.4, 184, 3.4, 90, GT_MID, "C01");
    cap104(g, 545.5, 236, 1);

    /* contrast and supply */
    silk(g, 571, 110.5, 3.6, 0, GT_MID, "VR1"); silk(g, 571, 148.6, 3.6, 0, GT_MID, "10K");
    silk(g, 571.5, 188.2, 3.8, 0, GT_MID, "+5V"); silk(g, 571.5, 219.8, 3.8, 0, GT_MID, "+12V"); silk(g, 571.5, 252, 3.8, 0, GT_MID, "-12V");

    /* LCD module */
    gfx_text(g, GF_SERIF, 701, 104, 8.8, 0.95, 0, GT_MID, "MDA-8086 VER 9.1", gp_flat(0xEAF6F0));
    title(g, 706, 271, "LCD DISPLAY (16X2 LINE)");
    gfx_shadow(g, 588, 147, 232, 119, 2, 5, 0.65);
    gfx_rect(g, 587, 145, 230.8, 118.8, 1.5, gp_line(0x2C8A5E, 0x23774F, 587, 145, 700, 263));
    gfx_frame(g, 587.4, 145.4, 230, 118, 1.5, 0.6, gp_thin(0x7FC7A2, 0.5));
    for (i = 0; i < 4; i++) {
        double x = i & 1 ? 808 : 597, y = i & 2 ? 253 : 155;
        gfx_disc(g, x, y, 5.6, gp_flat(0x14573B));
        gfx_disc(g, x, y, 4.4, gp_flat(i & 2 ? 0xE3C98B : 0xB9BEBB));
        gfx_disc(g, x, y, 2.6, gp_flat(0x173A2B));
    }
    gfx_rect(g, 618, 250, 150, 11.5, 2, gp_thin(0x18623F, 0.8));
    for (i = 0; i < 16; i++) {
        double x = 624 + i * 9.2;
        gfx_rect(g, x - 2.3, 252.5, 4.6, 8, 1, gp_line(0xF2F4F5, 0x8E9499, x - 2, 252, x + 2, 260));
    }
    silk(g, 624, 248.2, 3, 0, GT_MID, "14"); silk(g, 744, 248.2, 3, 0, GT_MID, "1");
    for (i = 0; i < 4; i++) {
        double y = 172 + i * 18;
        gfx_disc(g, 806.5, y, 2.8, gp_flat(0xE3C98B)); gfx_disc(g, 806.5, y, 1.1, gp_flat(0x173A2B));
    }
    gfx_shadow(g, 604, 166, 201, 73, 2, 3, 0.6);
    gfx_rect(g, 604.6, 165, 197.4, 70.2, 1.5, gp_line(0x4A4B4D, 0x2B2C2E, 604, 165, 640, 235));
    gfx_frame(g, 605.2, 165.6, 196.2, 69, 1.5, 0.7, gp_thin(0x8A8C8F, 0.5));
    gfx_rect(g, 611.5, 175.2, 184, 48, 2, gp_down(0x1D1E1F, 0x3A3B3D, 175, 223));

    /* POWER */
    title(g, 868, 113.5, "POWER");
    gfx_text(g, GF_SERIF, 873, 134.8, 5, 0.75, 0, GT_MID, "ON", gp_flat(0xEAF6F0));
    gfx_text(g, GF_SERIF, 874.5, 178.8, 5, 0.75, 0, GT_MID, "OFF", gp_flat(0xEAF6F0));
    gfx_shadow(g, 829, 132, 36, 55, 1.5, 3, 0.6);
    gfx_rect(g, 828.5, 130.8, 34.8, 53, 1.5, gp_line(0x3A3D42, 0x1C1D20, 828, 131, 863, 184));
    gfx_frame(g, 829, 131.3, 33.8, 52, 1.5, 0.6, gp_thin(0x6E727A, 0.7));

    /* RS-232C */
    gfx_text(g, GF_SERIF, 843.5, 258, 7.7, 0.85, 90, GT_MID, "RS-232C", gp_flat(0xEAF6F0));
    gfx_frame(g, 855.5, 210.5, 32, 87, 4, 0.9, gp_thin(SILK, 0.95));
    screw(g, 869.8, 219.5, 5.2); screw(g, 869.8, 288.3, 5.2);
    {
        static const double d[] = { 860.5, 231.3, 879.5, 234, 881.5, 236.5, 881.5, 271.5, 879.5, 274, 860.5, 277, 858.5, 274.5, 858.5, 233.5 };
        gfx_poly(g, d, 8, gp_flat(0x0A3F30));
        outline(g, d, 8, 0.9);
        for (i = 0; i < 5; i++) via(g, 865.5, 240.5 + i * 6.8);
        for (i = 0; i < 4; i++) via(g, 874.5, 243.9 + i * 6.8);
    }
    silk(g, 885, 254, 3, 90, GT_MID, "DB9S");
    gfx_disc(g, 861.3, 309.3, 5.6, gp_flat(SILK)); gfx_disc(g, 861.3, 309.3, 3.9, gp_flat(0x8E9893)); gfx_disc(g, 861.3, 309.3, 1.9, gp_flat(0x1B2B25));
    silk(g, 861.3, 319, 3.6, 0, GT_MID, "GND");
    gfx_seg(g, 867, 309.3, 879, 309.3, 1, gp_flat(SILK)); gfx_seg(g, 879, 309.3, 879, 319, 1, gp_flat(SILK));
    gfx_seg(g, 872.5, 319, 885.5, 319, 1.3, gp_flat(SILK));
    for (i = 0; i < 4; i++) gfx_seg(g, 875 + i * 3.4, 319.4, 872 + i * 3.4, 323, 0.9, gp_flat(SILK));

    /* SPEAKER, SELECT MODE, RESET */
    title(g, 861, 342.5, "SPEAKER");
    silk(g, 851, 374.5, 4.2, 0, GT_MID, "OFF"); silk(g, 867.5, 374.5, 4.2, 0, GT_MID, "ON");
    header(g, 838.5, 383, 1, 2);
    gfx_frame(g, 834.7, 379, 7.6, 14.6, 0, 0.7, gp_thin(SILK, 0.9));
    silk(g, 853, 397.6, 3.4, 0, GT_MID, "SPEAKER-JACK");
    title(g, 855.5, 419.3, "SELECT"); title(g, 855.5, 432, "MODE");
    silk(g, 831.8, 446, 3.6, 0, GT_MID, "G"); silk(g, 878, 446, 3.6, 0, GT_MID, "+5V");
    silk(g, 839.5, 455.6, 4.6, 0, GT_MID, "(KIT)"); silk(g, 868, 455.6, 4.6, 0, GT_MID, "(PC)");
    silk(g, 853, 465.5, 6.6, 0, GT_MID, "P1");
    resistor(g, 853, 484, 0, 3, 3, 1);
    gfx_frame(g, 831.3, 491, 49.2, 49.2, 0, 0.8, gp_thin(SILK, 0.9));
    title(g, 857, 548.8, "RESET");

    /* SERIAL PORT */
    title(g, 797, 390, "SERIAL"); title(g, 797, 400.8, "PORT");
    for (i = 0; i < 4; i++) {
        snprintf(s, sizeof s, "C%d", 4 + i);
        elco(g, 802, 305.5 + i * 21, 7);
        silk(g, 788, 307 + i * 21, 3.6, 0, GT_MID, s);
    }
    silk(g, 802, 294.6, 3.4, 0, GT_MID, "47uF*4");
    for (i = 0; i < 3; i++) {
        static const float x[3] = { 711, 753, 788 }; static const char *const n[3] = { "C23", "C22", "C21" }, *const m[3] = { "C26", "C25", "C24" };
        elco(g, x[i], 417.8, 7);
        silk(g, x[i] + 14, 413, 3.4, 0, GT_MID, n[i]);
        silk(g, x[i], 429.8, 3.4, 0, GT_MID, "100/25");
        cap104(g, x[i] + 2, 438.8, 0);
        silk(g, x[i] - 14.5, 438.8, 3.4, 0, GT_MID, m[i]);
        silk(g, x[i] + 2, 446.2, 3.4, 0, GT_MID, "104");
    }
    silk(g, 757, 364.6, 4, 0, GT_MID, "OSC");
    gfx_shadow(g, 742, 370, 33, 35, 3, 3, 0.55);
    gfx_rect(g, 741, 368.5, 33, 34.5, 3.4, gp_line(0xBEB6AF, 0x8B837C, 741, 368, 774, 403));
    gfx_rect(g, 744, 370, 29, 30, 3, gp_line(0xF3EDE6, 0xBDB3A9, 744, 370, 773, 400));
    gfx_frame(g, 744.5, 370.5, 28, 29, 3, 0.7, gp_thin(0xFFFFFF, 0.7));
    silk(g, 758, 407, 3.8, 0, GT_MID, "2.4576MHz");

    /* D/A CONVERTER, LEVEL METER */
    title(g, 121.5, 293.8, "D/A CONVERTER");
    silk(g, 180.8, 284.9, 4.4, 0, GT_MID, "P8");
    gfx_frame(g, 170.2, 288.3, 21.3, 7.3, 0, 0.7, gp_thin(SILK, 0.9));
    cap_disc(g, 117.4, 309.5); cap104(g, 117.4, 327, 1); cap104(g, 117.4, 348, 1);
    silk(g, 106.5, 310, 3.6, 0, GT_MID, "C19"); silk(g, 106.5, 315.6, 3.6, 0, GT_MID, "100P");
    silk(g, 106.5, 328, 3.6, 0, GT_MID, "C17"); silk(g, 106.5, 333.6, 3.6, 0, GT_MID, "104");
    silk(g, 106.5, 349, 3.6, 0, GT_MID, "C16"); silk(g, 106.5, 354.6, 3.6, 0, GT_MID, "104");
    cap_disc(g, 166.2, 323.5);
    silk(g, 156, 325.4, 3.6, 0, GT_MID, "30P"); silk(g, 163, 333, 3.6, 0, GT_MID, "C18");
    for (i = 0; i < 3; i++) {
        snprintf(s, sizeof s, "R%d", 45 + i);
        resistor(g, 180.3, 347.8 + i * 7, 0, 5, 1, 2);
        silk(g, 158, 347.8 + i * 7, 3.8, 0, GT_MID, s);
    }
    gfx_text(g, GF_SERIF, 97, 390.5, 7.7, 0.85, 0, GT_MID, "LEVEL", gp_flat(0xEAF6F0));
    gfx_text(g, GF_SERIF, 97, 403.8, 7.7, 0.85, 0, GT_MID, "METER", gp_flat(0xEAF6F0));
    silk(g, 135.5, 381.2, 6.6, 0, GT_MID, "U39");
    gfx_text(g, GF_SERIF, 158.8, 462, 5.6, 0.75, 0, GT_MID, "LEVEL METER", gp_flat(0xEAF6F0));
    resistor(g, 159.4, 403.5, 1, 1, 2, 2); resistor(g, 166.4, 403.5, 1, 1, 0, 3);
    silk(g, 166.5, 383.4, 3.6, 0, GT_MID, "R52"); silk(g, 159.4, 423, 3.6, 0, GT_MID, "R53");
    gfx_shadow(g, 121.5, 387, 30, 72, 1, 3, 0.55);
    gfx_rect(g, 121.5, 386, 28.5, 71, 1, gp_flat(0xA7A9AE));
    gfx_rect(g, 121.5, 386, 26, 70, 1, gp_line(0x34353C, 0x212227, 121, 386, 148, 456));

    /* STEPPING MOTOR */
    gfx_text(g, GF_SERIF, 99, 494.3, 6.6, 0.8, 0, GT_MID, "STEPPING", gp_flat(0xEAF6F0));
    gfx_text(g, GF_SERIF, 97, 508, 6.6, 0.8, 0, GT_MID, "MOTOR", gp_flat(0xEAF6F0));
    for (i = 0; i < 8; i++) {
        double x = i & 1 ? 180.8 : 145.8, y = 497.8 + (i / 2) * 14;
        static const char *const t[8] = { "TR7", "TR6", "TR9", "TR8", "TR11", "TR10", "TR13", "TR12" };
        to92(g, x, y);
        silk(g, x - 17.5, y - 10, 3.6, 0, GT_MID, t[i]);
    }
    silk(g, 145.8, 482.6, 3.6, 0, GT_MID, "E C B"); silk(g, 180.8, 482.6, 3.6, 0, GT_MID, "E C B");
    silk(g, 145.8, 543.8, 3.6, 0, GT_MID, "C1027*4"); silk(g, 180.8, 543.8, 3.6, 0, GT_MID, "C3202*4");
    silk(g, 90, 558, 6.6, 0, GT_MID, "P10"); silk(g, 99.6, 541, 3.6, 0, GT_MID, "1"); silk(g, 99.6, 576, 3.6, 0, GT_MID, "6");
    for (i = 0; i < 4; i++) {
        snprintf(s, sizeof s, "D%d", 2 + i);
        diode(g, 142.3, 557.5 + i * 7);
        silk(g, 125.5, 557.5 + i * 7, 3.6, 0, GT_MID, s);
        snprintf(s, sizeof s, "R%d", 40 + i);
        resistor(g, 139.2, 585.5 + i * 7, 0, 1, 0, 2);
        silk(g, 118, 585.9 + i * 7, 3.4, 0, GT_MID, s);
    }
    cap104(g, 196, 578.5, 1);
    silk(g, 196, 595.5, 3.4, 90, GT_MID, "102");
    gfx_shadow(g, 104, 535, 17, 48, 1, 3, 0.6);                                /* P10: white plug */
    gfx_rect(g, 103.5, 534.5, 14.5, 47, 1, gp_line(0xF6F5F0, 0xD9D7CF, 104, 536, 119, 584));
    gfx_rect(g, 115, 534.5, 3, 47, 0.6, gp_flat(0xC5C3BA));
    for (i = 0; i < 6; i++) {
        double y = 540.6 + i * 7;
        gfx_rect(g, 105, y - 2.2, 9, 4.4, 0.5, gp_flat(0xE6E4DC));
        gfx_seg(g, 107.5, y, 112, y, 1.3, gp_flat(0x6C6F74));
    }

    /* SLOT */
    title(g, 229, 290.6, "SLOT");
    silk(g, 223, 299.4, 3.6, 0, GT_MID, "1"); silk(g, 236.5, 299.4, 3.6, 0, GT_MID, "62");
    silk(g, 223, 533.4, 3.6, 0, GT_MID, "31"); silk(g, 236.5, 533.4, 3.6, 0, GT_MID, "32");
    gfx_frame(g, 215.5, 305.5, 28, 224, 0, 0.8, gp_thin(SILK, 0.95));
    gfx_shadow(g, 222, 306, 18, 224, 0.6, 3, 0.55);
    gfx_rect(g, 221.5, 307, 15.5, 220.5, 0.6, gp_line(0x2C2B2E, 0x19181A, 221, 0, 237, 0));
    for (i = 0; i < 31; i++) {
        double y = 312.2 + i * 7;
        gfx_rect(g, 223.4, y - 1.9, 4.2, 3.8, 1.2, gp_flat(0x0E0E10)); gfx_rect(g, 231, y - 1.9, 4.2, 3.8, 1.2, gp_flat(0x0E0E10));
        gfx_disc(g, 225.5, y, 0.9, gp_flat(0xD7D3C6)); gfx_disc(g, 233.1, y, 0.9, gp_flat(0xD7D3C6));
        gfx_ring(g, 220.8, y, 1.7, 0.7, gp_thin(0xD8E4DE, 0.9));
    }

    /* CPU & MEMORY */
    title(g, 390, 527.2, "CPU & MEMORY");
    cap104(g, 573, 431.5, 1);
    silk(g, 571.5, 418.4, 3.4, 0, GT_MID, "C20"); silk(g, 573, 445.6, 3.4, 0, GT_MID, "332");
    sip(g, 257.6, 480, 34);
    silk(g, 257.6, 470, 3.6, 90, GT_MID, "RA4"); silk(g, 257.6, 521.5, 3.6, 90, GT_MID, "4.7K");
    silk(g, 393, 486.8, 6, 0, GT_MID, "X1");
    silk(g, 350, 505.5, 4, 0, GT_MID, "14.7456MHz");
    gfx_shadow(g, 372, 493, 34, 27, 2, 3, 0.55);
    gfx_seg(g, 404, 498, 411, 498, 0.9, gp_flat(METAL)); gfx_seg(g, 404, 511.8, 411, 511.8, 0.9, gp_flat(METAL));
    gfx_rect(g, 371, 492, 33.8, 25.8, 1.6, gp_line(0xEFE6E0, 0xA79B93, 371, 492, 400, 518));
    gfx_rect(g, 374, 494.6, 27.8, 20.6, 1, gp_line(0xD4C8C0, 0xE9E0DA, 374, 494, 402, 515));
    gfx_text(g, GF_SANS, 389.5, 505, 4.2, 0.6, 0, GT_MID, "14.7456", gp_thin(0x6F655E, 0.8));
    for (i = 0; i < 2; i++) {
        double y = 498 + i * 13.8;
        gfx_frame(g, 414.5, y - 3.6, 15, 7.2, 3.6, 0.8, gp_thin(SILK, 0.95));
        gfx_oval(g, 422, y, 5, 2.9, gp_ball(0xC5764A, 0x8A4222, 420, y - 1, 6));
        silk(g, 437, y, 3.8, 0, GT_MID, i ? "C30" : "C29");
    }
    silk(g, 424, 490.6, 3.8, 0, GT_MID, "15P * 2");

    /* CURRENT STATUS */
    title(g, 341, 550.4, "CURRENT STATUS");
    for (i = 0; i < 12; i++) {
        double x = 296 + (i % 6) * 21, y = i < 6 ? 582.2 : 610;
        silk(g, x, y, 3.8, 0, GT_MID, stat[i]);
        if (i > 5) {                                       /* active low: line above */
            double w = gfx_text_width(GF_SANS, 3.8, stat[i]) * g->tx / 2, a = i == 10 ? 0.4 : -w;
            gfx_seg(g, x + a, y - 3.1, x + w - 0.4, y - 3.1, 0.55, gp_thin(SILK, 0.95));
        }
    }
    sip(g, 418.6, 547, 63); sip(g, 425.8, 547, 63);
    silk(g, 407.5, 549.5, 3.6, 0, GT_MID, "RA2"); silk(g, 407, 555.4, 3.6, 0, GT_MID, "330*2"); silk(g, 429, 543.9, 3.2, 0, GT_MID, "RA3");

    /* free ports */
    gfx_shadow(g, 75, 623, 30, 131, 3, 2, 0.4);
    gfx_rect(g, 75, 622.5, 29.5, 130, 3, gp_line(0xF4F6FA, 0xDCE1EA, 75, 622, 104, 752));
    seed = 91;
    {
        double y = 646, d;
        while (y < 734) { d = rnd(0.7, 2.6); gfx_rect(g, 82.5, y, 12.5, d, 0, gp_flat(0x3A3D44)); y += d + rnd(0.8, 2.2); }
    }
    gfx_text(g, GF_SANS, 99.5, 690, 3.4, 0.55, 90, GT_MID, "VIRTUAL KIT", gp_flat(0x3A3D44));
    silk(g, 121, 770.5, 6.8, 0, GT_MID, "CON10"); silk(g, 163, 790.6, 6.8, 0, GT_MID, "CON3");
    gfx_frame(g, 110.5, 641.5, 21.5, 119, 0, 0.8, gp_thin(SILK, 0.95));
    gfx_frame(g, 151, 625.3, 24.4, 158.3, 0, 0.8, gp_thin(SILK, 0.95));
    box_header(g, 110.5, 643, 21.5, 116, 694, 10);
    box_header(g, 151, 627, 24.4, 155, 697.5, 15);
    silk(g, 179.5, 655, 3.6, 90, GT_MID, "30"); silk(g, 179.5, 704, 3.6, 90, GT_MID, "23"); silk(g, 179.5, 753, 3.6, 90, GT_MID, "16");
    silk(g, 146.5, 704, 3.6, 90, GT_MID, "8"); silk(g, 146.5, 753, 3.6, 90, GT_MID, "15");
    cap_disc(g, 194.4, 672.8);
    silk(g, 194.4, 658.4, 3.4, 90, GT_MID, "471"); silk(g, 194.4, 687, 3.4, 90, GT_MID, "C06");
    cap104(g, 252.4, 739.5, 1);

    /* A/D CONVERTER */
    title(g, 375, 634.5, "A/D CONVERTER");
    silk(g, 341, 655.6, 3.6, 0, GT_MID, "AD/CS"); silk(g, 342, 670.4, 3.6, 0, GT_MID, "DOT/CS");
    silk(g, 324, 679, 6.2, 0, GT_MID, "P6"); silk(g, 359.5, 686.4, 6.2, 0, GT_MID, "P5"); silk(g, 383.4, 679, 6.2, 0, GT_MID, "P2");
    gfx_frame(g, 316.8, 651.5, 14.2, 21.3, 0, 0.7, gp_thin(SILK, 0.9));
    gfx_frame(g, 352, 651.5, 14.5, 28.5, 0, 0.7, gp_thin(SILK, 0.9));
    gfx_frame(g, 376.3, 651.5, 14.2, 21.3, 0, 0.7, gp_thin(SILK, 0.9));
    header(g, 355.6, 655.2, 2, 4);
    silk(g, 359, 694.6, 6, 0, GT_MID, "DIP2");
    gfx_frame(g, 345.3, 700.5, 28, 28.5, 0, 0.7, gp_thin(SILK, 0.9));
    silk(g, 380.5, 725.4, 4.6, 0, GT_MID, "H1");
    gfx_disc(g, 380.5, 716, 2.6, gp_flat(METAL)); gfx_disc(g, 380.5, 716, 1, gp_flat(0x55605A));
    resistor(g, 327.5, 711.5, 1, 4, 7, 2); resistor(g, 334.6, 711.5, 1, 4, 7, 2);
    silk(g, 320, 696.4, 3.6, 0, GT_MID, "R57"); silk(g, 341.5, 696.4, 3.6, 0, GT_MID, "R56");
    resistor(g, 341.3, 739, 0, 4, 7, 2);
    silk(g, 362.5, 739, 3.8, 0, GT_MID, "R38");
    silk(g, 348.3, 767.5, 6, 0, GT_MID, "TH1");
    silk(g, 384.5, 749, 6, 0, GT_MID, "VR2"); silk(g, 384.5, 756.6, 3.6, 0, GT_MID, "33K");
    resistor(g, 426.8, 683, 1, 1, 0, 3); cap_disc(g, 433, 672.8);
    silk(g, 426.8, 661, 3.4, 90, GT_MID, "R39"); silk(g, 433, 661.5, 3.4, 0, GT_MID, "C9"); silk(g, 433, 684, 3.4, 0, GT_MID, "151");

    /* PIT & INT */
    title(g, 474, 656, "PIT & INT");
    push_base(g, 467.8, 690.5); push_base(g, 530.8, 690.5); push_base(g, 467.8, 746.5);
    gfx_text(g, GF_SERIF, 467.8, 716.4, 5.4, 0.75, 0, GT_MID, "GATE1", gp_flat(0xEAF6F0));
    gfx_text(g, GF_SERIF, 530.8, 716.4, 5.4, 0.75, 0, GT_MID, "IR2", gp_flat(0xEAF6F0));
    gfx_text(g, GF_SERIF, 467.8, 772.6, 5.4, 0.75, 0, GT_MID, "GATE2", gp_flat(0xEAF6F0));
    resistor(g, 490.5, 688, 1, 1, 0, 3); resistor(g, 554, 688, 1, 1, 0, 3); resistor(g, 490.5, 744, 1, 1, 0, 3);
    silk(g, 491.5, 706.6, 3.6, 0, GT_MID, "R18"); silk(g, 555, 706.6, 3.6, 0, GT_MID, "R63"); silk(g, 491.5, 763, 3.6, 0, GT_MID, "R19");
    resistor(g, 512.2, 744, 1, 4, 7, 2); silk(g, 511.8, 763, 3.4, 0, GT_MID, "R55");

    /* KEY INTERFACE */
    title(g, 649.5, 548.6, "KEY INTERFACE");
    resistor(g, 678, 489, 1, 1, 0, 3); silk(g, 678, 508.6, 3.6, 90, GT_MID, "R7");
    sip(g, 720.4, 466, 60);
    silk(g, 720.4, 530.4, 3.6, 0, GT_MID, "RA1"); silk(g, 720.4, 536, 3.6, 0, GT_MID, "3.3K");
    silk(g, 644, 530.4, 4, 0, GT_MID, "LED2");
    for (i = 0; i < 4; i++) {
        snprintf(s, sizeof s, "TR%d", 1 + i);
        to92(g, 747.5, 471.4 + i * 13.9);
        silk(g, 731.8, 463.4 + i * 13.9, 3.6, 0, GT_MID, s);
    }
    for (i = 0; i < 9; i++) {
        snprintf(s, sizeof s, "R%d", r12[i][0]);
        resistor(g, 789.6, 460 + i * 7, 0, r12[i][1], r12[i][2], r12[i][3]);
        silk(g, i == 8 ? 809 : 768, 460 + i * 7, 3.7, 0, GT_MID, s);
    }
    resistor(g, 755, 516, 0, 3, 3, 1); resistor(g, 755, 523, 0, 3, 3, 1); diode(g, 789.6, 523);
    silk(g, 734, 516, 3.6, 0, GT_MID, "R21"); silk(g, 734, 523, 3.6, 0, GT_MID, "R20"); silk(g, 805, 523, 3.6, 0, GT_MID, "D1");
    elco(g, 741, 540.8, 6.6); elco(g, 762, 540.8, 6.6);
    silk(g, 741, 530.6, 3.4, 0, GT_MID, "C1"); silk(g, 762, 530.6, 3.4, 0, GT_MID, "C8");
    silk(g, 741, 551.6, 3.4, 0, GT_MID, "3.3uF"); silk(g, 762, 551.6, 3.4, 0, GT_MID, "1uF");

    /* screws */
    hole(g, 81, 75, 1); hole(g, 210.3, 75, 0); hole(g, 553.5, 75, 1); hole(g, 889, 75, 1); hole(g, 81, 424.8, 1);
    hole(g, 889, 424.8, 1); hole(g, 81, 788.3, 1); hole(g, 476.5, 788.3, 1); hole(g, 889, 788.3, 1);
}

/* the clear plate over the middle of the board, on four posts */
static void static_cover(Gfx *g)
{
    static const double q[] = { 268, 98, 807, 98, 817, 108, 817, 541, 807, 551, 268, 551, 258, 541, 258, 108 };
    static const double s1[] = { 470, 98, 520, 98, 330, 551, 280, 551 }, s2[] = { 760, 98, 775, 98, 585, 551, 570, 551 };
    gfx_poly(g, q, 8, gp_thin(0xF2F7F0, 0.045));
    gfx_poly(g, s1, 4, gp_thin(0xFFFFFF, 0.022));
    gfx_poly(g, s2, 4, gp_thin(0xFFFFFF, 0.022));
    gfx_lines(g, q, 8, 1, 1.1, gp_thin(0xE6E7BE, 0.42));
    gfx_disc(g, 271.8, 111.8, 7.6, gp_thin(0x123026, 0.35)); screw(g, 271.8, 111.8, 6.4);
    gfx_disc(g, 803.3, 111.8, 7.6, gp_thin(0x123026, 0.35)); screw(g, 803.3, 111.8, 6.4);
    gfx_disc(g, 271.8, 536.4, 7.6, gp_thin(0x123026, 0.35)); screw(g, 271.8, 536.4, 6.4);
    gfx_disc(g, 803.3, 536.4, 7.6, gp_thin(0x123026, 0.35)); screw(g, 803.3, 536.4, 6.4);
}

/* ------------------------------------------------------------------ what moves or lights up */
/* a round LED from above; k = brightness 0..255 */
static void led(Gfx *g, double x, double y, double r, unsigned off, unsigned on, int k)
{
    double b = k / 255.0;
    unsigned mid = gfx_mix(gfx_mix(off, 0xFFFFFF, 0.22), gfx_mix(on, 0xFFFFFF, 0.78), b), rim = gfx_mix(gfx_mix(off, 0, 0.3), on, b);
    if (k > 8) gfx_disc(g, x, y, r * 2.1, gp_glow(on, 0.62 * b, x, y, r * 2.1));
    gfx_disc(g, x, y, r + 0.9, gp_flat(gfx_mix(gfx_mix(off, 0, 0.45), gfx_mix(on, 0, 0.35), b)));
    gfx_disc(g, x, y, r, gp_ball(mid, rim, x - r * 0.22 * (1 - b), y - r * 0.25 * (1 - b), r * (1.0 + 0.15 * b)));
    gfx_oval(g, x - r * 0.36, y - r * 0.42, r * 0.26, r * 0.18, gp_thin(0xFFFFFF, 0.45 + 0.35 * b));
}

#define L_RED_OFF   0x8C1D27
#define L_RED_ON    0xFF3350
#define L_GRN_OFF   0x1C6B43
#define L_GRN_ON    0x45E44B
#define L_YEL_OFF   0x8E8E52
#define L_YEL_ON    0xFFD94A

static void draw_leds(Gfx *g, const KitBoardLook *k)
{
    led(g, 124.5, 206.5, 6.9, L_RED_OFF, L_RED_ON, k->v.led[0]);
    led(g, 147, 206.5, 6.9, L_GRN_OFF, L_GRN_ON, k->v.led[1]);
    led(g, 124.5, 225.5, 6.9, L_YEL_OFF, L_YEL_ON, k->v.led[2]);
    led(g, 147, 225.5, 6.9, L_RED_OFF, L_RED_ON, k->v.led[3]);
}

static void draw_status(Gfx *g, const KitBoardLook *k)
{
    int i;
    for (i = 0; i < 12; i++) {
        double x = 296 + (i % 6) * 21, y = i < 6 ? 568 : 596;
        if (i < 6) led(g, x, y, 6.9, L_RED_OFF, L_RED_ON, k->v.status[i]);
        else if (i < 9) led(g, x, y, 6.9, L_YEL_OFF, L_YEL_ON, k->v.status[i]);
        else led(g, x, y, 6.9, L_GRN_OFF, L_GRN_ON, k->v.status[i]);
    }
}

static void draw_supply(Gfx *g, const KitBoardLook *k)
{
    int on = k->sw.power ? 235 : 0;
    led(g, 572.7, 176.5, 6.9, L_RED_OFF, L_RED_ON, on);
    led(g, 572.7, 208, 6.9, L_YEL_OFF, L_YEL_ON, on);
    led(g, 572.7, 239.5, 6.9, L_GRN_OFF, L_GRN_ON, on);
}

static void draw_led2(Gfx *g, const KitBoardLook *k) { led(g, 660.3, 529.5, 6.9, L_RED_OFF, L_RED_ON, k->v.spk_led); }

static void draw_matrix(Gfx *g, const KitBoardLook *k)
{
    int x, y;
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++) {
            int gr = k->v.dm_green[y * 8 + x], rd = k->v.dm_red[y * 8 + x], b = gr > rd ? gr : rd;
            double cx = 397.1 + (x - 3.5) * 20, cy = 183.3 + (y - 3.5) * 20;
            unsigned on = !gr ? 0xFF2B1C : !rd ? 0x37E63C : gfx_mix(0xFF2B1C, 0xFFD21C, gr >= rd ? 1 : (double)gr / rd);
            if (b > 10) gfx_disc(g, cx, cy, 10, gp_glow(on, 0.55 * b / 255.0, cx, cy, 10));
            gfx_disc(g, cx, cy, 7, gp_ball(gfx_mix(0xC4BBBC, gfx_mix(on, 0xFFFFFF, 0.42), b / 255.0),
                                           gfx_mix(0xA89FA1, on, b / 255.0), cx, cy, 7.5));
        }
}

static void segment(Gfx *g, double x0, double y0, double x1, double y1, double t, double lean, double base, GfxPaint p)
{
    double q[12], h = t / 2;
    int i;
    if (y0 == y1) {
        q[0] = x0; q[1] = y0; q[2] = x0 + h; q[3] = y0 - h; q[4] = x1 - h; q[5] = y0 - h;
        q[6] = x1; q[7] = y0; q[8] = x1 - h; q[9] = y0 + h; q[10] = x0 + h; q[11] = y0 + h;
    } else {
        q[0] = x0; q[1] = y0; q[2] = x0 + h; q[3] = y0 + h; q[4] = x0 + h; q[5] = y1 - h;
        q[6] = x0; q[7] = y1; q[8] = x0 - h; q[9] = y1 - h; q[10] = x0 - h; q[11] = y0 + h;
    }
    for (i = 0; i < 6; i++) q[2 * i] += (base - q[2 * i + 1]) * lean;
    gfx_poly(g, q, 6, p);
}

static void draw_seg7(Gfx *g, const KitBoardLook *k)
{
    const double L = 120.5, R = 139.5, T = 126, M = 143.5, B = 161, t = 4.4, e = 0.8, lean = 0.10;
    int i;
    gfx_shadow(g, 114, 118, 37.5, 58, 1, 3, 0.5);
    gfx_rect(g, 113.5, 115.5, 36.5, 59.5, 1, gp_flat(0xC9CCD6));
    gfx_rect(g, 113.5, 115.5, 36.5, 56.5, 1, gp_line(0x2B2B31, 0x1B1B1F, 113, 115, 150, 172));
    for (i = 0; i < 8; i++) {
        double b = k->v.seg[i] / 255.0;
        GfxPaint p = gp_flat(gfx_mix(0xD6D3CC, 0xFF3A28, b));
        double gx = 0, gy = 0;
        switch (i) {
        case 0: gx = (L + R) / 2; gy = T; break;           /* a */
        case 1: gx = R; gy = (T + M) / 2; break;           /* b */
        case 2: gx = R; gy = (M + B) / 2; break;           /* c */
        case 3: gx = (L + R) / 2; gy = B; break;           /* d */
        case 4: gx = L; gy = (M + B) / 2; break;           /* e */
        case 5: gx = L; gy = (T + M) / 2; break;           /* f */
        case 6: gx = (L + R) / 2; gy = M; break;           /* g */
        default: gx = 145.5; gy = 162; break;              /* dp */
        }
        if (b > 0.05) gfx_disc(g, gx + (M - gy) * lean, gy, 11, gp_glow(0xFF2010, 0.5 * b, gx + (M - gy) * lean, gy, 11));
        switch (i) {
        case 0: segment(g, L + e, T, R - e, T, t, lean, M, p); break;
        case 1: segment(g, R, T + e, R, M - e, t, lean, M, p); break;
        case 2: segment(g, R, M + e, R, B - e, t, lean, M, p); break;
        case 3: segment(g, L + e, B, R - e, B, t, lean, M, p); break;
        case 4: segment(g, L, M + e, L, B - e, t, lean, M, p); break;
        case 5: segment(g, L, T + e, L, M - e, t, lean, M, p); break;
        case 6: segment(g, L + e, M, R - e, M, t, lean, M, p); break;
        default: gfx_disc(g, 145.5, 162, 2.4, p); break;
        }
    }
}

static void draw_level(Gfx *g, const KitBoardLook *k)
{
    int i;
    for (i = 0; i < 10; i++) {                             /* 0 = bottom */
        double y = 452.2 - i * 7, b = k->v.level[i] / 255.0;
        unsigned on = i < 7 ? 0x35E33A : 0xFF3326;
        if (b > 0.05) gfx_disc(g, 134.5, y - 0.2, 12, gp_glow(on, 0.35 * b, 134.5, y, 12));
        gfx_rect(g, 127, y - 2.5, 15, 5, 0.5, gp_down(gfx_mix(0xDAD6D2, gfx_mix(on, 0xFFFFFF, 0.35), b), gfx_mix(0xBCB8B5, on, b), y - 2.5, y + 2.5));
    }
}

/* 16 x 2 characters of 5 x 8 dots in the glass x, y, w, h */
static void lcd_glass(Gfx *g, double x, double y, double w, double h, const KitVmView *v, double vr1, int power)
{
    unsigned glass = 0xA3AF93, ink = 0x1D2A33;
    double dot = w / 18.2 / 5.92 < h / 20.6 ? w / 18.2 / 5.92 : h / 20.6, pitch = dot * 5.92, dy = dot * 1.12;
    double x0 = x + (w - pitch * 16) / 2 + dot * 0.45, rowp = dot * 9.9, y0 = y + (h - rowp - 8 * dy) / 2, on, off;
    int r, i, k, c;
    gfx_rect(g, x, y, w, h, 1, gp_line(gfx_mix(glass, 0xFFFFFF, 0.10), gfx_mix(glass, 0x000000, 0.10), x, y, x + w * 0.3, y + h));
    /* VR1: turned down nothing is seen, turned up every dot shows */
    on = vr1 < 0.12 ? 0 : vr1 < 0.45 ? (vr1 - 0.12) / 0.33 : 1;
    off = vr1 > 0.55 ? (vr1 - 0.55) / 0.45 * 0.85 : 0.035 * on;
    on *= 0.92;
    if (!power) return;
    for (r = 0; r < 2; r++)
        for (i = 0; i < 16; i++)
            for (k = 0; k < 8; k++)
                for (c = 0; c < 5; c++) {
                    double a = (v->lcd_dots[r][i][k] >> (4 - c)) & 1 ? on : off;
                    if (a > 0.004) gfx_rect(g, x0 + i * pitch + c * dot, y0 + r * rowp + k * dy, dot * 0.9, dy * 0.9, 0, gp_thin(ink, a));
                }
    gfx_shadow(g, x, y - 2, w, 3, 0, 2, 0.25);
}

void board_lcd(unsigned *px, int w, int h, const KitVmView *v, double vr1, int power)
{
    Gfx g;
    memset(&g, 0, sizeof g);
    g.px = px; g.w = w; g.h = h; g.s = g.tx = 1;
    gfx_rect(&g, 0, 0, w, h, 0, gp_flat(0x2C2D2F));
    lcd_glass(&g, h * 0.05, h * 0.05, w - h * 0.1, h * 0.9, v, vr1, power);
}

static void draw_lcd(Gfx *g, const KitBoardLook *k)
{ lcd_glass(g, 614, 177.6, 179, 43, &k->v, k->sw.vr1, k->sw.power); }

static void hot_box(Gfx *g, double x, double y, double w, double h, double r)
{ gfx_frame(g, x, y, w, h, r, 1.4, gp_thin(0xFFE97A, 0.95)); }

static void draw_power(Gfx *g, const KitBoardLook *k, int hot)
{
    int on = k->sw.power;
    double y = 135.8, h = 43, m = on ? y + h * 0.44 : y + h * 0.56;
    unsigned lit = on ? 0xFF2A1E : 0x7E1A18, deep = on ? 0xC30E10 : 0x4A0D0E;
    gfx_rect(g, 832, y - 1, 27.6, h + 2, 2, gp_flat(0x0B0B0D));
    if (on) {
        gfx_rect(g, 833.5, y, 24.6, h, 2, gp_down(deep, lit, y, y + 14));
        gfx_rect(g, 834.5, m, 22.6, y + h - m - 1.5, 2, gp_down(0xFF6A50, 0xD81514, m, y + h));
        gfx_disc(g, 845.8, y + 17, 12, gp_glow(0xFFE0B0, 0.95, 845.8, y + 17, 12));
        gfx_seg(g, 836, m, 855.5, m, 0.9, gp_thin(0xFFB9A4, 0.9));
    } else {
        gfx_rect(g, 833.5, y, 24.6, h, 2, gp_down(0xA02A26, deep, y, y + h));
        gfx_rect(g, 834.5, y + 1, 22.6, m - y - 1, 2, gp_down(0xA8332E, 0x6E1614, y, m));
        gfx_seg(g, 836, m, 855.5, m, 0.9, gp_thin(0xC96A5E, 0.8));
    }
    gfx_oval(g, 840, y + (on ? 28 : 6), 3.4, 1.4, gp_thin(0xFFFFFF, 0.35));
    if (hot) hot_box(g, 829, 131.4, 33.8, 51.8, 1.5);
}

/* slide switch: metal case, black slider left or right */
static void draw_slide(Gfx *g, double x, double y, double w, int right, int hot)
{
    double kx = right ? x + w / 2 - 0.5 : x + w / 2 - 10.5;
    gfx_shadow(g, x, y - 5, w + 1.5, 13, 1, 2.4, 0.55);
    gfx_rect(g, x, y - 5.6, w, 11.2, 1, gp_down(0xEDEAE4, 0xA8A49D, y - 5.6, y + 5.6));
    gfx_frame(g, x + 0.3, y - 5.3, w - 0.6, 10.6, 1, 0.5, gp_thin(0x5F5B55, 0.7));
    gfx_rect(g, x + w / 2 - 11.5, y - 3.9, 23, 7.8, 0.6, gp_flat(0x141416));
    gfx_rect(g, kx, y - 3.4, 11, 6.8, 0.6, gp_down(0x4B4C54, 0x25262B, y - 3.4, y + 3.4));
    gfx_seg(g, kx + 3, y - 2.6, kx + 3, y + 2.6, 0.6, gp_thin(0x8B8D98, 0.8));
    gfx_seg(g, kx + 5.5, y - 2.6, kx + 5.5, y + 2.6, 0.6, gp_thin(0x8B8D98, 0.8));
    gfx_seg(g, kx + 8, y - 2.6, kx + 8, y + 2.6, 0.6, gp_thin(0x8B8D98, 0.8));
    if (hot) hot_box(g, x - 0.8, y - 6.4, w + 1.6, 12.8, 1.4);
}

/* jumper cap over the pins from (x0,y0) to (x1,y1) */
static void cap_on(Gfx *g, double x0, double y0, double x1, double y1)
{
    double x = x0 - 3.3, y = y0 - 3.3, w = x1 - x0 + 6.6, h = y1 - y0 + 6.6;
    gfx_shadow(g, x, y + 0.6, w + 1.6, h + 1.2, 1, 1.8, 0.6);
    gfx_rect(g, x, y, w, h, 1, gp_line(0x50525B, 0x1A1B1F, x, y, x + w * 0.7, y + h));
    gfx_frame(g, x + 0.3, y + 0.3, w - 0.6, h - 0.6, 1, 0.5, gp_thin(0x858894, 0.65));
    gfx_rect(g, (x0 + x1) / 2 - 1.8, (y0 + y1) / 2 - 1.8, 3.6, 3.6, 0.8, gp_thin(0x101114, 0.75));
}

static void draw_p6(Gfx *g, const KitBoardLook *k, int hot)
{
    header(g, 320.4, 655.2, 2, 3);
    if (k->sw.p6_adc) { cap_on(g, 320.4, 655.2, 320.4, 662.2); cap_on(g, 320.4, 669.2, 327.4, 669.2); }
    else { cap_on(g, 320.4, 655.2, 327.4, 655.2); cap_on(g, 320.4, 662.2, 320.4, 669.2); }
    if (hot) hot_box(g, 315.8, 650.6, 16.2, 23.2, 1);
}

static void draw_p2(Gfx *g, const KitBoardLook *k, int hot)
{
    int i;
    header(g, 379.9, 655.2, 2, 3);
    for (i = 0; i < 3; i++) if (k->sw.p2[i]) cap_on(g, 379.9, 655.2 + i * 7, 386.9, 655.2 + i * 7);
    if (hot >= BP_P2A && hot <= BP_P2C) hot_box(g, 375.6, 651.3 + (hot - BP_P2A) * 7, 15.6, 7.8, 1);
}

static void draw_p8(Gfx *g, const KitBoardLook *k, int hot)
{
    header(g, 173.8, 292, 3, 1);
    if (k->sw.p8 == 1) cap_on(g, 173.8, 292, 180.8, 292);
    if (k->sw.p8 == 2) cap_on(g, 180.8, 292, 187.8, 292);
    if (hot) hot_box(g, 169, 287.2, 23.6, 9.6, 1);
}

static void draw_dip(Gfx *g, const KitBoardLook *k, int hot)
{
    int i;
    gfx_shadow(g, 347, 701, 27, 30, 1, 2, 0.55);
    gfx_rect(g, 346.5, 700, 25.6, 29.6, 1, gp_line(0x3A3C44, 0x1E1F24, 346, 700, 372, 730));
    gfx_text(g, GF_SANS, 368.8, 706.5, 3.2, 0.55, 90, GT_MID, "ON", gp_thin(0xE8EAEE, 0.95));
    for (i = 0; i < 4; i++) {
        double y = 704.2 + i * 7;
        char s[2];
        s[0] = (char)('1' + i); s[1] = 0;
        gfx_text(g, GF_SANS, 349.6, y, 3.4, 0.55, 0, GT_MID, s, gp_thin(0xE8EAEE, 0.95));
        gfx_rect(g, 353, y - 2.3, 12, 4.6, 0.4, gp_flat(0x0C0C0E));
        gfx_rect(g, k->sw.dip2[i] ? 359.2 : 353.4, y - 1.9, 5.4, 3.8, 0.5, gp_down(0xFFFFFF, 0xC6CAD1, y - 1.9, y + 1.9));
        if (hot == BP_DIP1 + i) hot_box(g, 347.3, y - 3.3, 19.2, 6.6, 1);
    }
}

/* round trimmer with a slot; v = 0..1 of 270 degrees */
static void draw_pot(Gfx *g, double x, double y, double v, int hot)
{
    double a = (-135 + 270 * v) * 3.14159265 / 180, s = sin(a), c = -cos(a);
    gfx_shadow(g, x - 11.5, y - 10.5, 25, 25, 12, 3, 0.55);
    gfx_ring(g, x, y, 13.4, 0.9, gp_thin(SILK, 0.95));
    gfx_disc(g, x, y, 12.2, gp_ball(0x3A5DB4, 0x1C2F6B, x - 4, y - 5, 18));
    gfx_disc(g, x, y, 9, gp_ball(0xFFFFFF, 0xC3CAD6, x - 3, y - 3, 12));
    gfx_ring(g, x, y, 9, 0.5, gp_thin(0x6E7889, 0.8));
    gfx_seg(g, x - s * 5.6, y - c * 5.6, x + s * 5.6, y + c * 5.6, 2.1, gp_thin(0x3A4150, 0.9));
    gfx_seg(g, x - c * 3, y + s * 3, x + c * 3, y - s * 3, 1.6, gp_thin(0x3A4150, 0.7));
    gfx_disc(g, x + s * 7.3, y + c * 7.3, 1.0, gp_flat(0xD02A20));               /* where it points */
    if (hot) gfx_ring(g, x, y, 13.8, 1.4, gp_thin(0xFFE97A, 0.95));
}

static void draw_thermistor(Gfx *g, const KitBoardLook *k, int hot)
{
    double x = 345.3, y = 753.3, h = (k->sw.temp - 25) / 45.0;
    unsigned c = h > 0 ? gfx_mix(0xC58A55, 0xFF4A20, h) : gfx_mix(0xC58A55, 0x4A7FD0, -h);
    gfx_frame(g, x - 18, y - 7.3, 36, 14.6, 7.3, 0.9, gp_thin(SILK, 0.95));
    gfx_seg(g, x - 14, y, x - 8, y, 1, gp_flat(METAL)); gfx_seg(g, x + 8, y, x + 14, y, 1, gp_flat(METAL));
    gfx_disc(g, x - 14, y, 1.8, gp_flat(METAL)); gfx_disc(g, x + 14, y, 1.8, gp_flat(METAL));
    gfx_shadow(g, x - 7.5, y - 4, 17, 11, 5, 2, 0.5);
    if (h > 0.05) gfx_disc(g, x, y, 14, gp_glow(0xFF5A20, 0.5 * h, x, y, 14));
    gfx_oval(g, x, y, 8.6, 5, gp_ball(gfx_mix(c, 0xFFFFFF, 0.35), gfx_mix(c, 0x000000, 0.25), x - 2, y - 1.6, 9));
    if (hot) hot_box(g, x - 19, y - 8.2, 38, 16.4, 8);
}

static void draw_push(Gfx *g, double x, double y, int down, int hot)
{
    if (!down) gfx_shadow(g, x - 9, y - 8.5, 20, 20, 9.5, 2, 0.5);
    gfx_disc(g, x, y, 9.8, gp_flat(0x0D0E11));
    gfx_disc(g, x, y, down ? 8.7 : 9.4, down ? gp_ball(0x1B1D24, 0x2E3039, x, y, 9) : gp_ball(0x4A4D5C, 0x23252E, x - 3, y - 3.5, 13));
    if (hot) gfx_ring(g, x, y, 10.4, 1.4, gp_thin(0xFFE97A, 0.95));
}

static void draw_reset(Gfx *g, int down, int hot, int power)
{
    double x = 838.5, y = down ? 490.6 : 488.8, w = 35.5, h = 50;
    double f = down ? 0.12 : 0;
    gfx_shadow(g, x, 491, w + 3, h + 1.5, 1.5, down ? 1.6 : 3.4, 0.6);
    gfx_rect(g, x, y, w, h, 1.6, gp_line(gfx_mix(0xA6ABB6, 0, f), gfx_mix(0x6F747F, 0, f), x, y, x + w, y + h));
    gfx_rect(g, x + 2.6, y + 2.2, w - 5.2, 19, 1, gp_down(gfx_mix(0xA0A5B0, 0, f), gfx_mix(0x969BA7, 0, f), y, y + 20));
    gfx_rect(g, x + 2.6, y + 21.6, w - 5.2, h - 25.4, 1, gp_down(gfx_mix(0x888D99, 0, f), gfx_mix(0x7B808C, 0, f), y + 21, y + h));
    gfx_seg(g, x + 2.8, y + 21.4, x + w - 2.8, y + 21.4, 0.8, gp_thin(0xCDD2DC, 0.8));
    gfx_seg(g, x + 0.8, y + 0.8, x + w - 0.8, y + 0.8, 0.7, gp_thin(0xD6DAE2, 0.8));
    gfx_disc(g, x + w / 2, y + 11.4, 5.4, gp_flat(0x3B1214));
    gfx_disc(g, x + w / 2, y + 11.4, 4.6, gp_ball(power ? 0xE0474A : 0xB33A3C, 0x8E1418, x + w / 2 - 1.2, y + 10, 6));
    if (hot) hot_box(g, x - 0.8, y - 0.8, w + 1.6, h + 1.6, 2);
}

static const struct { const char *name; signed char col, row; } KEYS[25] = {
    { "0", 2, 3 }, { "1", 3, 3 }, { "2", 4, 3 }, { "3", 5, 3 }, { "4", 2, 2 }, { "5", 3, 2 }, { "6", 4, 2 }, { "7", 5, 2 },
    { "8", 2, 1 }, { "9", 3, 1 }, { "A", 4, 1 }, { "B", 5, 1 }, { "C", 2, 0 }, { "D", 3, 0 }, { "E", 4, 0 }, { "F", 5, 0 },
    { ":", 0, 3 }, { "STP", 1, 0 }, { "GO", 0, 0 }, { "REG", 1, 1 }, { "-", 0, 2 }, { "+", 0, 1 }, { "DA", 1, 2 }, { "AD", 1, 3 },
    { "MON", -1, 3 },
};

static void draw_key(Gfx *g, int key, int down, int hot)
{
    double x = 570.8 + KEYS[key].col * 52.5 + 1.4, y = 569.3 + KEYS[key].row * 52.5 + 1.4, w = 49.7, h = 49.7, d = down ? 2.6 : 0;
    int pale = key == KK_REG || key == KK_MON;
    unsigned top = pale ? 0xF7F3EF : 0xF4CBA4, side = pale ? 0xC9C2BC : 0xC5936B, low = pale ? 0xDDD7D2 : 0xD9A880;
    unsigned dark = pale ? 0xA59E98 : 0xA8784F;
    double fx = x + 7.4, fy = y + 3.6 + d, fw = w - 13.4, fh = h - 12.4;
    if (down) { side = gfx_mix(side, 0, 0.14); low = gfx_mix(low, 0, 0.12); dark = gfx_mix(dark, 0, 0.12); top = gfx_mix(top, 0, 0.07); }
    gfx_rect(g, x - 1.2, y - 1.2, w + 2.4, h + 2.4, 3, gp_thin(0x06241B, 0.75));       /* the gap */
    gfx_rect(g, x, y, w, h, 3.4, gp_line(gfx_mix(side, 0xFFFFFF, 0.06), side, x, y, x + w * 0.5, y + h));
    {   /* front and right side of the cap */
        double a[8], b[8];
        a[0] = fx - 1; a[1] = fy + fh; a[2] = fx + fw + 1; a[3] = fy + fh; a[4] = x + w - 2.6; a[5] = y + h - 1; a[6] = x + 2.6; a[7] = y + h - 1;
        b[0] = fx + fw; b[1] = fy; b[2] = x + w - 1; b[3] = y + 2.6; b[4] = x + w - 1; b[5] = y + h - 2.6; b[6] = fx + fw; b[7] = fy + fh;
        gfx_poly(g, a, 4, gp_down(low, dark, fy + fh, y + h + 3));
        gfx_poly(g, b, 4, gp_line(gfx_mix(low, 0xFFFFFF, 0.12), side, fx + fw, 0, x + w, 0));
    }
    gfx_rect(g, fx, fy, fw, fh, 3, gp_line(gfx_mix(top, 0, down ? 0.08 : 0.03), gfx_mix(top, 0xFFFFFF, down ? 0 : 0.12), fx, fy, fx + fw, fy + fh));
    gfx_frame(g, fx + 0.3, fy + 0.3, fw - 0.6, fh - 0.6, 3, 0.7, gp_thin(0xFFFFFF, down ? 0.2 : 0.5));
    {
        const char *s = KEYS[key].name;
        double cx = fx + fw / 2, cy = fy + fh / 2 + 0.6, tx = g->tx;
        GfxPaint ink = gp_flat(0x1A1614);
        if (*s == ':') { gfx_disc(g, cx, cy - 5.6, 1.6, ink); gfx_disc(g, cx, cy + 5.6, 1.6, ink); }
        else if (*s == '-') gfx_seg(g, cx - 5.2, cy, cx + 5.2, cy, 1.5, ink);
        else if (*s == '+') { gfx_seg(g, cx - 5.4, cy, cx + 5.4, cy, 1.5, ink); gfx_seg(g, cx, cy - 5.4, cx, cy + 5.4, 1.5, ink); }
        else if (*s == '0') gfx_frame(g, cx - 3.3, cy - 5.2, 6.6, 10.4, 3.3, 1.75, ink);
        else {
            g->tx = s[1] ? (s[2] ? 0.80 : 0.86) : 0.94;
            gfx_text(g, GF_SANS, cx, cy, 10.4, 1.75, 0, GT_MID, s, ink);
            g->tx = tx;
        }
    }
    if (hot) gfx_frame(g, x + 0.4, y + 0.4, w - 0.8, h - 0.8, 3.2, 1.5, gp_thin(0xFFF08A, 0.95));
}

/* grey plug of the serial cable at the right edge */
static void draw_plug(Gfx *g, const KitBoardLook *k, int hot)
{
    int i;
    double x = k->cable ? 0 : 14;
    if (!k->cable) {                                       /* only the socket's metal rim */
        gfx_rect(g, 896, 228, 6, 53, 0.8, gp_line(0xE8E8E4, 0x8F8F8A, 896, 0, 902, 0));
        gfx_rect(g, 899.5, 233, 3, 43, 0.6, gp_flat(0x3E4146));
        if (hot) hot_box(g, 894.5, 226.5, 9, 56, 1.5);
        return;
    }
    gfx_rect(g, 893.5, 228, 6, 53, 0.8, gp_line(0xE8E8E4, 0x8F8F8A, 893, 0, 900, 0));
    gfx_shadow(g, 900, 211, 40, 92, 3, 5, 0.6);
    gfx_rect(g, 899 + x, 209, 9, 91, 2.5, gp_line(0xA9A8A2, 0x85847E, 899, 0, 908, 0));
    gfx_rect(g, 906 + x, 212.5, 40, 84, 3, gp_line(0xA7A6A0, 0x7F7E78, 906, 212, 912, 296));
    gfx_rect(g, 910 + x, 226, 40, 57, 3, gp_line(0x9A9993, 0x8A8983, 910, 226, 930, 283));
    for (i = 0; i < 3; i++) gfx_rect(g, 921 + i * 4.2 + x, 238 + i * 2, 1.6, 33 - i * 4, 0.6, gp_thin(0x55544F, 0.8));
    gfx_seg(g, 908 + x, 213.5, 930, 213.5, 0.8, gp_thin(0xD5D4CE, 0.8));
    if (hot) gfx_frame(g, 898, 208, 40, 93, 3, 1.4, gp_thin(0xFFE97A, 0.95));
}

/* ------------------------------------------------------------------ list of everything that changes */
typedef struct { short id; float x, y, w, h; } Place;
enum { D_LCD = 100, D_MATRIX, D_SEG7, D_LEDS, D_LEVEL, D_STATUS, D_SUPPLY, D_LED2, D_POWER, D_SPK, D_MODE, D_P2, D_P6, D_P8,
       D_DIP, D_VR1, D_VR2, D_TH1, D_PLUG };
static const Place DYN[] = {
    { D_LCD, 612, 175, 183, 48 }, { D_MATRIX, 314, 100, 167, 167 }, { D_SEG7, 109, 111, 48, 68 }, { D_LEDS, 108, 190, 54, 52 },
    { D_LEVEL, 121, 384, 28, 74 }, { D_STATUS, 280, 552, 137, 60 }, { D_SUPPLY, 557, 161, 31, 94 }, { D_LED2, 645, 514, 31, 31 },
    { D_POWER, 827, 129, 38, 57 }, { D_SPK, 840, 353, 40, 18 }, { D_MODE, 833, 436, 42, 18 }, { D_P2, 374, 649, 20, 27 },
    { D_P6, 314, 649, 20, 27 }, { D_P8, 167, 285, 28, 14 }, { D_DIP, 344, 698, 31, 35 }, { D_VR1, 554, 114, 31, 32 },
    { D_VR2, 393, 736, 31, 33 }, { D_TH1, 324, 739, 42, 29 }, { D_PLUG, 890, 205, 40, 100 },
};
#define NDYN ((int)(sizeof DYN / sizeof DYN[0]))

static const Place BUTTON[4] = {            /* RESET GATE1 GATE2 IR2 */
    { KK_RESET, 835, 485, 43, 60 }, { KK_GATE1, 456, 678.5f, 25, 25 }, { KK_GATE2, 456, 734.5f, 25, 25 }, { KK_IR2, 519, 678.5f, 25, 25 },
};

static void key_place(int key, Place *p)
{
    p->id = (short)key;
    p->x = (float)(570.8 + KEYS[key].col * 52.5); p->y = (float)(569.3 + KEYS[key].row * 52.5);
    p->w = p->h = 52.5f;
}

static int differs(const KitBoardLook *a, const KitBoardLook *b, int what)
{
#define NE(f) (memcmp(&a->f, &b->f, sizeof a->f) != 0)
#define HOT(p) ((a->hot == (p)) != (b->hot == (p)))
    if (what < KK_COUNT) return ((a->keys ^ b->keys) >> what) & 1 || HOT(what) || (what == KK_RESET && NE(sw.power));
    switch (what) {
    case D_LCD: return NE(v.lcd_dots) || NE(sw.vr1) || NE(sw.power);
    case D_MATRIX: return NE(v.dm_red) || NE(v.dm_green);
    case D_SEG7: return NE(v.seg);
    case D_LEDS: return NE(v.led);
    case D_LEVEL: return NE(v.level);
    case D_STATUS: return NE(v.status);
    case D_SUPPLY: return NE(sw.power);
    case D_LED2: return NE(v.spk_led);
    case D_POWER: return NE(sw.power) || HOT(BP_POWER);
    case D_SPK: return NE(sw.speaker) || HOT(BP_SPEAKER);
    case D_MODE: return NE(sw.pc_mode) || HOT(BP_MODE);
    case D_P2: return NE(sw.p2) || HOT(BP_P2A) || HOT(BP_P2B) || HOT(BP_P2C);
    case D_P6: return NE(sw.p6_adc) || HOT(BP_P6);
    case D_P8: return NE(sw.p8) || HOT(BP_P8);
    case D_DIP: return NE(sw.dip2) || HOT(BP_DIP1) || HOT(BP_DIP2) || HOT(BP_DIP3) || HOT(BP_DIP4);
    case D_VR1: return NE(sw.vr1) || HOT(BP_VR1);
    case D_VR2: return NE(sw.vr2) || HOT(BP_VR2);
    case D_TH1: return NE(sw.temp) || HOT(BP_TH1);
    case D_PLUG: return NE(cable) || HOT(BP_SERIAL);
    }
    return 0;
#undef NE
#undef HOT
}

static void draw_one(Gfx *g, const KitBoardLook *k, int what)
{
    if (what < 25) { draw_key(g, what, (int)((k->keys >> what) & 1), k->hot == what); return; }
    switch (what) {
    case KK_RESET: draw_reset(g, (int)((k->keys >> KK_RESET) & 1), k->hot == KK_RESET, k->sw.power); break;
    case KK_GATE1: draw_push(g, 467.8, 690.5, (int)((k->keys >> KK_GATE1) & 1), k->hot == KK_GATE1); break;
    case KK_GATE2: draw_push(g, 467.8, 746.5, (int)((k->keys >> KK_GATE2) & 1), k->hot == KK_GATE2); break;
    case KK_IR2: draw_push(g, 530.8, 690.5, (int)((k->keys >> KK_IR2) & 1), k->hot == KK_IR2); break;
    case D_LCD: draw_lcd(g, k); break;
    case D_MATRIX: draw_matrix(g, k); break;
    case D_SEG7: draw_seg7(g, k); break;
    case D_LEDS: draw_leds(g, k); break;
    case D_LEVEL: draw_level(g, k); break;
    case D_STATUS: draw_status(g, k); break;
    case D_SUPPLY: draw_supply(g, k); break;
    case D_LED2: draw_led2(g, k); break;
    case D_POWER: draw_power(g, k, k->hot == BP_POWER); break;
    case D_SPK: draw_slide(g, 843.2, 362, 32.4, k->sw.speaker, k->hot == BP_SPEAKER); break;
    case D_MODE: draw_slide(g, 836.5, 445.3, 34, k->sw.pc_mode, k->hot == BP_MODE); break;
    case D_P2: draw_p2(g, k, k->hot); break;
    case D_P6: draw_p6(g, k, k->hot == BP_P6); break;
    case D_P8: draw_p8(g, k, k->hot == BP_P8); break;
    case D_DIP: draw_dip(g, k, k->hot); break;
    case D_VR1: draw_pot(g, 571, 129.3, k->sw.vr1, k->hot == BP_VR1); break;
    case D_VR2: draw_pot(g, 408, 751.5, k->sw.vr2, k->hot == BP_VR2); break;
    case D_TH1: draw_thermistor(g, k, k->hot == BP_TH1); break;
    case D_PLUG: draw_plug(g, k, k->hot == BP_SERIAL); break;
    }
}

/* ------------------------------------------------------------------ the picture */
KitBoard *board_new(void) { return (KitBoard *)calloc(1, sizeof(KitBoard)); }

void board_free(KitBoard *b)
{
    if (!b) return;
    gfx_drop(&b->base);
    gfx_drop(&b->pic);
    free(b);
}

const unsigned *board_pixels(const KitBoard *b) { return b->pic.px; }

static KitRect to_pixels(const Gfx *g, const Place *p)
{
    KitRect r;
    int x1 = (int)ceil((p->x + p->w) * g->s + g->ox), y1 = (int)ceil((p->y + p->h) * g->s + g->oy);
    r.x = (int)floor(p->x * g->s + g->ox); r.y = (int)floor(p->y * g->s + g->oy);
    if (r.x < 0) r.x = 0;
    if (r.y < 0) r.y = 0;
    if (x1 > g->w) x1 = g->w;
    if (y1 > g->h) y1 = g->h;
    r.w = x1 - r.x; r.h = y1 - r.y;
    return r;
}

static int make_base(KitBoard *b, int w, int h, unsigned back)
{
    Gfx *g = &b->base;
    double sx = w / BOARD_W, sy = h / BOARD_H;
    int i;
    b->ready = 0;
    gfx_drop(&b->base);
    gfx_drop(&b->pic);
    if (!gfx_make(&b->base, w, h) || !gfx_make(&b->pic, w, h)) return 0;
    b->w = w; b->h = h; b->back = back;
    for (i = 0; i < w * h; i++) g->px[i] = back;
    g->s = sx < sy ? sx : sy;
    g->ox = floor((w - BOARD_W * g->s) / 2) - OX * g->s;
    g->oy = floor((h - BOARD_H * g->s) / 2) - OY * g->s;
    g->tx = 0.87;
    b->pic.s = g->s; b->pic.ox = g->ox; b->pic.oy = g->oy; b->pic.tx = g->tx;
    static_pcb(g);
    static_parts(g);
    static_cover(g);
    return 1;
}

static void whole(KitRect *all, const KitRect *r, int n)
{
    int x1 = all->x + all->w, y1 = all->y + all->h;
    if (n == 0) { *all = *r; return; }
    if (r->x + r->w > x1) x1 = r->x + r->w;
    if (r->y + r->h > y1) y1 = r->y + r->h;
    if (r->x < all->x) all->x = r->x;
    if (r->y < all->y) all->y = r->y;
    all->w = x1 - all->x; all->h = y1 - all->y;
}

int board_draw(KitBoard *b, int w, int h, unsigned back, const KitBoardLook *look, KitRect *changed, int cap)
{
    int i, n = 0, fresh = 0;
    KitRect all = { 0, 0, 0, 0 };
    if (w < 8 || h < 8) return 0;
    if (!b->ready || b->w != w || b->h != h || b->back != back) {
        if (!make_base(b, w, h, back)) return 0;
        gfx_copy(&b->pic, &b->base, 0, 0, w, h);
        fresh = 1;
    }
    for (i = 0; i < NDYN + 25 + 4; i++) {
        Place p;
        KitRect r;
        if (i < NDYN) p = DYN[i];
        else if (i < NDYN + 25) key_place(i - NDYN, &p);
        else p = BUTTON[i - NDYN - 25];
        if (!fresh && !differs(look, &b->was, p.id)) continue;
        r = to_pixels(&b->pic, &p);
        if (r.w <= 0 || r.h <= 0) continue;
        if (!fresh) gfx_copy(&b->pic, &b->base, r.x, r.y, r.w, r.h);
        draw_one(&b->pic, look, p.id);
        whole(&all, &r, n);
        if (n < cap) changed[n] = r;
        n++;
    }
    b->was = *look;
    b->ready = 1;
    if (fresh) { all.x = all.y = 0; all.w = w; all.h = h; }
    if ((fresh || n > cap) && cap > 0) { changed[0] = all; return 1; }
    return n;
}

/* ------------------------------------------------------------------ touching */
static const Place TOUCH[] = {
    { BP_POWER, 828, 130, 36, 55 }, { BP_SPEAKER, 841, 354, 37, 16 }, { BP_MODE, 834, 437, 39, 16 },
    { BP_P2A, 375, 649.5f, 17, 9.2f }, { BP_P2B, 375, 658.7f, 17, 7 }, { BP_P2C, 375, 665.7f, 17, 9.2f },
    { BP_P6, 315, 650, 18, 25 }, { BP_P8, 168, 286, 26, 12 },
    { BP_DIP1, 345, 699.5f, 29, 8.2f }, { BP_DIP2, 345, 707.7f, 29, 7 }, { BP_DIP3, 345, 714.7f, 29, 7 }, { BP_DIP4, 345, 721.7f, 29, 8.8f },
    { BP_VR1, 557, 115, 28, 28.6f }, { BP_VR2, 394, 737.5f, 28, 28 }, { BP_TH1, 326, 744.5f, 38.6f, 17.6f }, { BP_SERIAL, 893, 208, 37, 93 },
    { KK_RESET, 837, 487, 39, 54 }, { KK_GATE1, 451, 674, 33.5f, 33 }, { KK_GATE2, 451, 730, 33.5f, 33 }, { KK_IR2, 514, 674, 33.5f, 33 },
};

int board_hit(const KitBoard *b, double x, double y)
{
    double u, v;
    int i;
    if (!b->ready) return BP_NONE;
    u = (x - b->pic.ox) / b->pic.s; v = (y - b->pic.oy) / b->pic.s;
    for (i = 0; i < 25; i++) {
        Place p;
        key_place(i, &p);
        if (u >= p.x && u < p.x + p.w && v >= p.y && v < p.y + p.h) return i;
    }
    for (i = 0; i < (int)(sizeof TOUCH / sizeof TOUCH[0]); i++) {
        const Place *p = &TOUCH[i];
        if (u >= p->x && u < p->x + p->w && v >= p->y && v < p->y + p->h) return p->id;
    }
    return BP_NONE;
}

void board_place(const KitBoard *b, int part, KitRect *r)
{
    int i;
    Place p;
    memset(r, 0, sizeof *r);
    if (part < 0) return;
    if (part < 25) { key_place(part, &p); *r = to_pixels(&b->pic, &p); return; }
    for (i = 0; i < (int)(sizeof TOUCH / sizeof TOUCH[0]); i++)
        if (TOUCH[i].id == part) { *r = to_pixels(&b->pic, &TOUCH[i]); return; }
}

const char *board_hint(int part)
{
    switch (part) {
    case KK_COLON: return "Key ':'  (only a program can use it, code 10H)";
    case KK_STP: return "STP: execute one instruction of the program (KIT mode)";
    case KK_GO: return "GO: run the program from the address shown (KIT mode)";
    case KK_REG: return "REG: look at and change the registers, + and - for the next one (KIT mode)";
    case KK_MINUS: return "-: previous address or register";
    case KK_PLUS: return "+: next address or register (and store the byte)";
    case KK_DA: return "DA: type data (machine code) for the address shown (KIT mode)";
    case KK_AD: return "AD: type an address, segment first (KIT mode)";
    case KK_MON: return "MON: stop the program (NMI), the monitor takes over. Registers stay.";
    case KK_RESET: return "RESET: the monitor starts again. The program stays in the RAM.";
    case KK_GATE1: return "GATE1: holds counter 1 of the 8253 while pressed";
    case KK_GATE2: return "GATE2: holds counter 2 of the 8253 while pressed";
    case KK_IR2: return "IR2: interrupt request 2 of the 8259";
    case BP_POWER: return "POWER switch: off and on again clears the RAM";
    case BP_SPEAKER: return "SPEAKER on or off";
    case BP_MODE: return "SELECT MODE: KIT = keypad and LCD, PC = serial cable. Press RESET after changing it.";
    case BP_P2A: return "P2: OUT1 of the 8253 to CLK2 (cap on or off)";
    case BP_P2B: return "P2: OUT1 of the 8253 to IR0 of the 8259 (cap on or off)";
    case BP_P2C: return "P2: OUT2 of the 8253 to IR1 of the 8259 (cap on or off)";
    case BP_P6: return "P6: ports 18H-1EH go to the dot matrix (DOT/CS) or to the A/D converter (AD/CS)";
    case BP_P8: return "P8: D/A output to the level meter (left), to DIP2 switch 1 (right), or no cap";
    case BP_DIP1: return "DIP2-1: D/A output to the A/D input (P8 to the right)";
    case BP_DIP2: return "DIP2-2: thermistor TH1 to the A/D input";
    case BP_DIP3: return "DIP2-3: pin H1 to the A/D input (nothing connected = 0 V)";
    case BP_DIP4: return "DIP2-4: knob VR2 to the A/D input";
    case BP_VR1: return "VR1: contrast of the LCD (drag or turn the mouse wheel)";
    case BP_VR2: return "VR2: 0 to 5 V for the A/D converter (drag or turn the mouse wheel)";
    case BP_TH1: return "TH1: thermistor. Drag or turn the mouse wheel to warm it up or cool it down.";
    case BP_SERIAL: return "RS-232C: the cable to the PC. It is plugged in when the port 'Virtual kit' is used.";
    }
    if (part >= 0 && part < 16) return "Keys 0-9, A-F: also on the PC's keyboard";
    return "";
}
