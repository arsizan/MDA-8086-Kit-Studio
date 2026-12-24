/* kitvm.c - the MDA-8086 kit as a machine (see kitvm.h).
 *
 * I/O decoding, as on the board (the PLD looks at A3-A7 only; even ports are on D0-D7, odd ones
 * on D8-D15):
 *   00-07H even  LCD            RS = A2, R/W = A1 (00H command, 02H status, 04H data)
 *   00-07H odd   keypad         read: bits 0-4 code, bit 6 SELECT MODE, bit 7 = 0 key pressed;
 *                               write: clears bit 7
 *   08-0FH even  8251           08H data, 0AH control/status; clock = 8253 OUT0
 *   08-0FH odd   8253           09H, 0BH, 0DH counters, 0FH control; clock 2.4576 MHz
 *   10-17H even  8259           10H, 12H
 *   10-17H odd   speaker        bit 0 (also lights LED2)
 *   18-1FH even  8255 "CS1"     dot matrix, or the A/D converter (jumper P6)
 *   18-1FH odd   8255 "CS2"     7-segment, LEDs + stepping motor, D/A converter
 *   20-2FH odd   8255 "CS3"     free ports on the connector CON3
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kitcpu.h"
#include "kitvm.h"
#include "kitrom.h"
#include "kitlcdfont.h"

#define MS(x)        ((unsigned long long)((x) * (VM_CLOCK / 1000.0)))
#define NEVER        (~0ULL)
#define LCD_FAST     182          /* 37 us */
#define LCD_SLOW     7471         /* 1.52 ms */
#define ADC_TIME     560          /* 114 us: 73 clocks of 640 kHz */
#define PC_BIT       512          /* the PC's side of the cable: 9600 baud */
#define RING         8192

typedef struct { int set, in_a, in_b, in_cl, in_cu; unsigned char latch[3], cr; } Ppi;

typedef struct {
    int set, mode, bcd, rw, out, gate;
    int half;                     /* first byte of a two-byte count written */
    unsigned lo;
    long n, ce;                   /* count 1..65536 (10000), counting element */
    int ok, load, run, trig, strobe;
    int latched, second;          /* reading: latched value, high byte comes next */
    unsigned latch;
} Ctr;

typedef struct {
    int init;                     /* 0 = never set up, 1 = ready, 2.. = waiting for ICW2, 3, 4 */
    unsigned char icw1, icw2, icw4, imr, isr, edge, level;
    int low;                      /* level with the lowest priority */
    int smm, rot_aeoi, poll, read_isr;
} Pic;

struct KitVm {
    Cpu86 c;
    unsigned char ram[0x10000], rom[0x10000], written[0x10000];
    KitSwitches sw;
    double carry;
    double rate_now;              /* speed of the code that is running now */
    int guard, frozen, stop, ended, what, powered;
    unsigned short stop_cs, stop_ip;
    int last_op;
    unsigned long long next_ev;

    /* keypad and buttons */
    unsigned long keys;           /* bit n = key n held */
    int key_flag;                 /* bit 7 of the port is 0 */
    unsigned long long shot_end;  /* end of the 7 ms one-shot, NEVER = not running */
    unsigned long long drop_at;   /* the key is let go at this time (NEVER = still held) */
    int drop_key, drop_wait;
    int reset_held;

    /* LCD */
    unsigned char dd[80], cg[64];
    int ac, in_cg, id, s_shift, d_on, c_on, b_on, two, wide, nib, nib_hi, shift, rd_nib;
    unsigned long long lcd_busy;
    int lcd_lost;

    Ppi p1, p2, p3;
    Ctr t[3];
    unsigned long long pit_at;    /* PCLK count up to which the counters are done */
    Pic pic;

    /* 8251 */
    int u_state;                  /* 0 mode, 1/2 sync characters, 3 command */
    unsigned char u_mode, u_cmd, u_txbuf, u_txsh, u_rxbuf, u_rxsh, u_err;
    int u_txfull, u_txbusy, u_rxrdy, u_rxbusy;
    unsigned long long u_txend, u_rxend;
    unsigned char to_pc[RING], from_pc[RING];
    int to_n, from_r, from_n;

    unsigned long used_out[2], used_in[2];       /* by the program in the RAM */
    int spk;
    unsigned char adc;
    double adc_in;
    unsigned long long adc_done;

    double m_pos, m_target;       /* stepping motor, half steps */
    unsigned long long m_at;
    int m_used;

    /* light since the last view */
    unsigned long long lt_at, lt_start;
    unsigned long long lt_g[64], lt_r[64], lt_seg[8], lt_led[4], lt_lev[10], lt_spk;
    int stepped;
    unsigned char b_g[64], b_r[64], b_seg[8], b_led[4], b_lev[10], b_spk, b_st[12];

    /* sound */
    double au_t, au_high;         /* start of the current sample (cycles), time high in it */
    unsigned long long au_at;
    double au_dc;
    short pcm[RING];
    int pcm_r, pcm_n;
};

static void irq_update(KitVm *v);
static void pit_sync(KitVm *v);
static void uart_sync(KitVm *v);

/* ------------------------------------------------------------------ light */
static void ports_dm(const KitVm *v, unsigned *red, unsigned *green, unsigned *col)
{
    const Ppi *p = &v->p1;
    *red = p->in_a ? 0xFF : p->latch[0];
    *green = p->in_b ? 0xFF : p->latch[1];
    *col = (p->in_cl ? 0 : (p->latch[2] & 0x0F)) | (p->in_cu ? 0 : (p->latch[2] & 0xF0));
}

static double dac_volts(const KitVm *v)
{
    const Ppi *p = &v->p2;        /* until port C is an output there is nothing to convert: in the lab the
                                     level meter stays dark after RESET */
    unsigned d = (p->in_cl ? 0 : (p->latch[2] & 0x0F)) | (p->in_cu ? 0 : (p->latch[2] & 0xF0));
    return 5.0 * d / 256.0;
}

/* LM3915, bar mode, full scale 1.49 V (R52 10k, R53 1.2k): each LED is 3 dB */
static int level_bars(const KitVm *v)
{
    static const double at[10] = { 0.0447, 0.0631, 0.0891, 0.1259, 0.1778, 0.2512, 0.3548, 0.5012, 0.7079, 1.0 };
    double x = v->sw.p8 == 1 ? dac_volts(v) / 1.49 : 0;
    int n = 0;
    while (n < 10 && x >= at[n]) n++;
    return n;
}

static void light(KitVm *v)
{
    unsigned long long dt = v->c.cyc - v->lt_at;
    unsigned red, green, col, seg, leds;
    int x, y, n;
    if (!dt) return;
    v->lt_at = v->c.cyc;
    ports_dm(v, &red, &green, &col);
    if (col && (red != 0xFF || green != 0xFF))
        for (x = 0; x < 8; x++) {
            if (!((col >> x) & 1)) continue;
            for (y = 0; y < 8; y++) {
                if (!((green >> (7 - y)) & 1)) v->lt_g[y * 8 + x] += dt;
                if (!((red >> (7 - y)) & 1)) v->lt_r[y * 8 + x] += dt;
            }
        }
    seg = v->p2.in_a ? 0xFF : v->p2.latch[0];
    for (x = 0; x < 8; x++) if (!((seg >> x) & 1)) v->lt_seg[x] += dt;
    leds = v->p2.in_b ? 0 : v->p2.latch[1];
    for (x = 0; x < 4; x++) if ((leds >> x) & 1) v->lt_led[x] += dt;
    n = level_bars(v);
    for (x = 0; x < n; x++) v->lt_lev[x] += dt;
    if (v->spk) v->lt_spk += dt;
}

