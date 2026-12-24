/* kitview.c - information beside the board, and the big displays (see kitview.h). Light colours,
 * every LED drawn with a clear outline. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kitboard.h"
#include "kitview.h"

#define DW 580.0
#define DH 640.0

/* colours */
#define C_BG       0xF2F4F7
#define C_CARD     0xFFFFFF
#define C_CARDLINE 0xD6DBE1
#define C_TITLE    0x1F2D3A
#define C_SUB      0x6A7684
#define C_FAINT    0xA3ACB7
#define C_TEXT     0x1F2D3A
#define C_OFF      0xE4E8EC     /* LED / segment off */
#define C_OFFLINE  0x98A3AF
#define C_RED      0xE53935
#define C_REDLINE  0xB3261E
#define C_GREEN    0x22B14C
#define C_GREENLINE 0x147A32
#define C_YELLOW   0xFFC107
#define C_YELLOWLINE 0xC48F00
#define C_BOARD    0xF7F8FA

typedef struct { const KitDraw *d; double s, ox, oy; } V;

static void R(V *v, double x, double y, double w, double h, double r, unsigned fill, unsigned line)
{ v->d->rect(v->d->ctx, v->ox + x * v->s, v->oy + y * v->s, w * v->s, h * v->s, r * v->s, fill, line); }
static void C(V *v, double cx, double cy, double r, unsigned fill, unsigned line, double lw)
{ v->d->circle(v->d->ctx, v->ox + cx * v->s, v->oy + cy * v->s, r * v->s, fill, line, lw * v->s); }
static void T(V *v, double x, double y, const char *s, double size, int flags, unsigned color)
{ v->d->text(v->d->ctx, v->ox + x * v->s, v->oy + y * v->s, s, size * v->s, flags, color); }
static void P(V *v, const double *xy, int n, unsigned fill)
{
    double t[16];
    int i;
    for (i = 0; i < n && i < 8; i++) {
        t[2 * i] = v->ox + xy[2 * i] * v->s;
        t[2 * i + 1] = v->oy + xy[2 * i + 1] * v->s;
    }
    v->d->poly(v->d->ctx, t, n < 8 ? n : 8, fill);
}

/* text that must not get longer than w: cut with dots (letters are taken as a bit more than half as
   wide as high) */
static void Tw(V *v, double x, double y, double w, const char *s, double size, int flags, unsigned color)
{
    char t[200];
    int max = (int)(w / (size * ((flags & KV_MONO) ? 0.605 : 0.545)));
    if ((int)strlen(s) <= max || max < 4) { T(v, x, y, s, size, flags, color); return; }
    if (max > (int)sizeof t - 1) max = (int)sizeof t - 1;
    snprintf(t, sizeof t, "%.*s...", max - 3, s);
    T(v, x, y, t, size, flags, color);
}

/* colour between a and b (k = 0..255) */
static unsigned mix(unsigned a, unsigned b, int k)
{
    unsigned out = 0;
    int sh;
    for (sh = 0; sh <= 16; sh += 8) {
        int ca = (a >> sh) & 0xFF, cb = (b >> sh) & 0xFF;
        out |= (unsigned)(ca + (cb - ca) * k / 255) << sh;
    }
    return out;
}

static void card(V *v, double x, double y, double w, double h, const char *title, const char *sub)
{
    R(v, x, y, w, h, 8, C_CARD, C_CARDLINE);
    T(v, x + 12, y + 9, title, 12.5, KV_BOLD, C_TITLE);
    if (sub) T(v, x + 12, y + 27, sub, 10.5, 0, C_SUB);
}

/* one LED: brightness k of colour (on, online) */
static void led(V *v, double cx, double cy, double r, int k, unsigned on, unsigned online)
{
    C(v, cx, cy, r, mix(C_OFF, on, k), mix(C_OFFLINE, online, k), 1.4);
    if (k > 40) C(v, cx - r * 0.32, cy - r * 0.32, r * 0.28, mix(mix(C_OFF, on, k), 0xFFFFFF, 110), KV_NONE, 0);
}

static void bin8(unsigned v, char *out)
{
    int i;
    for (i = 0; i < 8; i++) out[i] = (char)('0' + ((v >> (7 - i)) & 1));
    out[8] = 0;
}

void kitview_speed_text(double speed, char *buf, int size)
{
    if (speed >= 0.999) snprintf(buf, (size_t)size, "1x (real kit)");
    else snprintf(buf, (size_t)size, "1/%.0fx (slow motion)", 1.0 / speed);
}

