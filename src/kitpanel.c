/* kitpanel.c - the virtual kit in the window (see kitpanel.h) */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "kitasm.h"
#include "kitpanel.h"
#include "kitvport.h"

/* ------------------------------------------------------------------ the kit and its program */
void kitui_free_program(KitUiProgram *p)
{
    free(p->code);
    free(p->lines);
    p->code = NULL; p->lines = NULL; p->len = 0;
}

/* source line n (1-based) of text, tabs as spaces, without the comment's end spaces */
static void source_line(const char *text, int n, char *out, int size)
{
    const char *p = text;
    int line = 1, k = 0, col = 0;
    out[0] = 0;
    if (!text || n < 1) return;
    while (*p && line < n) { if (*p == '\n') line++; p++; }
    while (*p == ' ' || *p == '\t') p++;              /* no indent */
    for (; *p && *p != '\n' && *p != '\r' && k < size - 1; p++) {
        if (*p == '\t') { do { out[k++] = ' '; col++; } while ((col & 7) && k < size - 1); }
        else { out[k++] = *p; col++; }
    }
    while (k > 0 && out[k - 1] == ' ') k--;
    out[k] = 0;
}

/* look at the machine: registers, displays, source line */
static void look(KitSimCtl *s)
{
    KitPanel *p = &s->panel;
    KitVmView *v = &p->v;
    unsigned at;
    vm_view(s->vm, v);
    p->sw = *vm_switches(s->vm);
    if (!v->in_rom && s->was_rom) { s->start = v->cycles; s->start_insns = v->insns; s->mine = 0; }
    s->was_rom = v->in_rom;
    if (!v->in_rom) p->seconds = (double)(v->cycles - s->start) / VM_CLOCK;
    v->insns = v->in_rom ? 0 : v->insns - s->start_insns;
    p->line = 0;
    p->line_text[0] = 0;
    at = v->stop >= 0 || v->ended >= 0 ? (unsigned)v->stop_cs * 16 + v->stop_ip : (unsigned)v->cs * 16 + v->ip;
    if (p->have && s->mine && s->prog.lines && at >= KIT_ORG && at < KIT_ORG + (unsigned)s->prog.len &&
        (p->paused || v->stop >= 0 || v->ended >= 0)) {
        p->line = s->prog.lines[at - KIT_ORG];
        if (p->line) source_line(s->source, p->line, p->line_text, sizeof p->line_text);
    }
}

static void forget_program(KitSimCtl *s)
{
    kitui_free_program(&s->prog);
    free(s->source);
    s->source = NULL;
    s->panel.have = 0;
}

void kitsim_open(KitSimCtl *s)
{
    void (*sound)(const short *, int) = s->sound;
    memset(s, 0, sizeof *s);
    s->sound = sound;
    s->panel.speed = 1;
    s->panel.hot = s->held = s->finger = BP_NONE;
    s->ui = 1;
    s->was_rom = 1;
    s->vm = vm_new();
    s->board = board_new();
    if (!s->vm || !s->board) { kitsim_close(s); return; }
    vm_switches(s->vm)->power = 1;
    vm_switched(s->vm);
    look(s);
}

void kitsim_close(KitSimCtl *s)
{
    if (s->vm) vm_free(s->vm);
    board_free(s->board);
    s->vm = NULL;
    s->board = NULL;
    forget_program(s);
}

/* ------------------------------------------------------------------ keys: one finger */
/* The kit needs time for a key: it beeps, writes to the LCD, and looks at the key itself while it is
   down. Fast clicks and fast typing wait here, and a key stays down until the kit has taken it. */
static void no_keys(KitSimCtl *s)
{
    if (s->finger != BP_NONE) vm_key(s->vm, s->finger, 0);
    s->finger = BP_NONE;
    s->queued = 0;
    s->finger_t = 0;
}

static void press(KitSimCtl *s, int key)
{
    if (key >= KK_MON) { vm_key(s->vm, key, 1); return; }        /* wired directly: no waiting */
    if (s->finger == BP_NONE && !s->queued && s->finger_t >= 0) {
        s->finger = key;
        s->finger_t = 0;
        s->finger_up = 0;
        vm_key(s->vm, key, 1);
    } else if (s->queued < (int)sizeof s->queue) s->queue[s->queued++] = (unsigned char)key;
}

static void let_go(KitSimCtl *s, int key)
{
    if (key >= KK_MON) vm_key(s->vm, key, 0);
    else if (key == s->finger) s->finger_up = 1;
}

