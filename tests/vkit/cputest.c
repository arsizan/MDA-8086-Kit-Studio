/* cputest.c - checks src/kitcpu.c against recordings of a real 8086
 * (https://github.com/SingleStepTests/8086, MIT license, files *.MOO.gz).
 *   gcc -O2 -I../../src cputest.c ../../src/kitcpu.c -o cputest
 *   ./cputest [-v] [-c] file.MOO.gz ...      -v: show the differences, -c: compare clock counts */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kitcpu.h"

typedef unsigned char u8;
static u8 *mem, *file;
static size_t len;
static int verbose, clocks;

static unsigned g2(const u8 *p) { return p[0] | p[1] << 8; }
static unsigned g4(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }
static unsigned io_in(void *x, unsigned p) { (void)x; (void)p; return 0xFF; }
static int inta(void *x) { (void)x; return 0x20; }

/* order in the files: ax bx cx dx cs ss ds es sp bp si di ip flags */
static unsigned short *regp(Cpu86 *c, int i)
{
    switch (i) {
    case 0: return &c->r[R_AX]; case 1: return &c->r[R_BX]; case 2: return &c->r[R_CX]; case 3: return &c->r[R_DX];
    case 4: return &c->s[S_CS]; case 5: return &c->s[S_SS]; case 6: return &c->s[S_DS]; case 7: return &c->s[S_ES];
    case 8: return &c->r[R_SP]; case 9: return &c->r[R_BP]; case 10: return &c->r[R_SI]; case 11: return &c->r[R_DI];
    case 12: return &c->ip; default: return &c->fl;
    }
}
static const char *rn[14] = { "ax","bx","cx","dx","cs","ss","ds","es","sp","bp","si","di","ip","fl" };

static int load(const char *fn)
{
    char cmd[600];
    FILE *f;
    size_t cap = 1 << 22, n;
    snprintf(cmd, sizeof cmd, "gzip -dc '%s'", fn);
    f = popen(cmd, "r");
    if (!f) return 0;
    file = realloc(file, cap); len = 0;
    while ((n = fread(file + len, 1, cap - len, f)) > 0) {
        len += n;
        if (len == cap) { cap *= 2; file = realloc(file, cap); }
    }
    pclose(f);
    return len > 8;
}

/* find a chunk inside [p, e) */
static const u8 *chunk(const u8 *p, const u8 *e, const char *id, unsigned *n)
{
    while (p + 8 <= e) {
        *n = g4(p + 4);
        if (!memcmp(p, id, 4)) return p + 8;
        p += 8 + *n;
    }
    return NULL;
}