/* ------------------------------------------------------------------ sound */
static void sound(KitVm *v)
{
    const double per = VM_CLOCK / VM_AUDIO_RATE;
    double now = (double)v->c.cyc, t = (double)v->au_at;
    v->au_at = v->c.cyc;
    while (v->au_t + per <= now) {
        double end = v->au_t + per, x;
        int s;
        if (v->spk) v->au_high += end - t;
        x = (v->sw.speaker ? v->au_high / per : 0) - v->au_dc;
        v->au_dc += x * 0.004;                 /* the speaker hears changes only */
        s = (int)(x * 14000);
        if (s > 32000) s = 32000;
        if (s < -32000) s = -32000;
        if (v->pcm_n < RING) v->pcm[(v->pcm_r + v->pcm_n++) % RING] = (short)s;
        else { v->pcm[v->pcm_r] = (short)s; v->pcm_r = (v->pcm_r + 1) % RING; }
        v->au_t = t = end;
        v->au_high = 0;
    }
    if (v->spk) v->au_high += now - t;
}

int vm_audio(KitVm *v, short *pcm, int cap)
{
    int n = 0;
    sound(v);
    while (n < cap && v->pcm_n) {
        pcm[n++] = v->pcm[v->pcm_r];
        v->pcm_r = (v->pcm_r + 1) % RING;
        v->pcm_n--;
    }
    return n;
}

/* ------------------------------------------------------------------ stepping motor */
static void motor_move(KitVm *v)
{
    double left = v->m_target - v->m_pos;
    double can = (double)(v->c.cyc - v->m_at) / MS(0.55);       /* half steps it can do in this time */
    v->m_at = v->c.cyc;
    if (left > can) v->m_pos += can;
    else if (left < -can) v->m_pos -= can;
    else v->m_pos = v->m_target;
}

static void motor_coils(KitVm *v)
{
    /* PB4-PB7 go through inverters: 0 = current in the coil */
    static const signed char where[16] = { -1, 0, 2, 1, 4, -1, 3, 2, 6, 7, -1, 0, 5, 6, 4, -1 };
    unsigned on = v->p2.in_b ? 0 : (~(unsigned)v->p2.latch[1] >> 4) & 15;
    double d;
    motor_move(v);
    if (where[on] < 0) return;
    d = where[on] - v->m_pos;
    d -= 8.0 * (long)(d / 8.0);
    if (d > 4) d -= 8;
    if (d <= -4) d += 8;
    if (d > 3.9 || d < -3.9) return;             /* exactly opposite: it cannot decide */
    v->m_target = v->m_pos + d;
    if (d > 0.01 || d < -0.01) v->m_used = 1;
}

/* ------------------------------------------------------------------ LCD (HD44780) */
static void lcd_power_on(KitVm *v)
{
    memset(v->dd, ' ', sizeof v->dd);
    memset(v->cg, 0, sizeof v->cg);
    v->ac = v->in_cg = v->s_shift = v->d_on = v->c_on = v->b_on = v->two = v->shift = 0;
    v->id = v->wide = 1;
    v->nib = v->rd_nib = 0;
    v->lcd_busy = v->c.cyc + MS(10);
}

/* data memory address 00-27H / 40-67H (two lines) or 00-4FH (one line) <-> index 0..79 */
static int dd_index(const KitVm *v, int a)
{
    if (!v->two) return a % 80;
    a &= 0x7F;
    return a >= 0x40 ? 40 + (a - 0x40) % 40 : a % 40;
}

static void lcd_move(KitVm *v, int up)
{
    if (v->in_cg) { v->ac = (v->ac + (up ? 1 : 63)) & 63; return; }
    if (!v->two) { v->ac = (v->ac + (up ? 1 : 79)) % 80; return; }
    if (up) v->ac = v->ac == 0x27 ? 0x40 : v->ac == 0x67 ? 0 : (v->ac + 1) & 0x7F;
    else v->ac = v->ac == 0x40 ? 0x27 : v->ac == 0 ? 0x67 : (v->ac - 1) & 0x7F;
}

static void lcd_byte(KitVm *v, int rs, unsigned b)
{
    int slow = 0;
    if (rs) {
        if (v->in_cg) v->cg[v->ac & 63] = (unsigned char)(b & 0x1F);
        else v->dd[dd_index(v, v->ac)] = (unsigned char)b;
        lcd_move(v, v->id);
        if (v->s_shift && !v->in_cg) v->shift = (v->shift + (v->id ? 1 : 39)) % 40;
    } else if (b & 0x80) { v->ac = (int)(b & 0x7F); v->in_cg = 0; }
    else if (b & 0x40) { v->ac = (int)(b & 0x3F); v->in_cg = 1; }
    else if (b & 0x20) { v->wide = (b >> 4) & 1; v->two = (b >> 3) & 1; v->nib = v->rd_nib = 0; }
    else if (b & 0x10) {
        if (b & 0x08) v->shift = (v->shift + ((b & 0x04) ? 39 : 1)) % 40;
        else lcd_move(v, (b >> 2) & 1);
    } else if (b & 0x08) { v->d_on = (b >> 2) & 1; v->c_on = (b >> 1) & 1; v->b_on = b & 1; }
    else if (b & 0x04) { v->id = (b >> 1) & 1; v->s_shift = b & 1; }
    else if (b & 0x02) { v->ac = v->in_cg = v->shift = 0; slow = 1; }
    else if (b & 0x01) {
        memset(v->dd, ' ', sizeof v->dd);
        v->ac = v->in_cg = v->shift = 0;
        v->id = 1;
        slow = 1;
    }
    v->lcd_busy = v->c.cyc + (slow ? LCD_SLOW : LCD_FAST);
}

static void lcd_write(KitVm *v, int rs, unsigned b)
{
    if (v->c.cyc < v->lcd_busy) { v->lcd_lost++; return; }      /* still busy: the write is lost */
    if (v->wide) { lcd_byte(v, rs, b); return; }
    if (!v->nib) { v->nib_hi = (int)(b & 0xF0); v->nib = 1; return; }    /* 4-bit mode: upper half first */
    v->nib = 0;
    lcd_byte(v, rs, (unsigned)v->nib_hi | (b >> 4));
}

static unsigned lcd_read(KitVm *v, int rs)
{
    unsigned b;
    if (!rs) b = (v->c.cyc < v->lcd_busy ? 0x80u : 0) | (unsigned)(v->ac & 0x7F);
    else b = v->in_cg ? v->cg[v->ac & 63] : v->dd[dd_index(v, v->ac)];
    if (!v->wide) {
        v->rd_nib = !v->rd_nib;
        if (v->rd_nib) return b | 0x0F;
        b = (b << 4) | 0x0F;
    }
    if (rs) { lcd_move(v, v->id); v->lcd_busy = v->c.cyc + LCD_FAST; }
    return b & 0xFF;
}

/* ------------------------------------------------------------------ keypad */
static unsigned key_code(const KitVm *v)
{
    unsigned row = 0, col = 0;
    int k;
    for (k = 0; k < 0x18; k++)
        if ((v->keys >> k) & 1) {
            if ((unsigned)(k & 7) > row) row = (unsigned)(k & 7);        /* CD4532: the highest input wins */
            col |= (unsigned)(k & 0x18);
        }
    return row | col;
}

static void key_events(KitVm *v)
{
    if (v->c.cyc >= v->shot_end) {
        v->shot_end = NEVER;
        v->key_flag = (v->keys & 0xFFFFFF) != 0;                /* 74LS74 takes "a key is down" */
    }
    if (v->c.cyc >= v->drop_at && v->shot_end == NEVER) {
        v->keys &= ~(1UL << v->drop_key);
        v->drop_at = NEVER;
    }
}

static unsigned key_read(KitVm *v)
{
    key_events(v);
    return key_code(v) | (v->sw.pc_mode ? 0x40 : 0) | (v->key_flag ? 0 : 0x80);
}

static void key_write(KitVm *v)
{
    key_events(v);
    v->key_flag = 0;
    if (v->drop_wait) { v->drop_wait = 0; v->keys &= ~(1UL << v->drop_key); }
}

/* ------------------------------------------------------------------ 8255 */
static void ppi_reset(Ppi *p)
{
    memset(p, 0, sizeof *p);
    p->in_a = p->in_b = p->in_cl = p->in_cu = 1;
}