/* called while the kit runs, every few ms */
static void move_finger(KitSimCtl *s, double dt)
{
    s->finger_t += dt;
    if (s->finger != BP_NONE) {
        int up = s->finger_up || s->queued;
        if (!up || s->finger_t < 0.02 || (vm_key_waiting(s->vm) && s->finger_t < 0.3)) return;
        vm_key(s->vm, s->finger, 0);
        s->finger = BP_NONE;
        s->finger_t = -0.02;                          /* a short pause before the next key */
    } else if (s->finger_t >= 0 && s->queued) {
        int i;
        s->finger = s->queue[0];
        for (i = 1; i < s->queued; i++) s->queue[i - 1] = s->queue[i];
        s->queued--;
        s->finger_t = 0;
        s->finger_up = !((s->typed >> s->finger) & 1) && s->held != s->finger;
        vm_key(s->vm, s->finger, 1);
    }
}

static void put_program(KitSimCtl *s)
{
    no_keys(s);
    vm_load(s->vm, s->prog.code, s->prog.len, KIT_ORG);
    vm_freeze(s->vm, 1);
    s->panel.paused = 1;
    s->typed = 0;
    s->exact = 1;
    s->was_rom = 1;
    look(s);
    s->mine = 1;
    look(s);                                          /* again: now with the source line */
    s->info_due = 1;
}

void kitsim_load(KitSimCtl *s, KitUiProgram *prog, const char *source)
{
    size_t n = source ? strlen(source) : 0;
    if (!s->vm) { kitui_free_program(prog); return; }
    forget_program(s);
    s->prog = *prog;
    prog->code = NULL; prog->lines = NULL; prog->len = 0;
    s->source = (char *)malloc(n + 1);
    if (s->source) { if (n) memcpy(s->source, source, n); s->source[n] = 0; }
    s->panel.have = 1;
    put_program(s);
}

int kitsim_same_source(const KitSimCtl *s, const char *source)
{
    return s->panel.have && s->source && source && strcmp(s->source, source) == 0;
}

/* has the program ended (or is something else going on in the kit)? */
static int over(const KitSimCtl *s)
{
    const KitVmView *v = &s->panel.v;
    return v->stop >= 0 || v->in_rom || v->ended == VM_HLT || !s->panel.sw.power;
}

void kitsim_run(KitSimCtl *s)
{
    if (!s->vm || !s->panel.have) return;
    if (over(s) || !s->panel.paused) put_program(s);
    kitsim_go_on(s);
}

void kitsim_step(KitSimCtl *s)
{
    if (!s->vm || !s->panel.have) return;
    if (over(s)) { put_program(s); return; }          /* first show where it starts */
    if (!s->panel.paused) { kitsim_pause(s); return; }
    vm_step(s->vm);
    s->exact = 1;
    look(s);
    s->info_due = 1;
}

void kitsim_pause(KitSimCtl *s)
{
    if (!s->vm || s->panel.paused || over(s)) return;
    s->panel.paused = 1;
    vm_freeze(s->vm, 1);
    look(s);
    s->info_due = 1;
}

void kitsim_go_on(KitSimCtl *s)
{
    if (!s->vm || !s->panel.paused) return;
    s->panel.paused = 0;
    vm_freeze(s->vm, 0);
    s->exact = 0;
    look(s);                                          /* no line to show any more */
    s->info_due = 1;
}

void kitsim_reset(KitSimCtl *s)
{
    if (!s->vm) return;
    kitsim_go_on(s);
    no_keys(s);
    vm_key(s->vm, KK_RESET, 1);
    vm_key(s->vm, KK_RESET, 0);
    look(s);
    s->info_due = 1;
}

/* ------------------------------------------------------------------ time */
/* brightness as the eye sees it: no flicker from the 30 ms pieces */
static void soften(unsigned char *shown, const unsigned char *now, int n, int exact, int dead)
{
    int i;
    for (i = 0; i < n; i++) {
        int d = (int)now[i] - (int)shown[i], a = d < 0 ? -d : d, end = now[i] == 0 || now[i] == 255;
        if (exact || (end && a < 6)) shown[i] = now[i];
        else if (end || a > dead) shown[i] = (unsigned char)(shown[i] + d * 2 / 3);
    }
}