/* ------------------------------------------------------------------ state */
int kitview_running(const KitPanel *p)
{
    return p->sw.power && !p->paused && p->v.stop < 0 && !p->v.in_rom && p->v.ended != VM_HLT;
}

/* what the kit is doing: a word for the coloured label, one line of text, one more line */
static void state_text(const KitPanel *p, const char **word, unsigned *color, unsigned *ink, char *a, int an, char *b, int bn)
{
    const KitVmView *k = &p->v;
    int why = k->stop >= 0 ? k->stop : k->ended;
    a[0] = b[0] = 0;
    *ink = C_TEXT;
    if (!p->sw.power) {
        *word = "OFF"; *color = 0x8A96A3;
        snprintf(a, (size_t)an, "The kit has no power.");
        snprintf(b, (size_t)bn, "Click the POWER switch (top right of the board).");
        return;
    }
    if (k->stop >= 0 || k->ended >= 0) {
        *ink = k->stop >= 0 || why == VM_HLT ? 0xB3261E : C_TEXT;
        switch (why) {
        case VM_INT3:    snprintf(a, (size_t)an, "INT 3: back to the kit's monitor."); break;
        case VM_HLT:     snprintf(a, (size_t)an, "HLT: the CPU stopped. RESET or MON goes on."); break;
        case VM_DOS:     snprintf(a, (size_t)an, "INT 21H is DOS - the kit has no DOS."); break;
        case VM_INTR:    snprintf(a, (size_t)an, "INT %02XH: the program has no handler for it.", k->what & 0xFF); break;
        case VM_BADOP:   snprintf(a, (size_t)an, "Byte %02XH is not an 8086 instruction.", k->what & 0xFF); break;
        case VM_NOT8086: snprintf(a, (size_t)an, "Instruction %02XH is not on the 8086 (80186+).", k->what & 0xFF); break;
        case VM_EMPTY:   snprintf(a, (size_t)an, "Ran past the end (use a JMP loop or INT 3)."); break;
        case VM_ROM:     snprintf(a, (size_t)an, "Jumped into the monitor ROM."); break;
        case VM_DIV0:    snprintf(a, (size_t)an, "Divide error: by 0, or the result is too big."); break;
        case VM_MON:     snprintf(a, (size_t)an, "MON key: the monitor stopped the program."); break;
        default:         snprintf(a, (size_t)an, "Stopped."); break;
        }
    }
    if (k->stop >= 0) {
        *word = "STOPPED"; *color = 0xD93025;
        if (p->line > 0) snprintf(b, (size_t)bn, "Line %d:  %s", p->line, p->line_text);
        else snprintf(b, (size_t)bn, "at %04X:%04X", k->stop_cs, k->stop_ip);
    } else if (p->paused) {
        *word = k->insns ? "PAUSED" : "READY"; *color = k->insns ? 0xE08A00 : 0x1E6FD9;
        a[0] = 0; *ink = C_TEXT;
        if (p->line > 0) { snprintf(a, (size_t)an, "Next: line %d", p->line); snprintf(b, (size_t)bn, "%s", p->line_text); }
        else snprintf(a, (size_t)an, "Next instruction at %04X:%04X", k->cs, k->ip);
    } else if (k->ended == VM_HLT) {
        *word = "HALT"; *color = 0xD93025;
        if (p->line > 0) snprintf(b, (size_t)bn, "Line %d:  %s", p->line, p->line_text);
    } else if (k->in_rom) {
        *word = "MONITOR"; *color = 0x1E6FD9;
        if (k->ended >= 0) {
            if (p->line > 0) snprintf(b, (size_t)bn, "It was at line %d:  %s", p->line, p->line_text);
            else snprintf(b, (size_t)bn, "It was at %04X:%04X", k->stop_cs, k->stop_ip);
        } else if (p->sw.pc_mode) {
            snprintf(a, (size_t)an, "PC mode: the monitor waits for the PC (serial cable).");
            snprintf(b, (size_t)bn, p->cable ? "F5 sends the program. Commands: the box at the bottom."
                     : "F6 runs the program. For F5 choose the port \"Virtual kit\".");
        } else {
            snprintf(a, (size_t)an, "KIT mode: type on the keypad.");
            snprintf(b, (size_t)bn, "AD address   DA data   + next   GO run   STP step");
        }
    } else {
        char sp[48];
        *word = "RUNNING"; *color = 0x1E9E4A;
        kitview_speed_text(p->speed, sp, sizeof sp);
        snprintf(a, (size_t)an, "%s   %.2f s of kit time", sp, p->seconds);
        if (k->busy_lost) snprintf(b, (size_t)bn, "%d LCD writes lost: LCD busy (check 02H, or wait).", k->busy_lost);
        else snprintf(b, (size_t)bn, "%lu instructions", (unsigned long)k->insns);
    }
}