static void ppi_write(Ppi *p, int a, unsigned b)
{
    if (a < 3) { if (p->set) p->latch[a] = (unsigned char)b; return; }
    if (b & 0x80) {                              /* mode word: also clears the outputs */
        p->set = 1;
        p->cr = (unsigned char)b;
        p->in_a = (b >> 4) & 1;
        p->in_cu = (b >> 3) & 1;
        p->in_b = (b >> 1) & 1;
        p->in_cl = b & 1;
        p->latch[0] = p->latch[1] = p->latch[2] = 0;
    } else {                                     /* one bit of port C */
        unsigned char m = (unsigned char)(1 << ((b >> 1) & 7));
        if (!p->set) return;
        if (b & 1) p->latch[2] |= m; else p->latch[2] &= (unsigned char)~m;
    }
}

static unsigned ppi_read(const Ppi *p, int a)
{
    if (a == 3) return 0xFF;
    if (a == 0) return p->in_a ? 0xFF : p->latch[0];
    if (a == 1) return p->in_b ? 0xFF : p->latch[1];
    return (p->in_cl ? 0x0F : (p->latch[2] & 0x0F)) | (p->in_cu ? 0xF0 : (p->latch[2] & 0xF0));
}

/* ------------------------------------------------------------------ A/D converter */
static double adc_volts(const KitVm *v)
{
    /* every closed DIP2 switch connects its source; several at once share by their resistance */
    double g = 0, i = 0, r, x;
    if (v->sw.dip2[0] && v->sw.p8 == 2) { g += 1 / 50.0; i += dac_volts(v) / 50.0; }
    if (v->sw.dip2[1]) {                         /* R38 4.7k to +5 V, thermistor (4.7k at 25 C) to ground */
        double t = v->sw.temp + 273.15, e = 3950.0 * (1.0 / t - 1.0 / 298.15), th, term = 1, k;
        th = 1;
        for (k = 1; k < 40; k++) { term *= (e / 8) / k; th += term; }    /* exp(e/8) */
        th *= th; th *= th; th *= th;
        th *= 4700.0;
        r = 4700.0 * th / (4700.0 + th);
        g += 1 / r; i += 5.0 * th / (4700.0 + th) / r;
    }
    if (v->sw.dip2[2]) { g += 1 / 100.0; i += v->sw.h1 / 100.0; }
    if (v->sw.dip2[3]) {                         /* 33k knob between +5 V and ground */
        x = v->sw.vr2;
        r = 33000.0 * x * (1 - x) + 50;
        g += 1 / r; i += 5.0 * x / r;
    }
    return g > 0 ? i / g : 0;
}

static void adc_finish(KitVm *v)
{
    double x;
    if (v->c.cyc < v->adc_done) return;
    v->adc_done = NEVER;
    x = v->adc_in / 5.0 * 256.0;
    v->adc = (unsigned char)(x < 0 ? 0 : x > 255 ? 255 : x);
}

/* ------------------------------------------------------------------ 8253 */
static long ctr_top(const Ctr *k) { return k->bcd ? 10000 : 65536; }
static unsigned to_bcd(long n) { return (unsigned)(n % 10 | (n / 10 % 10) << 4 | (n / 100 % 10) << 8 | (n / 1000 % 10) << 12); }

static void ctr_control(Ctr *k, unsigned b)
{
    int rw = (b >> 4) & 3, gate = k->gate;
    if (rw == 0) {                               /* latch the count for reading */
        if (!k->latched && k->set) {
            long ce = k->ce % ctr_top(k);
            if (ce < 0) ce += ctr_top(k);
            k->latch = k->bcd ? to_bcd(ce) : (unsigned)ce;
            k->latched = 1;
        }
        return;
    }
    memset(k, 0, sizeof *k);
    k->gate = gate;
    k->set = 1;
    k->rw = rw;
    k->mode = (b >> 1) & 7;
    if (k->mode > 5) k->mode -= 4;               /* modes 6, 7 = 2, 3 */
    k->bcd = b & 1;
    k->out = k->mode != 0;
    k->n = k->ce = ctr_top(k);
}

static void ctr_write(Ctr *k, unsigned b)
{
    unsigned n;
    if (!k->set) return;
    if (k->rw == 3 && !k->half) {                /* low byte first; in mode 0 it stops the counter */
        k->lo = b; k->half = 1;
        if (k->mode == 0) { k->run = 0; k->out = 0; }
        return;
    }
    n = k->rw == 1 ? b : k->rw == 2 ? b << 8 : (k->lo | b << 8);
    k->half = 0;
    if (k->bcd) n = (n >> 12) * 1000 + ((n >> 8) & 15) * 100 + ((n >> 4) & 15) * 10 + (n & 15);
    k->n = n ? (long)n : ctr_top(k);
    if (k->mode == 0) k->out = 0;
    if (k->mode == 0 || k->mode == 4 || !k->ok) k->load = (k->mode != 1 && k->mode != 5);
    k->ok = 1;
}

static unsigned ctr_read(Ctr *k)
{
    unsigned x;
    int hi;
    if (!k->set) return 0xFF;
    if (k->latched) x = k->latch;
    else {
        long ce = k->ce % ctr_top(k);
        if (ce < 0) ce += ctr_top(k);
        x = k->bcd ? to_bcd(ce) : (unsigned)ce;
    }
    hi = k->rw == 2 || (k->rw == 3 && k->second);
    if (k->rw == 3) { k->second = !k->second; if (!k->second) k->latched = 0; }
    else k->latched = 0;
    return (hi ? x >> 8 : x) & 0xFF;
}

static void ctr_gate(Ctr *k, int g)
{
    if (g == k->gate) return;
    k->gate = g;
    if (!k->set) return;
    if (g) {
        if (k->mode == 1 || k->mode == 5) { if (k->ok) k->trig = 1; }
        if ((k->mode == 2 || k->mode == 3) && k->ok) k->load = 1;
    } else if (k->mode == 2 || k->mode == 3) k->out = 1;
}

/* clocks that can pass before OUT changes or the counter is loaded; -1 = no change in sight */
static long ctr_quiet(const Ctr *k)
{
    if (k->load || k->trig || k->strobe) return 0;
    switch (k->mode) {
    case 0: case 4:
        if (!k->run || !k->gate || (k->mode == 0 && k->out)) return -1;
        return k->ce > 0 ? k->ce - 1 : -1;
    case 1: case 5:
        if (!k->run) return -1;
        return k->ce > 0 ? k->ce - 1 : -1;
    case 2:
        if (!k->run || !k->gate) return -1;
        return k->ce > 2 ? k->ce - 2 : 0;
    default:
        if (!k->run || !k->gate) return -1;
        return k->strobe ? 0 : (k->ce > 0 ? (k->out ? (k->ce + 1) / 2 : k->ce / 2) - 1 : 0);
    }
}

/* n clocks without a change */
static void ctr_skip(Ctr *k, long n)
{
    if (!k->run) return;
    if (k->mode == 1 || k->mode == 5 || k->gate) {
        if (k->mode == 3) k->ce -= 2 * n;
        else {
            k->ce -= n;
            if (k->ce < -ctr_top(k)) k->ce %= ctr_top(k);
        }
    }
}

/* one clock that changes something; returns +1 / -1 when OUT rises / falls */
static int ctr_clock(Ctr *k)
{
    int was = k->out;
    if (k->mode == 1 || k->mode == 5) {
        if (k->strobe) { k->strobe = 0; k->out = 1; }
        if (k->trig) { k->trig = 0; k->ce = k->n; k->run = 1; if (k->mode == 1) k->out = 0; }
        else if (k->run && --k->ce == 0) {
            if (k->mode == 1) k->out = 1; else { k->out = 0; k->strobe = 1; }
        }
    } else if (k->load) {
        if (k->strobe) { k->strobe = 0; k->out = 1; }
        k->load = 0; k->ce = k->n; k->run = 1;
        if (k->mode == 2 && k->ce == 1) k->out = 1;
    } else if (k->mode == 0) {
        if (--k->ce == 0) k->out = 1;
    } else if (k->mode == 4) {
        if (k->strobe) { k->strobe = 0; k->out = 1; if (k->gate) k->ce--; }
        else if (--k->ce == 0) { k->out = 0; k->strobe = 1; }
    } else if (k->mode == 2) {
        if (k->ce <= 1) { k->ce = k->n; k->out = 1; }
        else if (--k->ce == 1) k->out = 0;
    } else {                                     /* mode 3: the half period is over */
        k->out = !k->out;
        k->ce = k->n;
        if (k->n == 1) k->out = 1;
    }
    return k->out - was;
}

