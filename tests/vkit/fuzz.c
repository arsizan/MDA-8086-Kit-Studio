/* fuzz SEED ROUNDS: random programs, and random hands on the virtual kit (mouse, keys, switches, serial
 * bytes, window sizes). Nothing may crash or read outside its memory:
 *   cd src; gcc -g -O1 -fsanitize=address,undefined -I. -o /tmp/fuzz ../tests/vkit/fuzz.c kitpanel.c kitcpu.c \
 *       kitvm.c kitrom.c kitgfx.c kitboard.c kitview.c kitvport.c kitcheck.c -lm; /tmp/fuzz 1 300 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kitpanel.h"
#include "kitcheck.h"
#include "kitvport.h"

static unsigned long long rs;
static unsigned rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (unsigned)(rs >> 11); }
static unsigned R(unsigned n) { return rnd() % n; }

/* a program of pieces that do something on the kit, mixed with random bytes */
static int make(unsigned char *b, int cap)
{
    static const unsigned char port[] = {0,2,4,6,1,3,5,7,8,9,0xA,0xB,0xD,0xF,0x10,0x12,0x11,0x13,0x18,0x1A,0x1C,0x1E,0x19,0x1B,0x1D,0x1F,0x21,0x23,0x25,0x27,0x30,0xFF};
    int n = 0, len = 20 + R(400);
    if (len > cap - 8) len = cap - 8;
    while (n < len) {
        switch (R(14)) {
        case 0: case 1: case 2: b[n++] = 0xB0; b[n++] = (unsigned char)rnd(); b[n++] = 0xE6; b[n++] = port[R(32)]; break;   /* MOV AL,x OUT p,AL */
        case 3: b[n++] = 0xE4; b[n++] = port[R(32)]; break;                              /* IN AL,p */
        case 4: b[n++] = 0xE7 - 2 * R(2); b[n++] = port[R(32)]; break;                   /* IN/OUT AX */
        case 5: b[n++] = 0xCD; b[n++] = (unsigned char)(R(3) ? R(20) : rnd()); break;    /* INT */
        case 6: b[n++] = 0xB9; b[n++] = (unsigned char)rnd(); b[n++] = (unsigned char)R(3); b[n++] = 0xE2; b[n++] = 0xFE; break;   /* delay */
        case 7: b[n++] = R(4) ? 0xFB : 0xFA; break;
        case 8: b[n++] = 0xB8 + R(8); b[n++] = (unsigned char)rnd(); b[n++] = (unsigned char)rnd(); break;
        case 9: b[n++] = 0x70 + R(16); b[n++] = (unsigned char)rnd(); break;
        case 10: b[n++] = R(6) ? 0x90 : 0xF4; break;
        case 11: b[n++] = 0xEB; b[n++] = (unsigned char)(0x80 + R(0x7E)); break;
        case 12: { static const unsigned char one[] = {0xEC,0xED,0xEE,0xEF,0xCC,0xCF,0xC3,0xCB,0x9D,0x9C,0xA4,0xAA,0xF3,0xF2,0xD7,0xF6,0xF7}; b[n++] = one[R(17)]; break; }
        default: b[n++] = (unsigned char)rnd();
        }
    }
    return n;
}

/* the window's drawing functions: only look at what they get */
static double sum;
static void want(int ok, const char *what) { if (!ok) { printf("bad %s\n", what); abort(); } }
static int ok(double a) { return a > -1e6 && a < 1e6; }
static void d_rect(void *c, double x, double y, double w, double h, double r, unsigned f, unsigned l)
{ (void)c; (void)f; (void)l; want(ok(x) && ok(y) && ok(w) && ok(h) && ok(r), "rect"); }
static void d_circle(void *c, double x, double y, double r, unsigned f, unsigned l, double w)
{ (void)c; (void)f; (void)l; want(ok(x) && ok(y) && ok(r) && ok(w), "circle"); }
static void d_poly(void *c, const double *xy, int n, unsigned f)
{ int i; (void)c; (void)f; want(n > 2 && n <= 8, "poly"); for (i = 0; i < 2 * n; i++) want(ok(xy[i]), "corner"); }
static void d_text(void *c, double x, double y, const char *s, double size, int flags, unsigned f)
{ (void)c; (void)flags; (void)f; want(ok(x) && ok(y) && size > 0 && size < 1000, "text"); for (; *s; s++) want((unsigned char)*s >= 32, "letter"); }
static void d_image(void *c, int x, int y, int w, int h, const unsigned *px)
{ (void)c; want(ok(x) && ok(y) && w > 0 && h > 0, "image"); sum += px[0] + px[(size_t)w * h - 1]; }