void kitsim_tick(KitSimCtl *s, double seconds)
{
    unsigned char out[512];
    short pcm[1024];
    int n, cable = vport_in_use();
    if (!s->vm) return;
    if (seconds > 0.25) seconds = 0.25;               /* the window was busy with something else */
    if (seconds < 0) seconds = 0;
    if (!cable) while (vport_next() >= 0) {}
    while (seconds > 0) {
        double t = cable && seconds > 0.002 ? 0.002 : seconds;
        if (t > 0.005 && (s->finger != BP_NONE || s->queued || s->finger_t < 0)) t = 0.005;
        if (cable && vm_serial_waiting(s->vm) == 0) {
            int b = vport_next();
            unsigned char c = (unsigned char)b;
            if (b >= 0) vm_serial_write(s->vm, &c, 1);
        }
        vm_run(s->vm, t, s->panel.speed);
        move_finger(s, t);
        seconds -= t;
    }
    while ((n = vm_serial_read(s->vm, out, sizeof out)) > 0) if (cable) vport_answer(out, n);
    while ((n = vm_audio(s->vm, pcm, 1024)) > 0)
        if (s->sound && s->panel.speed > 0.999 && !s->panel.paused) s->sound(pcm, n);
    look(s);
    s->ticks++;
}

/* ------------------------------------------------------------------ picture */
void kitsim_size(KitSimCtl *s, int w, int h, double ui)
{
    double A = BOARD_W / BOARD_H, bw1, bh2, most, z, zmin = 0.9 * ui;
    s->w = w; s->h = h; s->ui = ui;
    s->info_due = 1;
    memset(&s->at_board, 0, sizeof s->at_board);
    s->at_info.x = s->at_info.y = 0; s->at_info.w = w; s->at_info.h = h;
    s->info_z = 1.7 * ui;
    if (s->big || w < 60 || h < 60) return;
    /* information beside the board ... */
    bw1 = h * A < w - 400 * ui ? h * A : w - 400 * ui;
    /* ... or below it: letters as large as possible, with the registers if the board does not lose much */
    z = w / 600.0;
    if (z > 1.35 * ui) z = 1.35 * ui;
    if (z < zmin) zmin = z = z > 0.8 * ui ? z : 0.8 * ui;
    most = w / A;
    for (bh2 = 0; z >= zmin - 0.001; z -= 0.05 * ui) {
        bh2 = most < h - kitview_low(z, 1) ? most : h - kitview_low(z, 1);
        if (bh2 >= 0.9 * (most < 0.86 * h ? most : 0.86 * h)) break;
        bh2 = 0;
    }
    if (bh2 <= 0) {                                   /* small screen: the board gives up a bit more ... */
        z = zmin;
        bh2 = most < h - kitview_low(z, 1) ? most : h - kitview_low(z, 1);
        if (bh2 < 0.76 * (most < 0.86 * h ? most : 0.86 * h))         /* ... or there are no registers */
            bh2 = most < h - kitview_low(z, 0) ? most : h - kitview_low(z, 0);
    }
    if (bw1 >= bh2 * A) {
        s->at_board.w = (int)bw1; s->at_board.h = (int)(bw1 / A);
        if (s->at_board.h > h) s->at_board.h = h;
        s->at_board.y = (h - s->at_board.h) / 2;
        if (s->at_board.y > 12 * ui) s->at_board.y = (int)(12 * ui);
        s->at_info.x = s->at_board.w; s->at_info.w = w - s->at_board.w;
    } else {
        if (bh2 < 60) bh2 = 60;
        s->info_z = z;
        s->at_board.w = w; s->at_board.h = (int)bh2;
        s->at_info.y = s->at_board.h; s->at_info.h = h - s->at_board.h;
    }
}

static unsigned long hash(unsigned long k, const void *p, size_t n)
{
    const unsigned char *b = (const unsigned char *)p;
    while (n--) k = (k ^ *b++) * 16777619UL & 0xFFFFFFFFUL;
    return k;
}

/* does the information show something else than last time? */
static int info_changed(KitSimCtl *s)
{
    const KitPanel *p = &s->panel;
    const KitVmView *v = &p->v;
    unsigned long k = 2166136261UL;
    int run = kitview_running(p);
    if (run && !s->info_due && s->ticks % 4) return 0;          /* numbers that run: 8 times a second */
#define H(x) k = hash(k, &(x), sizeof(x))
    H(v->ax); H(v->bx); H(v->cx); H(v->dx); H(v->si); H(v->di); H(v->bp); H(v->sp); H(v->cs); H(v->ds); H(v->es); H(v->ss);
    H(v->ip); H(v->flags); H(v->stop); H(v->ended); H(v->what); H(v->in_rom); H(v->p1); H(v->p2); H(v->p3);
    H(v->p1cr); H(v->p2cr); H(v->p3cr); H(v->motor); H(v->dac_v); H(v->adc_v); H(v->busy_lost); H(v->lcd_dots);
    H(p->sw); H(p->have); H(p->paused); H(p->speed); H(p->line); H(p->hot); H(p->keyboard); H(p->cable);
    if (run || p->paused) { H(v->insns); H(p->seconds); }
    if (s->big) { H(v->dm_red); H(v->dm_green); H(v->seg); H(v->led); }
#undef H
    if (!s->info_due && k == s->info_key) return 0;
    s->info_key = k;
    s->info_due = 0;
    return 1;
}