/* n input clocks; counts the edges of OUT */
static void ctr_run(Ctr *k, unsigned long long n, unsigned long long *falls, unsigned long long *rises)
{
    if (!k->set) return;
    while (n) {
        long q = ctr_quiet(k);
        int e;
        if (q < 0 || (unsigned long long)q >= n) {
            long big = (long)(n % (unsigned long long)(ctr_top(k) * 4));
            ctr_skip(k, q < 0 ? big : (long)n);
            return;
        }
        ctr_skip(k, q);
        n -= (unsigned long long)q;
        e = ctr_clock(k);
        n--;
        if (e > 0) (*rises)++;
        if (e < 0) (*falls)++;
        if ((k->mode == 2 || k->mode == 3) && k->run && k->gate && !k->load && k->n > 1 &&
            n > (unsigned long long)k->n * 4) {                 /* whole periods at once */
            unsigned long long p = n / (unsigned long long)k->n;
            *falls += p; *rises += p;
            n -= p * (unsigned long long)k->n;
        }
    }
}

static void pit_sync(KitVm *v)
{
    unsigned long long now = v->c.cyc / 2, n = now - v->pit_at, f = 0, r = 0, f2 = 0, r2 = 0, x = 0;
    int o1, o2;
    if (!n) return;
    v->pit_at = now;
    ctr_run(&v->t[0], n, &x, &x);
    if (!v->t[1].set && !v->t[2].set) return;
    o1 = v->t[1].out; o2 = v->t[2].out;
    ctr_run(&v->t[1], n, &f, &r);
    if (v->sw.p2[0] && f) ctr_run(&v->t[2], f, &f2, &r2);
    if (r || r2 || o1 != v->t[1].out || o2 != v->t[2].out) {
        /* a pulse shorter than one instruction still leaves its edge in the 8259 */
        if (r && v->t[1].out == o1 && v->sw.p2[1]) v->pic.level &= (unsigned char)~1;
        if (r2 && v->t[2].out == o2 && v->sw.p2[2]) v->pic.level &= (unsigned char)~2;
        irq_update(v);
    }
}

/* CPU clocks from now until OUT1 changes next (NEVER if nothing waits for it) */
static unsigned long long pit_next(KitVm *v)
{
    long q;
    if (!v->t[1].set) return NEVER;
    if (v->pic.init != 1 && !(v->sw.p2[0] && v->t[2].set)) return NEVER;
    q = ctr_quiet(&v->t[1]);
    if (q < 0) return NEVER;
    return (v->pit_at + (unsigned long long)q + 1) * 2;
}

/* length of one OUT0 period in CPU clocks, 0 = no clock */
static unsigned long baud_clock(const KitVm *v)
{
    const Ctr *k = &v->t[0];
    if (!k->set || !k->ok || (k->mode != 2 && k->mode != 3) || k->n < 2) return 0;
    return (unsigned long)k->n * 2;
}

/* ------------------------------------------------------------------ 8259 */
static int pic_rank(const Pic *p, int lvl) { return (lvl - p->low - 1) & 7; }     /* 0 = most important */

static unsigned pic_irr(const Pic *p)
{
    return (p->icw1 & 0x08) ? p->level : (p->level & p->edge);
}

/* the request the 8259 would pass on now, or -1 */
static int pic_pending(const Pic *p)
{
    unsigned req = pic_irr(p) & (unsigned char)~p->imr;
    int i, best = -1, serv = 8;
    if (p->init != 1 || !req) return -1;
    for (i = 0; i < 8; i++) {
        if ((req >> i) & 1 && (best < 0 || pic_rank(p, i) < pic_rank(p, best))) best = i;
        if ((p->isr >> i) & 1 && !(p->smm && ((p->imr >> i) & 1)) && pic_rank(p, i) < serv) serv = pic_rank(p, i);
    }
    return best >= 0 && pic_rank(p, best) < serv ? best : -1;
}

static void irq_update(KitVm *v)
{
    Pic *p = &v->pic;
    unsigned lv = 0xF0;                          /* IR4-IR7 are open on the slot: they read high */
    int tx, rx;
    if (!v->sw.p2[1] || v->t[1].out) lv |= 1;
    if (!v->sw.p2[2] || v->t[2].out) lv |= 2;
    if ((v->keys >> KK_IR2) & 1) lv |= 4;
    tx = !v->u_txfull && (v->u_cmd & 0x21) == 0x21 && v->u_state == 3;
    rx = v->u_rxrdy;
    if (tx || rx) lv |= 8;
    p->edge |= (unsigned char)(lv & (unsigned char)~p->level);
    p->level = (unsigned char)lv;
    v->c.intr = pic_pending(p) >= 0;
}

static int pic_ack(Pic *p)
{
    int n = pic_pending(p);
    if (n < 0) return 7;                         /* the request went away: "spurious" level 7 */
    p->edge &= (unsigned char)~(1 << n);
    if (p->icw4 & 0x02) { if (p->rot_aeoi) p->low = n; }
    else p->isr |= (unsigned char)(1 << n);
    return n;
}

static int inta(void *x)
{
    KitVm *v = (KitVm *)x;
    int n = pic_ack(&v->pic);
    irq_update(v);
    return (v->pic.icw2 & 0xF8) | n;
}

static void pic_write(KitVm *v, int a, unsigned b)
{
    Pic *p = &v->pic;
    if (!a && (b & 0x10)) {                      /* ICW1 */
        p->icw1 = (unsigned char)b;
        p->imr = p->isr = p->edge = 0;
        p->icw4 = 0;
        p->low = 7; p->smm = p->rot_aeoi = p->poll = p->read_isr = 0;
        p->init = 2;
    } else if (a && p->init > 1) {
        if (p->init == 2) { p->icw2 = (unsigned char)b; p->init = (p->icw1 & 2) ? ((p->icw1 & 1) ? 4 : 1) : 3; }
        else if (p->init == 3) p->init = (p->icw1 & 1) ? 4 : 1;
        else { p->icw4 = (unsigned char)b; p->init = 1; }
    } else if (a) {
        p->imr = (unsigned char)b;               /* OCW1 */
    } else if (b & 0x08) {                       /* OCW3 */
        if (b & 0x40) p->smm = (b >> 5) & 1;
        p->poll = (b >> 2) & 1;
        if (!p->poll && (b & 2)) p->read_isr = b & 1;
    } else {                                     /* OCW2 */
        int cmd = (int)(b >> 5), l = (int)(b & 7), i, n = -1;
        if (cmd == 1 || cmd == 5) {
            for (i = 0; i < 8; i++)
                if ((p->isr >> i) & 1 && !(p->smm && ((p->imr >> i) & 1)) && (n < 0 || pic_rank(p, i) < pic_rank(p, n))) n = i;
        } else if (cmd == 3 || cmd == 7) n = l;
        if (n >= 0) p->isr &= (unsigned char)~(1 << n);
        if (cmd == 5 || cmd == 7) { if (n >= 0) p->low = n; }
        if (cmd == 6) p->low = l;
        if (cmd == 4) p->rot_aeoi = 1;
        if (cmd == 0) p->rot_aeoi = 0;
    }
    irq_update(v);
}