static void pill(V *v, double x, double y, double w, const char *word, unsigned color)
{
    R(v, x, y, w, 22, 11, color, KV_NONE);
    T(v, x + w / 2, y + 4, word, 11, KV_BOLD | KV_CENTER, 0xFFFFFF);
}

/* ------------------------------------------------------------------ big displays */
static void status_strip(V *v, const KitPanel *p)
{
    char a[160], b[160];
    const char *word;
    unsigned color, ink;
    state_text(p, &word, &color, &ink, a, sizeof a, b, sizeof b);
    R(v, 8, 8, 564, 36, 8, C_CARD, C_CARDLINE);
    pill(v, 14, 15, 80, word, color);
    Tw(v, 104, b[0] ? 11 : 19, 464, a, 11, 0, ink);
    if (b[0]) Tw(v, 104, 26, 464, b, 10.5, p->paused ? KV_MONO : 0, C_SUB);
}

static void dot_matrix(V *v, const KitVmView *k)
{
    const double px = 26, r = 10, bx = 78, by = 104;      /* pitch, LED radius, board corner */
    char s[8];
    int x, y;
    card(v, 8, 52, 330, 300, "DOT MATRIX 8 x 8", "8255 #1:  red 18H   green 1AH   column 1CH");
    R(v, bx, by, 8 * px + 12, 8 * px + 12, 8, C_BOARD, C_CARDLINE);
    for (x = 0; x < 8; x++) {               /* column bits: bit 0 = left */
        snprintf(s, sizeof s, "%d", x);
        T(v, bx + 6 + px * x + px / 2, by - 14, s, 10, KV_CENTER, C_FAINT);
    }
    for (y = 0; y < 8; y++) {               /* row bits: bit 7 = top */
        snprintf(s, sizeof s, "%d", 7 - y);
        T(v, bx - 9, by + 6 + px * y + px / 2 - 6, s, 10, KV_CENTER, C_FAINT);
        for (x = 0; x < 8; x++) {
            int g = k->dm_green[y * 8 + x], rd = k->dm_red[y * 8 + x];
            double cx = bx + 6 + px * x + px / 2, cy = by + 6 + px * y + px / 2;
            if (g && rd) {                  /* both = yellow, as bright as the dimmer one */
                int b = g < rd ? g : rd;
                led(v, cx, cy, r, b, C_YELLOW, C_YELLOWLINE);
            } else if (rd) led(v, cx, cy, r, rd, C_RED, C_REDLINE);
            else led(v, cx, cy, r, g, C_GREEN, C_GREENLINE);
        }
    }
    T(v, 20, 326, "Rows: bit 7 = top row, 0 = LED on (18H red, 1AH green)", 10, 0, C_SUB);
    T(v, 20, 339, "Columns (1CH): bit 0 = left column, 1 = on", 10, 0, C_SUB);
}

static void hseg(V *v, double x1, double x2, double y, double t, unsigned c)
{
    double p[12] = { x1, y, x1 + t / 2, y - t / 2, x2 - t / 2, y - t / 2, x2, y, x2 - t / 2, y + t / 2, x1 + t / 2, y + t / 2 };
    P(v, p, 6, c);
}

static void vseg(V *v, double x, double y1, double y2, double t, unsigned c)
{
    double p[12] = { x, y1, x + t / 2, y1 + t / 2, x + t / 2, y2 - t / 2, x, y2, x - t / 2, y2 - t / 2, x - t / 2, y1 + t / 2 };
    P(v, p, 6, c);
}