int main(int argc, char **argv)
{
    KitDraw draw = { NULL, d_rect, d_circle, d_poly, d_text, d_image };
    unsigned long seed = argc > 1 ? strtoul(argv[1], 0, 10) : 1; int rounds = argc > 2 ? atoi(argv[2]) : 100, i, k;
    KitSimCtl s; static short pcm[65536];
    rs = seed * 0x9E3779B97F4A7C15ULL + 88172645463325252ULL; for (i = 0; i < 20; i++) rnd();
    memset(&s, 0, sizeof s);
    kitsim_open(&s);
    for (i = 0; i < rounds; i++) {
        KitUiProgram p; KitRect rc[9], at, *q; const unsigned *px; int info, n;
        memset(&p, 0, sizeof p);
        p.code = (unsigned char *)malloc(4096); p.len = make(p.code, 4096);
        if (R(2)) { int j; p.lines = (int *)malloc(p.len * sizeof(int)); for (j = 0; j < p.len; j++) p.lines[j] = R(5) ? 0 : (int)R(200); }
        if (R(8) == 0) { char *t = kit_device_text(p.code, p.len, 0x1000, 0.5); free(t); }
        if (R(30) == 0) { p.len = 0; }
        kitsim_load(&s, &p, "x");
        if (R(4) == 0) vm_guard(s.vm, 0);
        for (k = 0; k < 40; k++) {
            switch (R(20)) {
            case 0: kitsim_run(&s); break;
            case 1: kitsim_step(&s); break;
            case 2: kitsim_pause(&s); break;
            case 3: if (R(3) == 0) kitsim_reset(&s); break;
            case 4: kitsim_go_on(&s); break;
            case 5: kitsim_size(&s, (int)R(3) ? 200 + R(900) : R(60), R(3) ? 200 + R(700) : R(60), 0.8 + R(5) * 0.3); break;
            case 6: case 7: case 8: kitsim_mouse_down(&s, (int)R(1000) - 20, (int)R(900) - 20); break;
            case 9: case 10: kitsim_mouse_up(&s); break;
            case 11: kitsim_mouse_move(&s, (int)R(1100) - 40, (int)R(900) - 40); break;
            case 12: kitsim_wheel(&s, R(1000), R(900), R(2) ? 1 : -1); break;
            case 13: case 14: { static const char ks[] = "0123456789ABCDEF+-:QWGSRM\r\b?z"; kitsim_keyboard(&s, R(5) != 0); kitsim_key(&s, ks[R(sizeof ks - 1)], R(2)); break; }
            case 15: s.big = R(4) == 0; kitsim_size(&s, 200 + R(900), 200 + R(700), 1.0); break;
            case 16: { unsigned char b[64]; int j; for (j = 0; j < 64; j++) b[j] = (unsigned char)(R(2) ? 32 + R(90) : rnd()); vm_serial_write(s.vm, b, R(64)); break; }
            case 17: { unsigned char b[100]; vm_serial_read(s.vm, b, 100); break; }
            case 18: { KitSwitches *w = vm_switches(s.vm); w->p2[R(3)] ^= 1; w->p6_adc ^= R(2); w->p8 = R(3); w->dip2[R(4)] ^= 1; w->temp = R(120); w->h1 = R(6); if (R(10) == 0) w->power ^= 1; vm_switched(s.vm); break; }
            default: vm_audio(s.vm, pcm, R(65536));
            }
            kitsim_tick(&s, R(4) ? 0.03 : R(1000) / 2000.0);
            n = kitsim_draw(&s, rc, 1 + R(8), &info);
            px = kitsim_board(&s, &at);
            for (q = rc; q < rc + n; q++) {                     /* the window copies these parts of the picture */
                want(q->x >= 0 && q->y >= 0 && q->w >= 0 && q->h >= 0 && q->x + q->w <= s.w && q->y + q->h <= s.h, "part");
                if (info && q == rc + n - 1) break;             /* the last one is the information */
                want(px && q->x >= at.x && q->y >= at.y && q->x + q->w <= at.x + at.w && q->y + q->h <= at.y + at.h, "part of the board");
                if (q->w && q->h) sum += px[(size_t)(q->y - at.y + q->h - 1) * (size_t)at.w + (q->x - at.x + q->w - 1)];
            }
            if (R(4) == 0) kitsim_info(&s, &draw);
        }
        if (s.panel.paused && R(2)) kitsim_go_on(&s);
    }
    kitsim_close(&s);
    printf("seed %lu: %d programs ok\n", seed, rounds);
    return 0;
}