static unsigned pic_read(KitVm *v, int a)
{
    Pic *p = &v->pic;
    if (p->poll) {                               /* poll command: this read acknowledges */
        int n = pic_pending(p);
        p->poll = 0;
        if (n < 0) return 0x07;
        pic_ack(p);
        irq_update(v);
        return 0x80u | (unsigned)n;
    }
    if (a) return p->imr;
    return p->read_isr ? p->isr : pic_irr(p);
}

/* ------------------------------------------------------------------ 8251 */
static void uart_reset(KitVm *v)
{
    v->u_state = 0;
    v->u_mode = v->u_cmd = v->u_err = 0;
    v->u_txfull = v->u_txbusy = v->u_rxrdy = v->u_rxbusy = 0;
    v->u_txend = v->u_rxend = NEVER;
}

static unsigned long uart_bit(const KitVm *v)    /* CPU clocks per bit, 0 = cannot run */
{
    static const unsigned char f[4] = { 1, 1, 16, 64 };
    return baud_clock(v) * f[v->u_mode & 3];
}

static int uart_bits(const KitVm *v)             /* bits of one character, start and stop included */
{
    int n = 1 + 5 + ((v->u_mode >> 2) & 3) + ((v->u_mode >> 4) & 1);
    return n + ((v->u_mode >> 6) == 3 ? 2 : 1);
}

/* what the other end reads when the two speeds or formats differ: sample the bits again */
static unsigned resample(unsigned byte, int bits, double from, double to, int nto)
{
    unsigned frame = (byte << 1) | (~0u << bits << 1), out = 0;    /* start 0, data, stop bits 1 */
    int i;
    for (i = 0; i < nto; i++) {
        double k = (i + 1.5) * to / from;
        if (!(k < 31.0) || ((frame >> (int)k) & 1)) out |= 1u << i;
    }
    return out;
}

static int same_speed(double a, double b) { return a > b * 0.96 && a < b * 1.04; }

static void uart_start_tx(KitVm *v, unsigned long long at)
{
    unsigned long bit = uart_bit(v);
    if (!v->u_txfull || v->u_txbusy || (v->u_cmd & 0x21) != 0x21 || !bit) return;    /* TxEN, and RTS = CTS */
    v->u_txsh = v->u_txbuf;
    v->u_txfull = 0;
    v->u_txbusy = 1;
    v->u_txend = at + (unsigned long long)bit * (unsigned)uart_bits(v);
}

static void uart_sync(KitVm *v)
{
    int change = 0;
    while (v->u_txbusy && v->u_txend <= v->c.cyc) {
        double bit = uart_bit(v);
        int bits = 5 + ((v->u_mode >> 2) & 3);
        unsigned b = v->u_txsh;
        if (!same_speed(bit, PC_BIT) || bits != 8) b = resample(b, bits, bit, PC_BIT, 8);
        if (v->to_n < RING) v->to_pc[v->to_n++] = (unsigned char)b;
        v->u_txbusy = 0;
        uart_start_tx(v, v->u_txend);
        change = 1;
    }
    for (;;) {
        if (v->u_rxbusy) {
            if (v->u_rxend > v->c.cyc) break;
            v->u_rxbusy = 0;
            if (v->u_state == 3 && (v->u_cmd & 0x04) && uart_bit(v)) {
                double bit = uart_bit(v);
                int bits = 5 + ((v->u_mode >> 2) & 3);
                unsigned b = v->u_rxsh;
                if (!same_speed(bit, PC_BIT)) { b = resample(b, 8, PC_BIT, bit, bits); v->u_err |= 0x20; }
                if (v->u_rxrdy) v->u_err |= 0x10;               /* the last one was not read in time */
                v->u_rxbuf = (unsigned char)(b & ((1u << bits) - 1));
                v->u_rxrdy = 1;
                change = 1;
            }
        }
        if (!v->from_n) { v->u_rxend = NEVER; break; }
        {
            unsigned long long at = v->u_rxend == NEVER || v->u_rxend + PC_BIT < v->c.cyc ? v->c.cyc : v->u_rxend;
            v->u_rxsh = v->from_pc[v->from_r];
            v->from_r = (v->from_r + 1) % RING;
            v->from_n--;
            v->u_rxbusy = 1;
            v->u_rxend = at + 10 * PC_BIT;
        }
    }
    if (change) irq_update(v);
}

static void uart_write(KitVm *v, int a, unsigned b)
{
    uart_sync(v);
    if (!a) {
        v->u_txbuf = (unsigned char)b;
        v->u_txfull = 1;
        uart_start_tx(v, v->c.cyc);
    } else if (v->u_state == 0) {                /* mode; synchronous mode wants 1 or 2 more bytes */
        v->u_mode = (unsigned char)b;
        v->u_state = (b & 3) ? 3 : (b & 0x80) ? 2 : 1;
        v->u_cmd = 0;
    } else if (v->u_state < 3) v->u_state++;
    else {
        v->u_cmd = (unsigned char)b;
        if (b & 0x10) v->u_err = 0;
        if (b & 0x40) uart_reset(v);
        else uart_start_tx(v, v->c.cyc);
    }
    irq_update(v);
}

static unsigned uart_read(KitVm *v, int a)
{
    uart_sync(v);
    if (!a) {
        v->u_rxrdy = 0;
        irq_update(v);
        return v->u_rxbuf;
    }
    return (v->u_txfull ? 0 : 1u) | (v->u_rxrdy ? 2u : 0) | (v->u_txfull || v->u_txbusy ? 0 : 4u) |
           ((v->u_err & 0x30u)) | ((v->u_cmd & 2) ? 0x80u : 0);
}

int vm_serial_read(KitVm *v, unsigned char *buf, int cap)
{
    int n = v->to_n < cap ? v->to_n : cap;
    memcpy(buf, v->to_pc, (size_t)n);
    memmove(v->to_pc, v->to_pc + n, (size_t)(v->to_n - n));
    v->to_n -= n;
    return n;
}

int vm_serial_write(KitVm *v, const unsigned char *buf, int n)
{
    int i;
    for (i = 0; i < n && v->from_n < RING; i++) v->from_pc[(v->from_r + v->from_n++) % RING] = buf[i];
    if (!v->sw.power) v->from_n = 0;
    v->next_ev = 0;
    return i;
}

int vm_serial_waiting(KitVm *v) { return v->from_n + (v->u_rxbusy ? 1 : 0); }

/* ------------------------------------------------------------------ I/O ports */
static unsigned port_in(void *x, unsigned port)
{
    KitVm *v = (KitVm *)x;
    int a = (int)(port >> 1) & 3, odd = (int)(port & 1);
    if (v->c.cs0 < 0xF000 && port < 0x40) v->used_in[port >> 5] |= 1UL << (port & 31);
    switch ((port >> 3) & 0x1F) {
    case 0:
        if (odd) return key_read(v);
        return (a & 1) ? lcd_read(v, a >> 1) : 0xFF;
    case 1:
        if (!odd) return uart_read(v, a & 1);
        pit_sync(v);
        return a < 3 ? ctr_read(&v->t[a]) : 0xFF;
    case 2:
        if (odd) return 0xFF;
        pit_sync(v); uart_sync(v);
        return pic_read(v, a & 1);
    case 3:
        if (odd) return ppi_read(&v->p2, a);
        if (v->sw.p6_adc) { adc_finish(v); return v->adc; }
        return ppi_read(&v->p1, a);
    case 4: case 5:
        return odd ? ppi_read(&v->p3, a) : 0xFF;
    }
    return 0xFF;
}