int kitsim_draw(KitSimCtl *s, KitRect *r, int cap, int *info)
{
    KitBoardLook k;
    int n = 0, i;
    const KitVmView *v = &s->panel.v;
    *info = 0;
    if (!s->vm || cap < 2) return 0;
    if (s->at_board.w > 0) {
        soften(s->soft.dm_red, v->dm_red, 64, s->exact, 14);
        soften(s->soft.dm_green, v->dm_green, 64, s->exact, 14);
        soften(s->soft.seg, v->seg, 8, s->exact, 14);
        soften(s->soft.led, v->led, 4, s->exact, 14);
        soften(s->soft.level, v->level, 10, s->exact, 14);
        soften(s->soft.status, v->status, 12, s->exact, 18);
        soften(&s->soft.spk_led, &v->spk_led, 1, s->exact, 14);
        memset(&k, 0, sizeof k);
        k.v = *v;
        memcpy(k.v.dm_red, s->soft.dm_red, 64); memcpy(k.v.dm_green, s->soft.dm_green, 64);
        memcpy(k.v.seg, s->soft.seg, 8); memcpy(k.v.led, s->soft.led, 4);
        memcpy(k.v.level, s->soft.level, 10); memcpy(k.v.status, s->soft.status, 12);
        k.v.spk_led = s->soft.spk_led;
        k.sw = s->panel.sw;
        k.keys = v->keys;
        k.cable = s->panel.cable;
        k.hot = s->panel.hot;
        n = board_draw(s->board, s->at_board.w, s->at_board.h, KV_BACK, &k, r, cap - 1);
        for (i = 0; i < n; i++) { r[i].x += s->at_board.x; r[i].y += s->at_board.y; }
    }
    if (info_changed(s)) { r[n++] = s->at_info; *info = 1; }
    return n;
}

const unsigned *kitsim_board(const KitSimCtl *s, KitRect *at)
{
    *at = s->at_board;
    return s->board && s->at_board.w > 0 ? board_pixels(s->board) : NULL;
}

void kitsim_info(KitSimCtl *s, const KitDraw *d)
{
    const KitRect *a = &s->at_info;
    if (s->w < 60 || s->h < 60) d->rect(d->ctx, 0, 0, s->w, s->h, 0, KV_BACK, KV_NONE);      /* no room */
    else if (s->at_board.w == 0) kitview_draw(d, a->w, a->h, &s->panel);
    else {
        if (a->x > 0 && s->at_board.y > 0) d->rect(d->ctx, 0, 0, s->at_board.w, s->at_board.y, 0, KV_BACK, KV_NONE);
        if (a->x > 0 && s->at_board.y + s->at_board.h < s->h)
            d->rect(d->ctx, 0, s->at_board.y + s->at_board.h, s->at_board.w, s->h - s->at_board.y - s->at_board.h, 0, KV_BACK, KV_NONE);
        kitview_info(d, a->x, a->y, a->w, a->h, s->info_z, a->x > 0, &s->panel);
    }
}

/* ------------------------------------------------------------------ hands */
static int hit(const KitSimCtl *s, int x, int y)
{
    const KitRect *b = &s->at_board;
    if (x < b->x || y < b->y || x >= b->x + b->w || y >= b->y + b->h) return BP_NONE;
    return board_hit(s->board, x - b->x + 0.5, y - b->y + 0.5);
}

static double *knob(KitSwitches *sw, int part, double *range)
{
    *range = part == BP_TH1 ? 100 : 1;
    return part == BP_VR1 ? &sw->vr1 : part == BP_VR2 ? &sw->vr2 : part == BP_TH1 ? &sw->temp : NULL;
}

static void turn(KitSimCtl *s, int part, double v)
{
    double range, *k = knob(vm_switches(s->vm), part, &range);
    if (!k) return;
    *k = v < 0 ? 0 : v > range ? range : v;
    vm_switched(s->vm);
}

