/* kitcheck.c - see kitcheck.h */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kitcheck.h"
#include "kitvm.h"

typedef struct {
    KitVmView v;                             /* at the end */
    char lcd[2][17], cand[2][17];            /* last text that stayed for a moment */
    int lcd_seen, lcd_texts, cand_age;
    int led_on[4], led_changes, led_last;
    int bars, bars_low;
    double volt_low, volt_high;
    double right, left, motor;
    double hz_low, hz_high;
    int tones;
} Seen;

static int used(const unsigned long *u, unsigned port) { return (int)((u[port >> 5] >> (port & 31)) & 1); }

static void watch(Seen *s, const KitVmView *v)
{
    int i, m = 0, bars = 0;
    double d;
    /* LCD: a text counts when it stays for 0.2 s */
    if (v->lcd_on) {
        if (memcmp(s->cand, v->lcd, sizeof s->cand) != 0) { memcpy(s->cand, v->lcd, sizeof s->cand); s->cand_age = 0; }
        else if (++s->cand_age == 10) {
            if (s->lcd_seen && memcmp(s->lcd, v->lcd, sizeof s->lcd) != 0) s->lcd_texts++;
            memcpy(s->lcd, v->lcd, sizeof s->lcd);
            s->lcd_seen = 1;
        }
    }
    for (i = 0; i < 4; i++) if (v->led[i] > 100) { s->led_on[i] = 1; m |= 1 << i; }
    if (m != s->led_last) { s->led_changes++; s->led_last = m; }
    for (i = 0; i < 10; i++) if (v->level[i] > 100) bars++;
    if (bars > s->bars) s->bars = bars;
    if (v->dac_v > s->volt_high) s->volt_high = v->dac_v;
    if (v->dac_v < s->volt_low) s->volt_low = v->dac_v;
    d = v->motor - s->motor;
    if (d > 180) d -= 360;
    if (d < -180) d += 360;
    if (d > 0) s->right += d; else s->left -= d;
    s->motor = v->motor;
}

/* tones: 0.02 s pieces with a steady number of waves */
static void listen(Seen *s, const short *a, int n)
{
    int i, up = 0, first = -1, last = -1;
    double hz;
    for (i = 1; i < n; i++)
        if (a[i - 1] <= 0 && a[i] > 300) { up++; if (first < 0) first = i; last = i; }
    if (up < 4 || last <= first) return;
    hz = (double)(up - 1) * VM_AUDIO_RATE / (last - first);
    if (!s->tones || hz < s->hz_low) s->hz_low = hz;
    if (!s->tones || hz > s->hz_high) s->hz_high = hz;
    s->tones++;
}

static int run(Seen *s, const unsigned char *code, int len, unsigned base, double seconds, int adc)
{
    KitVm *vm = vm_new();
    KitSwitches *sw;
    short pcm[2048];
    double t;
    if (!vm) return 0;
    memset(s, 0, sizeof *s);
    sw = vm_switches(vm);
    sw->power = 1;
    if (adc) { sw->p6_adc = 1; sw->dip2[3] = 1; }       /* P6 to AD/CS, knob VR2 to the converter */
    vm_switched(vm);
    vm_load(vm, code, len, base);
    vm_view(vm, &s->v);
    s->motor = s->v.motor;
    s->volt_low = 5;
    for (t = 0; t < seconds; t += 0.02) {
        int stop = vm_run(vm, 0.02, 1), n = vm_audio(vm, pcm, 2048);
        vm_view(vm, &s->v);
        watch(s, &s->v);
        listen(s, pcm, n);
        if (stop >= 0 || s->v.in_rom || s->v.ended == VM_HLT) break;
    }
    if (s->v.lcd_on && !s->lcd_seen) { memcpy(s->lcd, s->v.lcd, sizeof s->lcd); s->lcd_seen = 1; }
    vm_free(vm);
    return 1;
}