static void seven_seg(V *v, const KitVmView *k)
{
    static const unsigned ledc[4] = { C_RED, C_GREEN, C_YELLOW, C_RED };
    static const unsigned ledl[4] = { C_REDLINE, C_GREENLINE, C_YELLOWLINE, C_REDLINE };
    static const char *const ledn[4] = { "red", "green", "yellow", "red" };
    const double gx = 419, gy = 182, W = 76, M = 66, B = 132, t = 13, g = 2.5;
    unsigned c[8];
    char buf[40];
    int i;
    card(v, 346, 52, 226, 300, "LEDs & 7-SEGMENT", "8255 #2:  PB 1BH = LEDs (1 = on)");
    for (i = 0; i < 4; i++) {
        double cx = 383 + i * 51;
        char nm[8];
        led(v, cx, 102, 11, k->led[i], ledc[i], ledl[i]);
        snprintf(nm, sizeof nm, "PB%d", i);
        T(v, cx, 116, nm, 9.5, KV_CENTER | KV_BOLD, C_SUB);
        T(v, cx, 128, ledn[i], 9, KV_CENTER, C_FAINT);
    }
    T(v, 358, 143, "PA 19H = segments (0 = on)", 10.5, 0, C_SUB);
    R(v, 384, 160, 150, 168, 8, C_BOARD, C_CARDLINE);
    for (i = 0; i < 8; i++) c[i] = mix(C_OFF, C_RED, k->seg[i]);
    hseg(v, gx + g, gx + W - g, gy, t, c[0]);              /* a */
    vseg(v, gx + W, gy + g, gy + M - g, t, c[1]);          /* b */
    vseg(v, gx + W, gy + M + g, gy + B - g, t, c[2]);      /* c */
    hseg(v, gx + g, gx + W - g, gy + B, t, c[3]);          /* d */
    vseg(v, gx, gy + M + g, gy + B - g, t, c[4]);          /* e */
    vseg(v, gx, gy + g, gy + M - g, t, c[5]);              /* f */
    hseg(v, gx + g, gx + W - g, gy + M, t, c[6]);          /* g */
    C(v, gx + W + 15, gy + B, 6.5, c[7], KV_NONE, 0);       /* dp */
    T(v, gx + W / 2, gy - 21, "a", 9.5, KV_CENTER, C_FAINT);
    T(v, gx + W + 14, gy + M / 2 - 6, "b", 9.5, KV_CENTER, C_FAINT);
    T(v, gx + W + 14, gy + M + (B - M) / 2 - 6, "c", 9.5, KV_CENTER, C_FAINT);
    T(v, gx + W / 2, gy + B + 8, "d", 9.5, KV_CENTER, C_FAINT);
    T(v, gx - 14, gy + M + (B - M) / 2 - 6, "e", 9.5, KV_CENTER, C_FAINT);
    T(v, gx - 14, gy + M / 2 - 6, "f", 9.5, KV_CENTER, C_FAINT);
    T(v, gx + W / 2, gy + M - 22, "g", 9.5, KV_CENTER, C_FAINT);
    snprintf(buf, sizeof buf, "19H = %02XH   bit 0 = a ... bit 7 = dp", k->p2[0]);
    T(v, 459, 334, buf, 10, KV_CENTER, C_SUB);
}

/* the LCD with its dots, as on the board */
static void lcd_image(V *v, double x, double y, double w, double h, const KitPanel *p)
{
    int W = (int)(w * v->s + 0.5), H = (int)(h * v->s + 0.5);
    unsigned *px;
    if (W < 16 || H < 8) return;
    px = (unsigned *)malloc((size_t)W * (size_t)H * sizeof *px);
    if (!px) return;
    board_lcd(px, W, H, &p->v, p->sw.vr1, p->sw.power);
    v->d->image(v->d->ctx, (int)(v->ox + x * v->s + 0.5), (int)(v->oy + y * v->s + 0.5), W, H, px);
    free(px);
}

static void lcd(V *v, const KitPanel *p)
{
    card(v, 8, 360, 564, 88, "LCD 16 x 2", NULL);
    T(v, 20, 386, "00H command", 10, 0, C_SUB);
    T(v, 20, 400, "04H data", 10, 0, C_SUB);
    T(v, 20, 414, "02H status", 10, 0, C_SUB);
    lcd_image(v, 136, 366, 428, 76, p);
}