static void port_out(void *x, unsigned port, unsigned b)
{
    KitVm *v = (KitVm *)x;
    int a = (int)(port >> 1) & 3, odd = (int)(port & 1);
    if (v->c.cs0 < 0xF000 && port < 0x40) v->used_out[port >> 5] |= 1UL << (port & 31);
    switch ((port >> 3) & 0x1F) {
    case 0:
        if (odd) key_write(v);
        else if (!(a & 1)) lcd_write(v, a >> 1, b);
        break;
    case 1:
        if (!odd) uart_write(v, a & 1, b);
        else {
            pit_sync(v);
            uart_sync(v);
            if (a < 3) ctr_write(&v->t[a], b);
            else if ((b >> 6) < 3) ctr_control(&v->t[b >> 6], b);
            uart_start_tx(v, v->c.cyc);
            irq_update(v);
        }
        break;
    case 2:
        if (odd) {
            if ((int)(b & 1) != v->spk) { light(v); sound(v); v->spk = (int)(b & 1); }
        } else { pit_sync(v); uart_sync(v); pic_write(v, a & 1, b); }
        break;
    case 3:
        light(v);
        if (odd) {
            ppi_write(&v->p2, a, b);
            if (a == 1 || a == 3) motor_coils(v);
        } else if (v->sw.p6_adc) {
            adc_finish(v);
            v->adc_in = adc_volts(v);
            v->adc_done = v->c.cyc + ADC_TIME;
        } else ppi_write(&v->p1, a, b);
        break;
    case 4: case 5:
        if (odd) ppi_write(&v->p3, a, b);
        break;
    }
    v->next_ev = 0;                              /* look at the events again */
}

/* ------------------------------------------------------------------ running */
static void events(KitVm *v)
{
    unsigned long long n = NEVER, x;
    key_events(v);
    uart_sync(v);
    pit_sync(v);
    if (v->shot_end < n) n = v->shot_end;
    if (v->drop_at < n && v->shot_end == NEVER) n = v->drop_at;
    if (v->u_txbusy && v->u_txend < n) n = v->u_txend;
    if (v->u_rxbusy && v->u_rxend < n) n = v->u_rxend;
    x = pit_next(v);
    if (x < n) n = x;
    v->next_ev = n;
}

static unsigned here(const KitVm *v) { return (((unsigned)v->c.s[S_CS] << 4) + v->c.ip) & 0xFFFFF; }
#define IN_ROM(a) ((a) >= 0xF0000)

/* before an instruction of the user's program: is it a mistake that the real kit would answer
   with a crash? Returns the reason or VM_NONE; also notes the opcode. */
static int look(KitVm *v, unsigned a)
{
    const unsigned char *m = v->ram;
    unsigned op, b;
    int i;
    if (a >= 0x10000 || !v->written[a]) { v->last_op = -1; return VM_EMPTY; }
    for (i = 0; i < 6; i++) {
        op = m[(a + (unsigned)i) & 0xFFFF];
        if ((op & 0xE7) != 0x26 && op != 0xF0 && op != 0xF2 && op != 0xF3) break;
    }
    v->last_op = (int)op;
    v->what = (int)op;
    b = m[(a + (unsigned)i + 1) & 0xFFFF];
    if ((op & 0xF0) == 0x60 || op == 0xC0 || op == 0xC1 || op == 0xC8 || op == 0xC9 || op == 0x0F ||
        (op >= 0xD8 && op <= 0xDF)) return VM_NOT8086;
    if (op == 0xD6 || op == 0xF1) return VM_BADOP;
    if ((op == 0x8D || op == 0xC4 || op == 0xC5) && b >= 0xC0) return VM_BADOP;
    if ((op & 0xFC) == 0xD0 && ((b >> 3) & 7) == 6) return VM_BADOP;
    if (op == 0xFE && ((b >> 3) & 7) > 1) return VM_BADOP;
    if (op == 0xFF && (((b >> 3) & 7) == 7 || (b >= 0xC0 && ((b >> 3) & 5) == 1 && ((b >> 3) & 7) > 1))) return VM_BADOP;
    if (op == 0xCD && b > 4 && m[b * 4 + 2] == 0x00 && m[b * 4 + 3] == 0xF0) {     /* the monitor's vector */
        v->what = (int)b;
        return b == 0x21 ? VM_DOS : VM_INTR;
    }
    return VM_NONE;
}

static void halt_at(KitVm *v, int why)
{
    v->stop = why;
    v->stop_cs = v->c.s[S_CS];
    v->stop_ip = v->c.ip;
}

/* one instruction or interrupt, with everything around it; returns 1 when the machine stopped */
static int one(KitVm *v, unsigned a)
{
    Cpu86 *c = &v->c;
    int user = !IN_ROM(a);
    if (c->cyc >= v->next_ev) events(v);
    if (user && !c->halted && !c->rep_go && !c->nmi) {
        int why = look(v, a);
        if (why != VM_NONE && v->guard) { halt_at(v, why); return 1; }
    }
    c->last_int = -1;
    cpu86_step(c);
    if (user) {
        unsigned b = here(v);
        if (IN_ROM(b)) {                         /* the monitor takes over: why? */
            int n = c->last_int;
            v->stop_cs = c->cs0; v->stop_ip = c->ip0;
            if (n < 0) {
                if (v->guard && (v->last_op == 0x9A || v->last_op == 0xEA || v->last_op == 0xFF)) {
                    v->stop = VM_ROM;
                    return 1;
                }
            } else {
                v->what = n;
                v->ended = n == 2 ? VM_MON : n == 3 ? VM_INT3 : n == 0 ? VM_DIV0 : n == 1 ? VM_NONE : VM_INTR;
            }
        } else if (c->halted && !(c->fl & F_IF)) {
            v->ended = VM_HLT;
            v->stop_cs = c->cs0; v->stop_ip = c->ip0;
        }
    } else if (!IN_ROM(here(v))) v->ended = VM_NONE;             /* a program was started */
    return 0;
}

static void reset_pin(KitVm *v)
{
    light(v);
    sound(v);
    v->ended = v->stop = VM_NONE;
    cpu86_reset(&v->c);
    ppi_reset(&v->p1); ppi_reset(&v->p2); ppi_reset(&v->p3);
    uart_reset(v);
    v->spk = 0;
    motor_coils(v);
    irq_update(v);
    v->next_ev = 0;
}

int vm_run(KitVm *v, double seconds, double rate)
{
    Cpu86 *c = &v->c;
    double left;
    if (seconds <= 0) return v->stop;
    if (!v->sw.power || v->frozen) return v->stop;
    left = v->carry + seconds * VM_CLOCK;
    if (v->stop != VM_NONE || v->reset_held) {   /* the CPU stands still, the rest goes on */
        c->cyc += (unsigned long long)left;
        v->carry = 0;
        events(v);
        return v->stop;
    }
    while (left > 0) {
        unsigned a = here(v);
        unsigned long long t = c->cyc;
        v->rate_now = IN_ROM(a) ? 1 : rate;
        if (one(v, a)) break;
        left -= (double)(c->cyc - t) / v->rate_now;
    }
    v->carry = left < 0 ? left : 0;
    return v->stop;
}

int vm_step(KitVm *v)
{
    unsigned a;
    int i;
    if (!v->sw.power || v->stop != VM_NONE) return v->stop;
    v->stepped = 1;
    a = here(v);
    for (i = 0; i < 100000; i++) {               /* HLT: wait for the interrupt; REP: all of it */
        if (one(v, a)) break;
        if (!v->c.halted && !v->c.rep_go) break;
        if (v->ended == VM_HLT) break;
        a = here(v);
    }
    return v->stop;
}

/* let the monitor come to its waiting loop, without anybody noticing the time */
static void settle(KitVm *v)
{
    unsigned long long end = v->c.cyc + MS(1500);
    v->ram[KIT_ROM_WAIT] = 0;
    while (v->c.cyc < end && v->ram[KIT_ROM_WAIT] != 1 && v->stop == VM_NONE) one(v, here(v));
    v->pcm_n = 0;
}

/* ------------------------------------------------------------------ the board */
static void power_on(KitVm *v)
{
    Cpu86 *c = &v->c;
    int i;
    memset(v->ram, 0xFF, sizeof v->ram);
    memset(v->written, 0, sizeof v->written);
    for (i = 0; i < 3; i++) { memset(&v->t[i], 0, sizeof v->t[i]); v->t[i].gate = 1; }
    memset(&v->pic, 0, sizeof v->pic);
    v->pic.low = 7; v->pic.level = 0xFF;
    v->pit_at = c->cyc / 2;
    v->key_flag = 0;
    v->shot_end = v->drop_at = NEVER;
    v->adc_done = NEVER;
    lcd_power_on(v);
    reset_pin(v);
}