int kitsim_mouse_down(KitSimCtl *s, int x, int y)
{
    KitSwitches *sw;
    double range, *k;
    int part;
    if (!s->vm) return 0;
    kitsim_mouse_up(s);
    part = hit(s, x, y);
    if (part == BP_NONE) return 0;
    if (part == BP_SERIAL) return 1;
    sw = vm_switches(s->vm);
    s->info_due = 1;
    if (part < KK_COUNT) {
        if (part == KK_RESET || part == KK_MON) kitsim_go_on(s);
        if (part == KK_RESET) no_keys(s);
        s->held = part;
        press(s, part);
        look(s);
        return 0;
    }
    k = knob(sw, part, &range);
    if (k) { s->held = part; s->drag_x = x; s->drag_y = y; s->drag_v = *k; return 0; }
    switch (part) {
    case BP_POWER:
        kitsim_go_on(s);
        sw->power = !sw->power;
        if (!sw->power) s->panel.have = 0;            /* the RAM forgets */
        s->was_rom = 1;
        break;
    case BP_SPEAKER: sw->speaker = !sw->speaker; break;
    case BP_MODE: sw->pc_mode = !sw->pc_mode; break;
    case BP_P2A: case BP_P2B: case BP_P2C: sw->p2[part - BP_P2A] = !sw->p2[part - BP_P2A]; break;
    case BP_P6: sw->p6_adc = !sw->p6_adc; break;
    case BP_P8: sw->p8 = sw->p8 == 1 ? 2 : sw->p8 == 2 ? 0 : 1; break;
    case BP_DIP1: case BP_DIP2: case BP_DIP3: case BP_DIP4: sw->dip2[part - BP_DIP1] = !sw->dip2[part - BP_DIP1]; break;
    }
    vm_switched(s->vm);
    look(s);
    return 0;
}

void kitsim_mouse_move(KitSimCtl *s, int x, int y)
{
    int part;
    if (!s->vm) return;
    if (s->held >= KK_COUNT) {                        /* turning a knob: right or up = more */
        double range;
        knob(vm_switches(s->vm), s->held, &range);
        turn(s, s->held, s->drag_v + ((x - s->drag_x) - (y - s->drag_y)) / (160 * s->ui) * range);
        s->panel.sw = *vm_switches(s->vm);
        return;
    }
    if (s->held != BP_NONE) return;                   /* a key stays down until the button is let go */
    part = x < 0 ? BP_NONE : hit(s, x, y);
    s->panel.hot = part;
}

void kitsim_mouse_up(KitSimCtl *s)
{
    int part = s->held;
    s->held = BP_NONE;
    if (!s->vm || part == BP_NONE) return;
    if (part < KK_COUNT) { let_go(s, part); look(s); s->info_due = 1; }
}

void kitsim_wheel(KitSimCtl *s, int x, int y, double up)
{
    double range, *k;
    int part = s->vm ? hit(s, x, y) : BP_NONE;
    if (part < KK_COUNT) return;
    k = knob(vm_switches(s->vm), part, &range);
    if (k) { turn(s, part, *k + up * 0.02 * range); s->panel.sw = *vm_switches(s->vm); }
}

int kitsim_can_click(const KitSimCtl *s) { return s->panel.hot != BP_NONE || s->held != BP_NONE; }

int kitsim_key(KitSimCtl *s, int ch, int down)
{
    int key;
    if (!s->vm) return 0;
    if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
    if (ch >= '0' && ch <= '9') key = ch - '0';
    else if (ch >= 'A' && ch <= 'F') key = ch - 'A' + 10;
    else switch (ch) {
        case '+': case '=': case 13: key = KK_PLUS; break;
        case '-': case '_': case 8: key = KK_MINUS; break;
        case ':': case ';': key = KK_COLON; break;
        case 'G': key = KK_GO; break;
        case 'S': key = KK_STP; break;
        case 'R': key = KK_REG; break;
        case 'Q': key = KK_AD; break;
        case 'W': key = KK_DA; break;
        case 'M': key = KK_MON; break;
        default: return 0;
    }
    if (down) {
        if ((s->typed >> key) & 1) return 1;          /* the PC repeats a key that is held */
        if (key == KK_MON) kitsim_go_on(s);
        s->typed |= 1UL << key;
        press(s, key);
    } else {
        if (!((s->typed >> key) & 1)) return 1;
        s->typed &= ~(1UL << key);
        let_go(s, key);
    }
    s->info_due = 1;
    return 1;
}

void kitsim_keyboard(KitSimCtl *s, int on)
{
    int k;
    s->panel.keyboard = on;
    if (!on && s->vm) {                               /* let go of everything */
        for (k = 0; k < KK_COUNT; k++) if ((s->typed >> k) & 1) let_go(s, k);
        s->typed = 0;
    }
}