static void registers(V *v, const KitVmView *k, double secs)
{
    static const char *const fl = "ODITSZAPC";
    static const unsigned fbit[9] = { 0x800, 0x400, 0x200, 0x100, 0x80, 0x40, 0x10, 0x04, 0x01 };
    const char *nm[13] = { "AX", "BX", "CX", "DX", "SI", "DI", "BP", "SP", "CS", "DS", "ES", "SS", "IP" };
    unsigned val[13];
    char buf[80];
    int i;
    val[0] = k->ax; val[1] = k->bx; val[2] = k->cx; val[3] = k->dx;
    val[4] = k->si; val[5] = k->di; val[6] = k->bp; val[7] = k->sp;
    val[8] = k->cs; val[9] = k->ds; val[10] = k->es; val[11] = k->ss; val[12] = k->ip;
    card(v, 8, 456, 330, 176, "REGISTERS", NULL);
    for (i = 0; i < 13; i++) {
        double x = 20 + (i % 4) * 78, y = 482 + (i / 4) * 21;
        T(v, x, y, nm[i], 12, KV_MONO, C_SUB);
        snprintf(buf, sizeof buf, "%04X", val[i]);
        T(v, x + 24, y, buf, 12, KV_MONO | KV_BOLD, C_TEXT);
    }
    T(v, 98, 545, "FLAGS", 10, KV_BOLD, C_SUB);
    for (i = 0; i < 9; i++) {
        int on = (k->flags & fbit[i]) != 0;
        char ch[2];
        double x = 140 + i * 21;
        ch[0] = fl[i];
        ch[1] = 0;
        R(v, x, 541, 19, 19, 4, on ? 0x1E6FD9 : 0xEDF0F3, on ? KV_NONE : 0xD6DBE1);
        T(v, x + 9.5, 544, ch, 11, KV_BOLD | KV_CENTER, on ? 0xFFFFFF : 0x9AA5B1);
    }
    snprintf(buf, sizeof buf, "kit time %.3f s   %lu instructions", secs, (unsigned long)k->insns);
    T(v, 20, 575, buf, 10, 0, C_SUB);
    T(v, 20, 595, "Flags: O overflow, D direction, I interrupt, T trap,", 9.5, 0, C_FAINT);
    T(v, 20, 609, "S sign, Z zero, A aux carry, P parity, C carry", 9.5, 0, C_FAINT);
}

static void ports(V *v, const KitVmView *k)
{
    static const char *const pn[4] = { "A ", "B ", "C ", "CR" };
    char buf[64], b[9];
    int chip, i;
    card(v, 346, 456, 226, 176, "8255 PORTS", NULL);
    for (chip = 0; chip < 2; chip++) {
        const unsigned char *lat = chip ? k->p2 : k->p1;
        unsigned cr = chip ? k->p2cr : k->p1cr;
        double y0 = chip ? 556 : 478;
        T(v, 358, y0, chip ? "#2  LEDs, 7-segment" : "#1  dot matrix", 10.5, KV_BOLD, C_TITLE);
        for (i = 0; i < 4; i++) {
            unsigned port = 0x18 + chip + i * 2, val = i < 3 ? lat[i] : cr;
            if (i == 3 && !cr) snprintf(buf, sizeof buf, "%02XH %s  --  not set up", port, pn[i]);
            else { bin8(val, b); snprintf(buf, sizeof buf, "%02XH %s  %02X  %s", port, pn[i], val, b); }
            T(v, 358, y0 + 16 + i * 14, buf, 10.5, KV_MONO, i == 3 && !cr ? 0xB3261E : C_TEXT);
        }
    }
}

/* ------------------------------------------------------------------ all */
void kitview_draw(const KitDraw *d, double w, double h, const KitPanel *p)
{
    V v;
    double sx = w / DW, sy = h / DH;
    v.d = d;
    v.s = sx < sy ? sx : sy;
    v.ox = (w - DW * v.s) / 2;
    v.oy = 0;
    d->rect(d->ctx, 0, 0, w, h, 0, C_BG, KV_NONE);
    status_strip(&v, p);
    dot_matrix(&v, &p->v);
    seven_seg(&v, &p->v);
    lcd(&v, p);
    registers(&v, &p->v, p->seconds);
    ports(&v, &p->v);
}

/* ------------------------------------------------------------------ information beside the board */
static void small_card(V *v, double x, double y, double w, double h, const char *title)
{
    R(v, x, y, w, h, 7, C_CARD, C_CARDLINE);
    if (title) T(v, x + 10, y + 6, title, 10.5, KV_BOLD, C_SUB);
}

static void i_state(V *v, double x, double y, double w, double h, const KitPanel *p)
{
    char a[160], b[160];
    const char *word;
    unsigned color, ink;
    state_text(p, &word, &color, &ink, a, sizeof a, b, sizeof b);
    small_card(v, x, y, w, h, NULL);
    pill(v, x + 8, y + (h - 22) / 2, 78, word, color);
    Tw(v, x + 96, b[0] ? y + h / 2 - 15 : y + h / 2 - 7.5, w - 100, a, 12, 0, ink);
    if (b[0]) Tw(v, x + 96, y + h / 2 + 1, w - 100, b, 11, p->paused || (p->line > 0 && (p->v.stop >= 0 || p->v.ended >= 0)) ? KV_MONO : 0, C_SUB);
}