KitVm *vm_new(void)
{
    KitVm *v = (KitVm *)calloc(1, sizeof *v);
    Cpu86 *c;
    if (!v) return NULL;
    c = &v->c;
    memset(v->rom, 0xFF, sizeof v->rom);
    memcpy(v->rom + KIT_ROM_BASE, KIT_ROM, KIT_ROM_LEN);
    v->rom[0xFFF0] = 0xEA;                       /* RESET: JMP F000:base */
    v->rom[0xFFF1] = KIT_ROM_BASE & 0xFF; v->rom[0xFFF2] = KIT_ROM_BASE >> 8;
    v->rom[0xFFF3] = 0; v->rom[0xFFF4] = 0xF0;
    c->rd[0] = c->wr[0] = v->ram;
    c->rd[15] = v->rom;
    c->written = v->written;
    c->io = v; c->in = port_in; c->out = port_out; c->inta = inta;
    v->sw.pc_mode = 1;                           /* as in the photo of the lab */
    v->sw.speaker = 1;
    v->sw.p2[0] = v->sw.p2[1] = v->sw.p2[2] = 1;
    v->sw.p8 = 1;
    v->sw.vr1 = 0.5; v->sw.vr2 = 0.5; v->sw.temp = 25;
    v->guard = 1;
    v->rate_now = 1;
    v->stop = v->ended = VM_NONE;
    v->shot_end = v->drop_at = v->adc_done = v->u_txend = v->u_rxend = NEVER;
    ppi_reset(&v->p1); ppi_reset(&v->p2); ppi_reset(&v->p3);
    return v;
}

void vm_free(KitVm *v) { free(v); }
KitSwitches *vm_switches(KitVm *v) { return &v->sw; }
void vm_guard(KitVm *v, int on) { v->guard = on; }

void vm_switched(KitVm *v)
{
    static const int gate_key[3] = { -1, KK_GATE1, KK_GATE2 };
    int i, on = v->c.rd[0] && v->sw.power;
    light(v);
    sound(v);
    if (on && !v->powered) { v->powered = 1; power_on(v); }          /* POWER: ON */
    if (!on && v->powered) {                                          /* POWER: OFF */
        v->powered = 0;
        reset_pin(v);
        v->keys = 0; v->reset_held = 0;
        v->d_on = 0;
        v->to_n = v->from_n = 0;
    }
    pit_sync(v);
    for (i = 1; i < 3; i++) ctr_gate(&v->t[i], !((v->keys >> gate_key[i]) & 1));
    irq_update(v);
    v->next_ev = 0;
}

void vm_key(KitVm *v, int key, int down)
{
    unsigned long bit;
    if (key < 0 || key >= KK_COUNT || !v->sw.power) return;
    bit = 1UL << key;
    if (key == KK_RESET) {
        if (down && !v->reset_held) { v->reset_held = 1; reset_pin(v); v->frozen = 0; }
        else if (!down && v->reset_held) { v->reset_held = 0; reset_pin(v); }
        if (down) v->keys |= bit; else v->keys &= ~bit;
        return;
    }
    if (key == KK_MON) {
        if (down && !(v->keys & bit)) {
            v->c.nmi = 1;
            if (v->stop != VM_NONE) { v->stop = VM_NONE; v->ended = VM_NONE; }      /* NMI gets the CPU out of any mess */
        }
        if (down) v->keys |= bit; else v->keys &= ~bit;
        return;
    }
    if (key >= KK_GATE1) {
        if (down) v->keys |= bit; else v->keys &= ~bit;
        vm_switched(v);
        return;
    }
    if (down) {
        if (v->drop_at != NEVER || v->drop_wait) {               /* finish the key before this one */
            v->keys &= ~(1UL << v->drop_key);
            v->drop_at = NEVER;
            v->drop_wait = 0;
        }
        if (!(v->keys & 0xFFFFFF) && v->shot_end == NEVER) {     /* first key down: start the 7 ms */
            v->shot_end = v->c.cyc + (unsigned long long)((double)MS(7) * v->rate_now);
            if (v->frozen) v->shot_end = v->c.cyc;
        }
        v->keys |= bit;
        if (v->frozen) key_events(v);
    } else if (v->keys & bit) {
        /* a quick click lasts long enough for the kit to see it */
        v->drop_key = key;
        if (v->frozen) { if (v->key_flag) v->drop_wait = 1; else v->keys &= ~bit; }
        else v->drop_at = (v->shot_end == NEVER ? v->c.cyc : v->shot_end) +
                          (unsigned long long)((double)MS(6) * v->rate_now);
    }
    v->next_ev = 0;
}

int vm_key_waiting(KitVm *v) { return v->shot_end != NEVER || v->key_flag; }

void vm_freeze(KitVm *v, int on)
{
    if (!on && v->frozen && v->drop_wait) { v->drop_wait = 0; v->drop_at = v->c.cyc + MS(6); v->next_ev = 0; }
    v->frozen = on;
}

void vm_load(KitVm *v, const unsigned char *code, int len, unsigned base)
{
    Cpu86 *c = &v->c;
    int i;
    if (!v->sw.power) { v->sw.power = 1; vm_switched(v); }
    v->keys = 0; v->reset_held = 0; v->frozen = 0; v->drop_at = NEVER; v->drop_wait = 0; v->shot_end = NEVER;
    v->from_n = 0;
    reset_pin(v);
    settle(v);
    if (len < 0) len = 0;
    if (base > 0xFFFF) base = 0xFFFF;
    if ((unsigned)len > 0x10000 - base) len = (int)(0x10000 - base);
    memset(v->written, 0, sizeof v->written);
    memcpy(v->ram + base, code, (size_t)len);
    memset(v->written + base, 1, (size_t)len);
    for (i = 0; i < 8; i++) c->r[i] = 0;
    for (i = 0; i < 4; i++) c->s[i] = 0;
    c->r[R_SP] = 0x0540;
    c->ip = (unsigned short)base;
    c->fl = 0;
    c->halted = c->trap = c->late_fl = c->inhibit = c->rep_go = 0;
    c->insns = 0;
    v->ended = v->stop = VM_NONE;
    v->lcd_lost = 0;
    v->m_used = 0;
    v->carry = 0;
    memset(v->used_out, 0, sizeof v->used_out);
    memset(v->used_in, 0, sizeof v->used_in);
}

unsigned vm_peek(KitVm *v, unsigned addr)
{
    addr &= 0xFFFFF;
    return addr < 0x10000 ? v->ram[addr] : IN_ROM(addr) ? v->rom[addr & 0xFFFF] : 0xFF;
}

void vm_poke(KitVm *v, unsigned addr, unsigned val)
{
    if (addr < 0x10000) { v->ram[addr] = (unsigned char)val; v->written[addr] = 1; }
}

/* ------------------------------------------------------------------ view */
static unsigned char shine(unsigned long long on, unsigned long long all, double gain)
{
    double d = all ? (double)on / (double)all * gain : 0;
    return (unsigned char)(d >= 1.0 ? 255 : d * 255.0 + 0.5);
}