int main(int argc, char **argv)
{
    int i, files = 0, badfiles = 0;
    long total = 0, failed = 0;
    mem = malloc(0x100000);
    for (i = 1; i < argc; i++) {
        const u8 *p, *e;
        long n = 0, bad = 0;
        double dsum = 0, dabs = 0;
        if (!strcmp(argv[i], "-v")) { verbose = 1; continue; }
        if (!strcmp(argv[i], "-c")) { clocks = 1; continue; }
        if (!load(argv[i])) { printf("cannot read %s\n", argv[i]); continue; }
        files++;
        p = file; e = file + len;
        while (p + 8 <= e) {
            unsigned cl = g4(p + 4), sz, k, m, cnt, cyc, steps, max;
            const u8 *t = p + 12, *te = p + 8 + cl, *q, *r;
            Cpu86 c;
            unsigned exp[14], mask[14], start[14];
            const u8 *fram = NULL, *iram; unsigned nf = 0, ni;
            const u8 *name; unsigned nl;
            int ok = 0, two, irq0 = 0;
            char why[400];
            if (memcmp(p, "TEST", 4)) { p += 8 + cl; continue; }
            p += 8 + cl;
            memset(&c, 0, sizeof c);
            cpu86_reset(&c);
            for (k = 0; k < 16; k++) c.rd[k] = c.wr[k] = mem + k * 0x10000;
            c.in = io_in; c.inta = inta;
            name = chunk(t, te, "NAME", &nl) + 4; nl -= 4;
            two = memchr(name, ';', nl) != NULL;
            q = chunk(t, te, "INIT", &sz);
            r = chunk(q, q + sz, "REGS", &m);
            m = g2(r); r += 2;
            for (k = 0; k < 14; k++) if (m >> k & 1) { *regp(&c, k) = g2(r); r += 2; }
            for (k = 0; k < 14; k++) { start[k] = exp[k] = *regp(&c, k); mask[k] = 0xFFFF; }
            c.fl &= 0x0FD5;
            memset(mem, 0x90, 0x100000);
            iram = chunk(q, q + sz, "RAM ", &ni);
            ni = g4(iram); iram += 4;
            for (k = 0; k < ni; k++) mem[g4(iram + 5 * k)] = iram[5 * k + 4];
            q = chunk(t, te, "FINA", &sz);
            r = chunk(q, q + sz, "REGS", &m);
            m = g2(r); r += 2;
            for (k = 0; k < 14; k++) if (m >> k & 1) { exp[k] = g2(r); r += 2; }
            r = chunk(q, q + sz, "RMSK", &m);
            (void)r;                              /* the undefined flags are compared too */
            fram = chunk(q, q + sz, "RAM ", &nf);
            if (fram) { nf = g4(fram); fram += 4; } else nf = 0;
            q = chunk(t, te, "CYCL", &sz);
            cyc = g4(q);
            for (k = 0; k < cyc; k++) { if (q[4 + 15 * k] & 0x10) c.intr = 1; if (q[4 + 15 * k] & 0x20) c.nmi = 1; }
            irq0 = c.intr || c.nmi || (start[13] & 0x100) || strstr(argv[i], "tin") != NULL;
            c.cyc = 0;
            max = irq0 ? 6 : two ? 2 : 1;
            if (irq0) { c.trap = 0; }
            for (steps = 0; steps < max && !ok; steps++) {
                /* pins that were already high when the instruction started: it runs first */
                if (irq0 && steps == 0) {
                    c.inhibit = 1;
                    cpu86_step(&c);
                    if (c.rep_go) continue;
                } else {
                    do cpu86_step(&c); while (c.rep_go && !irq0);
                }
                if (two && steps == 0) continue;
                why[0] = 0;
                for (k = 0; k < 14; k++) {
                    unsigned v = *regp(&c, k);
                    if (k == 13) v = (v & 0x0FD5) | 0xF002;
                    if ((v ^ exp[k]) & mask[k]) {
                        char b[60];
                        sprintf(b, " %s=%04X want %04X (was %04X)", rn[k], v, exp[k], start[k]);
                        if (strlen(why) < 300) strcat(why, b);
                    }
                }
                for (cnt = 0; cnt < nf; cnt++) {
                    unsigned a = g4(fram + 5 * cnt);
                    if (mem[a] != fram[5 * cnt + 4]) {
                        char b[60];
                        sprintf(b, " [%05X]=%02X want %02X", a, mem[a], fram[5 * cnt + 4]);
                        if (strlen(why) < 300) strcat(why, b);
                    }
                }
                ok = !why[0];
            }
            n++;
            if (!ok) {
                bad++;
                if (verbose && bad <= 5) printf("  %s #%u %.*s:%s\n", argv[i], g4(t - 4), (int)nl, name, why);
            } else { dsum += (double)c.cyc - cyc; dabs += (double)c.cyc > cyc ? (double)c.cyc - cyc : cyc - (double)c.cyc; }
        }
        total += n; failed += bad;
        if (bad) { badfiles++; printf("%s: %ld of %ld differ\n", argv[i], bad, n); }
        if (clocks && n > bad) printf("%s: clocks: mine - real = %+.1f on average (|diff| %.1f)\n", argv[i], dsum / (n - bad), dabs / (n - bad));
    }
    printf("%d files, %ld tests, %ld differ in %d files\n", files, total, failed, badfiles);
    return failed != 0;
}