/* registers and flags: 13 values in columns of 'cols' */
static void i_regs(V *v, double x, double y, double w, double h, const KitPanel *p)
{
    static const char *const nm[13] = { "AX", "BX", "CX", "DX", "SI", "DI", "BP", "SP", "CS", "DS", "ES", "SS", "IP" };
    static const char *const fl = "ODITSZAPC";
    static const unsigned fbit[9] = { 0x800, 0x400, 0x200, 0x100, 0x80, 0x40, 0x10, 0x04, 0x01 };
    const KitVmView *k = &p->v;
    unsigned val[13];
    double cw = (w - 16) / 4, fx, fw;
    char s[8];
    int i;
    val[0] = k->ax; val[1] = k->bx; val[2] = k->cx; val[3] = k->dx; val[4] = k->si; val[5] = k->di; val[6] = k->bp;
    val[7] = k->sp; val[8] = k->cs; val[9] = k->ds; val[10] = k->es; val[11] = k->ss; val[12] = k->ip;
    small_card(v, x, y, w, h, NULL);
    for (i = 0; i < 13; i++) {
        double cx = x + 10 + (i % 4) * cw, cy = y + 8 + (i / 4) * 20;
        T(v, cx, cy, nm[i], 12, KV_MONO, C_SUB);
        snprintf(s, sizeof s, "%04X", val[i]);
        T(v, cx + 20, cy, s, 12, KV_MONO | KV_BOLD, C_TEXT);
    }
    fx = x + 10 + cw; fw = (w - 20 - cw) / 9;
    for (i = 0; i < 9; i++) {
        int on = (k->flags & fbit[i]) != 0;
        s[0] = fl[i]; s[1] = 0;
        R(v, fx + i * fw, y + 67, fw - 2.5, 17, 4, on ? 0x1E6FD9 : 0xEDF0F3, on ? KV_NONE : 0xD6DBE1);
        T(v, fx + i * fw + (fw - 2.5) / 2, y + 69, s, 10.5, KV_BOLD | KV_CENTER, on ? 0xFFFFFF : 0x9AA5B1);
    }
}

/* stepping motor on P10, and what comes from or goes to the analog world */
static void i_motor(V *v, double x, double y, double w, double h, const KitPanel *p)
{
    const KitVmView *k = &p->v;
    double r = (h - 14) / 2, cx = x + 10 + r, cy = y + h / 2, a = k->motor * 3.14159265358979 / 180, tx = cx + r + 12, q[8];
    double nx = sin(a), ny = -cos(a), left;
    char s[80];
    int i;
    small_card(v, x, y, w, h, NULL);
    C(v, cx, cy, r, 0xE9EDF1, 0x98A3AF, 1.2);
    for (i = 0; i < 12; i++) {
        double t = i * 3.14159265358979 / 6;
        C(v, cx + sin(t) * (r - 4), cy - cos(t) * (r - 4), i % 3 ? 0.9 : 1.7, 0x7B8794, KV_NONE, 0);
    }
    C(v, cx, cy, r * 0.62, 0xC3CAD2, 0x7B8794, 1);
    q[0] = cx + nx * (r - 8); q[1] = cy + ny * (r - 8);
    q[2] = cx - ny * r * 0.16 + nx * r * 0.1; q[3] = cy + nx * r * 0.16 + ny * r * 0.1;
    q[4] = cx - nx * r * 0.25; q[5] = cy - ny * r * 0.25;
    q[6] = cx + ny * r * 0.16 + nx * r * 0.1; q[7] = cy - nx * r * 0.16 + ny * r * 0.1;
    P(v, q, 4, 0xD93025);
    C(v, cx, cy, r * 0.13, 0xF2F4F7, 0x5B6672, 1);
    left = x + w - tx - 6;
    snprintf(s, sizeof s, "Stepping motor  %.1f deg", k->motor);
    Tw(v, tx, y + 8, left, s, 11, KV_BOLD, C_TITLE);
    snprintf(s, sizeof s, "D/A  %.2f V%s", k->dac_v, p->sw.p8 == 1 ? "  (level meter)" : p->sw.p8 == 2 ? "  (to DIP2-1)" : "");
    Tw(v, tx, y + 27, left, s, 11, 0, C_TEXT);
    if (p->sw.p6_adc) snprintf(s, sizeof s, "A/D  %.2f V  = %02XH", k->adc_v, k->adc_code);
    else snprintf(s, sizeof s, "A/D  %.2f V  (P6: matrix)", k->adc_v);
    Tw(v, tx, y + 45, left, s, 11, 0, C_TEXT);
    snprintf(s, sizeof s, "TH1  %.1f C", p->sw.temp);
    Tw(v, tx, y + 63, left, s, 11, 0, C_TEXT);
}