static void view_status(KitVm *v, unsigned long long all)
{
    Cpu86 *c = &v->c;
    double low[6] = { 0 }, code = 0, data = 0, ram = 0, rom = 0, io, rd, wr, t = (double)all, r[12];
    int i, k;
    io = 4.0 * (double)(c->bus_in + c->bus_out);
    rd = 4.0 * (double)c->bus_in;
    wr = 4.0 * (double)c->bus_out;
    for (i = 0; i < 64; i++) {
        double cd = (double)c->bus_code[i], b = 4.0 * 0.6 * (double)(c->bus_rd[i] + c->bus_wr[i]);
        code += cd; data += b;
        for (k = 0; k < 6; k++) if (!((i >> k) & 1)) low[k] += cd + b;
        /* code comes in words of 4 clocks; about two thirds of the time the bus is busy with it */
        if (i < 4) ram += 0.62 * cd + b;
        if (i >= 60) rom += 0.62 * cd + b;
        rd += 0.62 * cd + 2.4 * (double)c->bus_rd[i];
        wr += 2.4 * (double)c->bus_wr[i];
    }
    if (t < 1) t = 1;
    if (code + data > 0) for (k = 0; k < 6; k++) r[k] = (low[k] * (1 - io / (code + data + io)) + io) / t;
    else for (k = 0; k < 6; k++) r[k] = 0;
    r[6] = rd * 0.55 / t; r[7] = wr * 0.55 / t; r[8] = rom / t; r[9] = ram / t; r[10] = io / t;
    r[11] = 4.0 * (double)c->bus_inta / t;
    for (i = 0; i < 12; i++) {
        double x = r[i] > 1 ? 1 : r[i] < 0 ? 0 : r[i];
        x = x * (2 - x);                         /* the eye sees short pulses brighter */
        v->b_st[i] = (unsigned char)(x * 255 + 0.5);
    }
    if (c->halted) for (i = 6; i < 12; i++) v->b_st[i] = 0;
    cpu86_bus_clear(c);
}

static void view_lcd(KitVm *v, KitVmView *w)
{
    int r, x, k;
    int blink = v->b_on && (v->c.cyc / MS(409.6)) & 1;
    for (r = 0; r < 2; r++) {
        for (x = 0; x < 16; x++) {
            int a = v->two ? r * 0x40 + (x + v->shift) % 40 : (x + v->shift * 1) % 80;
            unsigned ch = v->dd[dd_index(v, a)];
            const unsigned char *g = LCD_FONT[ch];
            int cur = !v->in_cg && (v->two ? v->ac == a : v->ac % 80 == a);
            if (!v->two && r == 1) { memset(w->lcd_dots[r][x], 0, 8); w->lcd[r][x] = ' '; continue; }
            for (k = 0; k < 8; k++) {
                unsigned b = ch < 16 ? v->cg[(ch & 7) * 8 + (unsigned)k] : g[k];
                if (cur && v->c_on && k == 7) b |= 0x1F;
                if (cur && blink) b = 0x1F;
                w->lcd_dots[r][x][k] = (unsigned char)(v->d_on ? b : 0);
            }
            w->lcd[r][x] = (char)(v->d_on && ch >= 32 && ch < 127 ? ch : ' ');
        }
        w->lcd[r][16] = 0;
    }
    w->lcd_on = v->d_on;
}

void vm_view(KitVm *v, KitVmView *w)
{
    Cpu86 *c = &v->c;
    unsigned long long all;
    int i, x, y;
    light(v);
    motor_move(v);
    all = c->cyc - v->lt_start;
    memset(w, 0, sizeof *w);
    w->stop = v->stop; w->ended = v->ended; w->what = v->what;
    w->stop_cs = v->stop_cs; w->stop_ip = v->stop_ip;
    w->cycles = c->cyc; w->insns = c->insns;
    w->key = -1;
    w->keys = v->keys;
    for (i = 0; i < KK_COUNT; i++) if ((v->keys >> i) & 1) w->key = i;
    if (all >= 3000 && !v->stepped) {
        /* running: how long each LED was lit (a scanned column: 1/8 of the time = full light) */
        for (i = 0; i < 64; i++) { v->b_g[i] = shine(v->lt_g[i], all, 8); v->b_r[i] = shine(v->lt_r[i], all, 8); }
        for (i = 0; i < 8; i++) v->b_seg[i] = shine(v->lt_seg[i], all, 2);
        for (i = 0; i < 4; i++) v->b_led[i] = shine(v->lt_led[i], all, 2);
        for (i = 0; i < 10; i++) v->b_lev[i] = shine(v->lt_lev[i], all, 1.5);
        v->b_spk = shine(v->lt_spk, all, 1.6);
        view_status(v, all);
    } else if (v->stepped || all > 0) {
        /* single steps: the outputs exactly as they are now */
        unsigned red, green, col, seg, leds;
        int n = level_bars(v);
        ports_dm(v, &red, &green, &col);
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++) {
                int on = (col >> x) & 1;
                v->b_g[y * 8 + x] = on && !((green >> (7 - y)) & 1) ? 255 : 0;
                v->b_r[y * 8 + x] = on && !((red >> (7 - y)) & 1) ? 255 : 0;
            }
        seg = v->p2.in_a ? 0xFF : v->p2.latch[0];
        for (i = 0; i < 8; i++) v->b_seg[i] = ((seg >> i) & 1) ? 0 : 255;
        leds = v->p2.in_b ? 0 : v->p2.latch[1];
        for (i = 0; i < 4; i++) v->b_led[i] = ((leds >> i) & 1) ? 255 : 0;
        for (i = 0; i < 10; i++) v->b_lev[i] = i < n ? 255 : 0;
        v->b_spk = v->spk ? 255 : 0;
        view_status(v, all);
    }
    memset(v->lt_g, 0, sizeof v->lt_g); memset(v->lt_r, 0, sizeof v->lt_r);
    memset(v->lt_seg, 0, sizeof v->lt_seg); memset(v->lt_led, 0, sizeof v->lt_led);
    memset(v->lt_lev, 0, sizeof v->lt_lev); v->lt_spk = 0;
    v->lt_start = c->cyc;
    v->stepped = 0;
    if (v->sw.power) {
        memcpy(w->dm_green, v->b_g, 64); memcpy(w->dm_red, v->b_r, 64);
        memcpy(w->seg, v->b_seg, 8); memcpy(w->led, v->b_led, 4);
        memcpy(w->level, v->b_lev, 10); memcpy(w->status, v->b_st, 12);
        w->spk_led = v->b_spk;
        view_lcd(v, w);
    } else {
        memset(w->lcd, ' ', sizeof w->lcd);
        w->lcd[0][16] = w->lcd[1][16] = 0;
    }

    w->in_rom = IN_ROM(here(v));
    if (w->in_rom) {                             /* the registers the monitor keeps for the program */
        const unsigned char *m = v->ram + KIT_ROM_REGS;
        unsigned short q[14];
        for (i = 0; i < 14; i++) q[i] = (unsigned short)(m[2 * i] | m[2 * i + 1] << 8);
        w->ax = q[0]; w->bx = q[1]; w->cx = q[2]; w->dx = q[3]; w->sp = q[4]; w->bp = q[5];
        w->si = q[6]; w->di = q[7]; w->ds = q[8]; w->es = q[9]; w->ss = q[10]; w->cs = q[11];
        w->ip = q[12]; w->flags = q[13];
    } else {
        w->ax = c->r[R_AX]; w->bx = c->r[R_BX]; w->cx = c->r[R_CX]; w->dx = c->r[R_DX];
        w->si = c->r[R_SI]; w->di = c->r[R_DI]; w->bp = c->r[R_BP]; w->sp = c->r[R_SP];
        w->cs = c->s[S_CS]; w->ds = c->s[S_DS]; w->es = c->s[S_ES]; w->ss = c->s[S_SS];
        w->ip = c->ip; w->flags = c->fl;
    }
    for (i = 0; i < 3; i++) { w->p1[i] = v->p1.latch[i]; w->p2[i] = v->p2.latch[i]; w->p3[i] = v->p3.latch[i]; }
    w->p1cr = v->p1.cr; w->p2cr = v->p2.cr; w->p3cr = v->p3.cr;
    w->motor = -v->m_pos * 0.9;
    w->motor -= 360.0 * (long)(w->motor / 360.0);
    if (w->motor < 0) w->motor += 360.0;
    if (w->motor < 0.001) w->motor = 0;
    w->motor_used = v->m_used;
    w->dac_v = dac_volts(v);
    w->adc_v = adc_volts(v);
    w->adc_code = v->adc;
    w->busy_lost = v->lcd_lost;
    memcpy(w->used_out, v->used_out, sizeof w->used_out);
    memcpy(w->used_in, v->used_in, sizeof w->used_in);
}