typedef struct { char *buf; size_t len, cap; } Out;
static void put(Out *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void put(Out *o, const char *fmt, ...)
{
    char line[400];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof line - 1) n = (int)sizeof line - 1;
    if (o->len + (size_t)n + 1 > o->cap) {
        size_t cap = (o->len + (size_t)n + 1) * 2 + 256;
        char *b = (char *)realloc(o->buf, cap);
        if (!b) return;
        o->buf = b; o->cap = cap;
    }
    memcpy(o->buf + o->len, line, (size_t)n + 1);
    o->len += (size_t)n;
}

char *kit_device_text(const unsigned char *code, int len, unsigned base, double seconds)
{
    static const char *const led[4] = { "LED11 red", "LED12 green", "LED13 yellow", "LED14 red" };
    Out o = { NULL, 0, 0 };
    Seen *s = (Seen *)malloc(sizeof *s);
    const KitVmView *v;
    int i, adc, lcd, mine;
    put(&o, "%s", "");
    if (!s || !run(s, code, len, base, seconds, 0)) { free(s); return o.buf; }
    adc = used(s->v.used_in, 0x18) && !used(s->v.used_out, 0x1E);
    if (adc && !run(s, code, len, base, seconds, 1)) { free(s); return o.buf; }
    v = &s->v;
    lcd = used(v->used_out, 0x00) || used(v->used_out, 0x04);
    if (lcd && s->lcd_seen) {
        put(&o, "  LCD:  |%s|%s\n", s->lcd[0], s->lcd_texts ? "   (last text; it changes)" : "");
        put(&o, "        |%s|\n", s->lcd[1]);
    } else if (lcd) put(&o, "!The LCD shows nothing: is it switched on (0CH to port 00H)?\n");
    if (lcd && v->busy_lost)
        put(&o, "!%d LCD write%s came while the LCD was still busy and would be lost on the kit. Before each write "
                "wait until bit 7 of port 02H is 0.\n", v->busy_lost, v->busy_lost == 1 ? "" : "s");
    if (s->led_on[0] || s->led_on[1] || s->led_on[2] || s->led_on[3]) {
        put(&o, "  LEDs:");
        for (i = 0, mine = 0; i < 4; i++) if (s->led_on[i]) put(&o, "%s %s", mine++ ? "," : "", led[i]);
        put(&o, "%s\n", s->led_changes > 2 ? "   (they change)" : "");
    }
    if (used(v->used_out, 0x1D) && s->volt_high > 0.02) {
        put(&o, "  D/A converter: %.2f to %.2f V", s->volt_low, s->volt_high);
        if (s->bars) put(&o, ", level meter up to %d of 10 LEDs", s->bars);
        put(&o, "\n");
    }
    if (s->right + s->left > 1.5) {
        put(&o, "  Stepping motor:");
        if (s->right > 1) put(&o, " %.0f deg to the right", s->right);
        if (s->left > 1) put(&o, "%s %.0f deg to the left", s->right > 1 ? "," : "", s->left);
        put(&o, " in %.0f s\n", seconds);
    }
    if (s->tones) {
        if (s->hz_high < s->hz_low * 1.08) put(&o, "  Speaker: a tone, about %.0f Hz\n", (s->hz_low + s->hz_high) / 2);
        else put(&o, "  Speaker: tones from %.0f to %.0f Hz\n", s->hz_low, s->hz_high);
    }
    if (used(v->used_in, 0x01)) put(&o, "  Keypad: the program waits for keys - press them on the virtual kit (F6).\n");
    if (adc) put(&o, "  A/D converter: on the board put the caps of P6 to AD/CS and switch DIP2-4 ON (knob VR2).\n");
    if (used(v->used_out, 0x10) && used(v->used_out, 0x12))
        put(&o, "  Interrupts (8259): IR2 = the button IR2, IR0 / IR1 = timer 8253 (caps on P2).\n");
    free(s);
    return o.buf;
}