static void i_lcd(V *v, double x, double y, double w, double h, const KitPanel *p)
{
    small_card(v, x, y, w, h, NULL);
    lcd_image(v, x + 7, y + 7, w - 14, h - 14, p);
}

static void i_ports(V *v, double x, double y, double w, double h, const KitPanel *p)
{
    static const char *const nm[3] = { "8255 #1 18H", "8255 #2 19H", "8255 #3 21H" };
    static const char *const hd[4] = { "A", "B", "C", "control" };
    const KitVmView *k = &p->v;
    double c0 = 88, cw = (w - c0 - 62) / 3;
    char s[24], b[9];
    int i, j;
    small_card(v, x, y, w, h, NULL);
    for (j = 0; j < 4; j++) T(v, x + c0 + j * cw, y + 6, hd[j], 10.5, KV_BOLD, C_SUB);
    for (i = 0; i < 3; i++) {
        const unsigned char *lat = i == 0 ? k->p1 : i == 1 ? k->p2 : k->p3;
        unsigned cr = i == 0 ? k->p1cr : i == 1 ? k->p2cr : k->p3cr;
        double cy = y + 26 + i * 20;
        T(v, x + 10, cy, nm[i], 10.5, 0, C_TITLE);
        for (j = 0; j < 3; j++) {
            bin8(lat[j], b);
            if (cw > 78) snprintf(s, sizeof s, "%02X %s", lat[j], b);
            else snprintf(s, sizeof s, "%02X", lat[j]);
            T(v, x + c0 + j * cw, cy, s, 10.5, KV_MONO, cr ? C_TEXT : C_FAINT);
        }
        if (cr) { snprintf(s, sizeof s, "%02X", cr); T(v, x + c0 + 3 * cw, cy, s, 10.5, KV_MONO | KV_BOLD, C_TEXT); }
        else T(v, x + c0 + 3 * cw, cy, "not set", 10.5, 0, C_FAINT);
    }
}

static void i_keys(V *v, double x, double y, double w, double h, const KitPanel *p)
{
    small_card(v, x, y, w, h, p->keyboard ? "Your keyboard types on the kit now:" : "Click the board, then your keyboard types on the kit:");
    T(v, x + 10, y + 24, "0-9  A-F  +  -  :", 11, KV_BOLD, C_TEXT);
    T(v, x + 128, y + 24, "Enter = +    Backspace = -    M = MON", 11, 0, C_TEXT);
    T(v, x + 10, y + 41, "Q = AD    W = DA    G = GO    S = STP    R = REG", 11, 0, C_TEXT);
}

/* one line about the part under the mouse, "" = none */
static const char *hint_text(const KitPanel *p, char *s, int n)
{
    if (p->hot < 0) return "";
    if (p->hot == BP_TH1) snprintf(s, (size_t)n, "TH1 (thermistor): %.1f C.  Drag, or turn the mouse wheel.", p->sw.temp);
    else if (p->hot == BP_VR2) snprintf(s, (size_t)n, "VR2: %.2f V for the A/D converter (DIP2-4).  Drag, or turn the mouse wheel.", p->sw.vr2 * 5);
    else if (p->hot == BP_SERIAL) snprintf(s, (size_t)n, "RS-232C cable: click to %s (port \"Virtual kit\").", p->cable ? "pull it out" : "plug it in");
    else return board_hint(p->hot);
    return s;
}

static void i_hint(V *v, double x, double y, double w, double h, const KitPanel *p)
{
    char s[160];
    const char *t = hint_text(p, s, sizeof s);
    if (!*t) {
        T(v, x + 10, y + h / 2 - 7, "Move the mouse over a key, switch, jumper or knob: here you see what it does.", 11, 0, C_SUB);
        return;
    }
    R(v, x, y, w, h, 7, 0xFFF8DC, 0xE6D48A);
    T(v, x + 10, y + h / 2 - 7, t, 11, 0, C_TEXT);
}

/* the same in two lines */
static void i_hint2(V *v, double x, double y, double w, const KitPanel *p)
{
    char s[160], a[120];
    const char *t = hint_text(p, s, sizeof s);
    if (!*t) {
        T(v, x + 10, y + 5, "Move the mouse over a key, switch, jumper or knob:", 11, 0, C_SUB);
        T(v, x + 10, y + 21, "here you see what it does.", 11, 0, C_SUB);
        return;
    }
    R(v, x, y, w, 42, 7, 0xFFF8DC, 0xE6D48A);
    if (strlen(t) > 64) {
        int n = 64;
        while (n > 20 && t[n] != ' ') n--;
        snprintf(a, sizeof a, "%.*s", n, t);
        T(v, x + 10, y + 5, a, 11, 0, C_TEXT);
        T(v, x + 10, y + 21, t + n + 1, 11, 0, C_TEXT);
    } else T(v, x + 10, y + 13, t, 11, 0, C_TEXT);
}

/* heights in design units */
#define H_STATE 42
#define H_HINT  26
#define H_REGS  92
#define H_LCD   92
#define H_KEYS  62
#define GAP     6

double kitview_low(double z, int with_registers)
{
    return ceil((GAP + H_STATE + GAP + (with_registers ? H_REGS + GAP : 0) + H_HINT + GAP) * z);
}

void kitview_info(const KitDraw *d, double x, double y, double w, double h, double z, int tall, const KitPanel *p)
{
    V v;
    v.d = d;
    d->rect(d->ctx, x, y, w, h, 0, C_BG, KV_NONE);
    if (tall) {                                  /* one column beside the board */
        double W = 420, H = GAP + H_STATE + GAP + H_LCD + GAP + H_REGS + GAP + H_REGS + GAP + H_LCD + GAP + H_KEYS + GAP + 44 + GAP;
        double zw = w / W, zh = h / H, cy = GAP, left;
        if (z > zw) z = zw;
        if (z > zh) z = zh;
        v.s = z; v.oy = y;
        left = (w - W * z) / 2;
        v.ox = x + (left > 20 * z ? 20 * z : left);
        i_state(&v, GAP, cy, W - 2 * GAP, H_STATE, p); cy += H_STATE + GAP;
        i_lcd(&v, GAP, cy, W - 2 * GAP, H_LCD, p); cy += H_LCD + GAP;
        i_regs(&v, GAP, cy, W - 2 * GAP, H_REGS, p); cy += H_REGS + GAP;
        i_ports(&v, GAP, cy, W - 2 * GAP, H_LCD, p); cy += H_LCD + GAP;
        i_motor(&v, GAP, cy, W - 2 * GAP, H_REGS, p); cy += H_REGS + GAP;
        i_keys(&v, GAP, cy, W - 2 * GAP, H_KEYS, p); cy += H_KEYS + GAP;
        i_hint2(&v, GAP, cy, W - 2 * GAP, p);
    } else {                                     /* rows below the board: as many as fit */
        double W, cy = GAP, lw, left;
        v.s = z; v.ox = x; v.oy = y;
        W = w / z;
        left = h / z - (GAP + H_STATE + GAP + H_HINT + GAP);
        i_state(&v, GAP, cy, W - 2 * GAP, H_STATE, p); cy += H_STATE + GAP;
        lw = (W - 3 * GAP) * 0.54;
        if (left >= H_REGS + GAP - 0.5) {
            i_regs(&v, GAP, cy, lw, H_REGS, p);
            i_motor(&v, 2 * GAP + lw, cy, W - 3 * GAP - lw, H_REGS, p);
            cy += H_REGS + GAP; left -= H_REGS + GAP;
        }
        if (left >= H_LCD + GAP - 0.5) {
            i_lcd(&v, GAP, cy, lw, H_LCD, p);
            i_ports(&v, 2 * GAP + lw, cy, W - 3 * GAP - lw, H_LCD, p);
            cy += H_LCD + GAP; left -= H_LCD + GAP;
        }
        if (left >= H_KEYS + GAP - 0.5) { i_keys(&v, GAP, cy, W - 2 * GAP, H_KEYS, p); cy += H_KEYS + GAP; }
        i_hint(&v, GAP, cy, W - 2 * GAP, H_HINT, p);
    }
}
