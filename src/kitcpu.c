/* kitcpu.c - the 8086 of the virtual kit (see kitcpu.h).
 * Checked against recordings of a real 8086 (SingleStepTests/8086, tests/vkit/cputest.c). */
#include <string.h>
#include "kitcpu.h"

#define FLAGS_USED 0x0FD5        /* the flag bits that exist; the others read as 1 (F002H) or 0 */
#define REP_SLICE  12            /* repetitions of a REP instruction done before looking at interrupts */

static unsigned char parity[256];

static void init_tables(void)
{
    int i, k, ones;
    if (parity[0]) return;
    for (i = 0; i < 256; i++) {
        for (k = 0, ones = 0; k < 8; k++) ones += (i >> k) & 1;
        parity[i] = (unsigned char)!(ones & 1);
    }
}

/* ------------------------------------------------------------------ memory */
#define PHYS(seg, off) ((((unsigned)(seg) << 4) + ((off) & 0xFFFF)) & 0xFFFFF)

unsigned cpu86_rb(Cpu86 *c, unsigned seg, unsigned off)
{
    unsigned a = PHYS(seg, off);
    const unsigned char *p = c->rd[a >> 16];
    return p ? p[a & 0xFFFF] : 0xFF;
}

static unsigned rb(Cpu86 *c, unsigned seg, unsigned off)
{
    unsigned a = PHYS(seg, off);
    const unsigned char *p = c->rd[a >> 16];
    c->bus_rd[a >> 14]++;
    return p ? p[a & 0xFFFF] : 0xFF;
}

static void wb(Cpu86 *c, unsigned seg, unsigned off, unsigned v)
{
    unsigned a = PHYS(seg, off);
    unsigned char *p = c->wr[a >> 16];
    c->bus_wr[a >> 14]++;
    if (!p) return;                      /* ROM, or nothing there */
    p[a & 0xFFFF] = (unsigned char)v;
    if (a < 0x10000 && c->written) c->written[a] = 1;
}

static unsigned rw(Cpu86 *c, unsigned seg, unsigned off)
{
    unsigned v = rb(c, seg, off);
    if (off & 1) c->cyc += 4;            /* a word at an odd address takes two bus cycles */
    return v | (rb(c, seg, off + 1) << 8);
}

static void ww(Cpu86 *c, unsigned seg, unsigned off, unsigned v)
{
    if (off & 1) c->cyc += 4;
    wb(c, seg, off, v & 0xFF);
    wb(c, seg, off + 1, (v >> 8) & 0xFF);
}

static unsigned fetch8(Cpu86 *c)
{
    unsigned a = PHYS(c->s[S_CS], c->ip);
    const unsigned char *p = c->rd[a >> 16];
    c->ip++;
    return p ? p[a & 0xFFFF] : 0xFF;
}
static unsigned fetch16(Cpu86 *c) { unsigned v = fetch8(c); return v | (fetch8(c) << 8); }

static unsigned get8(Cpu86 *c, int r) { return r < 4 ? (c->r[r] & 0xFFu) : (unsigned)(c->r[r - 4] >> 8); }
static void set8(Cpu86 *c, int r, unsigned v)
{
    if (r < 4) c->r[r] = (unsigned short)((c->r[r] & 0xFF00) | (v & 0xFF));
    else c->r[r - 4] = (unsigned short)((c->r[r - 4] & 0x00FF) | ((v & 0xFF) << 8));
}

static void push(Cpu86 *c, unsigned v)
{
    c->r[R_SP] = (unsigned short)(c->r[R_SP] - 2);
    ww(c, c->s[S_SS], c->r[R_SP], v);
}
static unsigned pop(Cpu86 *c)
{
    unsigned v = rw(c, c->s[S_SS], c->r[R_SP]);
    c->r[R_SP] = (unsigned short)(c->r[R_SP] + 2);
    return v;
}

static unsigned io_in(Cpu86 *c, unsigned port)
{
    c->bus_in++;
    return c->in ? (c->in(c->io, port & 0xFFFF) & 0xFF) : 0xFF;
}
static void io_out(Cpu86 *c, unsigned port, unsigned v)
{
    c->bus_out++;
    if (c->out) c->out(c->io, port & 0xFFFF, v & 0xFF);
}

/* ------------------------------------------------------------------ operands */
static void modrm(Cpu86 *c)
{
    unsigned b = fetch8(c), off = 0, cy = 0;
    int seg = S_DS;
    c->mod = (int)(b >> 6); c->reg = (int)((b >> 3) & 7); c->rm = (int)(b & 7);
    if (c->mod == 3) { c->ea_cyc = 0; return; }
    switch (c->rm) {
    case 0: off = c->r[R_BX] + c->r[R_SI]; cy = 7; break;
    case 1: off = c->r[R_BX] + c->r[R_DI]; cy = 8; break;
    case 2: off = c->r[R_BP] + c->r[R_SI]; seg = S_SS; cy = 8; break;
    case 3: off = c->r[R_BP] + c->r[R_DI]; seg = S_SS; cy = 7; break;
    case 4: off = c->r[R_SI]; cy = 5; break;
    case 5: off = c->r[R_DI]; cy = 5; break;
    case 6:
        if (c->mod == 0) { off = fetch16(c); cy = 6; }
        else { off = c->r[R_BP]; seg = S_SS; cy = 5; }
        break;
    default: off = c->r[R_BX]; cy = 5; break;
    }
    if (c->mod == 1) { off += (unsigned)(int)(signed char)fetch8(c); cy += 4; }
    else if (c->mod == 2) { off += fetch16(c); cy += 4; }
    if (c->seg_ovr >= 0) seg = c->seg_ovr;
    c->ea_off = off & 0xFFFF;
    c->ea_seg = seg;
    c->ea_cyc = cy;
}
static unsigned rm8(Cpu86 *c)
{
    if (c->mod == 3) return get8(c, c->rm);
    return c->tmpb = rb(c, c->s[c->ea_seg], c->ea_off);
}
static unsigned rm16(Cpu86 *c)
{
    if (c->mod == 3) return c->r[c->rm];
    return c->tmpb = rw(c, c->s[c->ea_seg], c->ea_off);
}
static void setrm8(Cpu86 *c, unsigned v)
{
    if (c->mod == 3) set8(c, c->rm, v); else wb(c, c->s[c->ea_seg], c->ea_off, v & 0xFF);
}
static void setrm16(Cpu86 *c, unsigned v)
{
    if (c->mod == 3) c->r[c->rm] = (unsigned short)v; else ww(c, c->s[c->ea_seg], c->ea_off, v);
}
static unsigned rmget(Cpu86 *c, int w) { return w ? rm16(c) : rm8(c); }
static void rmset(Cpu86 *c, int w, unsigned v) { if (w) setrm16(c, v); else setrm8(c, v); }
static unsigned regget(Cpu86 *c, int w, int r) { return w ? c->r[r] : get8(c, r); }
static void regset(Cpu86 *c, int w, int r, unsigned v) { if (w) c->r[r] = (unsigned short)v; else set8(c, r, v); }

/* ------------------------------------------------------------------ flags, arithmetic */
static void setf(Cpu86 *c, unsigned f, int on)
{
    if (on) c->fl = (unsigned short)(c->fl | f); else c->fl = (unsigned short)(c->fl & ~f);
}

static void szp(Cpu86 *c, unsigned v, int w)
{
    unsigned f = c->fl & ~(unsigned)(F_SF | F_ZF | F_PF);
    v &= w ? 0xFFFF : 0xFF;
    if (!v) f |= F_ZF;
    if (v & (w ? 0x8000 : 0x80)) f |= F_SF;
    if (parity[v & 0xFF]) f |= F_PF;
    c->fl = (unsigned short)f;
}

/* op: 0 ADD 1 OR 2 ADC 3 SBB 4 AND 5 SUB 6 XOR 7 CMP */
static unsigned alu(Cpu86 *c, int op, unsigned a, unsigned b, int w)
{
    unsigned mask = w ? 0xFFFF : 0xFF, sign = w ? 0x8000 : 0x80, res, cin = c->fl & F_CF;
    unsigned f = c->fl & ~(unsigned)(F_CF | F_AF | F_OF);
    switch (op) {
    case 0: case 2:
        res = a + b + (op == 2 ? cin : 0);
        if (res > mask) f |= F_CF;
        if ((a ^ b ^ res) & 0x10) f |= F_AF;
        if ((a ^ res) & (b ^ res) & sign) f |= F_OF;
        break;
    case 3: case 5: case 7:
        res = a - b - (op == 3 ? cin : 0);
        if (res & (mask + 1)) f |= F_CF;
        if ((a ^ b ^ res) & 0x10) f |= F_AF;
        if ((a ^ b) & (a ^ res) & sign) f |= F_OF;
        break;
    case 1: res = a | b; break;
    case 4: res = a & b; break;
    default: res = a ^ b; break;
    }
    res &= mask;
    c->fl = (unsigned short)f;
    szp(c, res, w);
    return res;
}

static unsigned incdec(Cpu86 *c, unsigned a, int dec, int w)
{
    unsigned mask = w ? 0xFFFF : 0xFF, sign = w ? 0x8000 : 0x80;
    unsigned res = (dec ? a - 1 : a + 1) & mask;
    setf(c, F_AF, dec ? (res & 0xF) == 0xF : (res & 0xF) == 0);
    setf(c, F_OF, dec ? res == sign - 1 : res == sign);
    szp(c, res, w);
    return res;
}

/* op: 0 ROL 1 ROR 2 RCL 3 RCR 4 SHL 5 SHR 6 SETMO (undocumented) 7 SAR; the 8086 uses all 8
   bits of CL and sets the flags again for every bit shifted */
static unsigned shift(Cpu86 *c, int op, unsigned v, unsigned cnt, int w)
{
    unsigned mask = w ? 0xFFFF : 0xFF, msb = w ? 0x8000 : 0x80, top = w ? 15 : 7;
    unsigned cf = c->fl & F_CF, of = 0, af = 0, in;
    if (cnt == 0) return v;
    if (op == 6) {
        setf(c, F_CF | F_OF | F_AF, 0);
        szp(c, mask, w);
        return mask;
    }
    while (cnt--) {
        switch (op) {
        case 0: cf = v >> top; v = ((v << 1) | cf) & mask; of = (v >> top) ^ cf; break;
        case 1: cf = v & 1; v = (v >> 1) | (cf << top); of = ((v >> top) ^ (v >> (top - 1))) & 1; break;
        case 2: in = cf; cf = v >> top; v = ((v << 1) | in) & mask; of = (v >> top) ^ cf; break;
        case 3: in = cf; cf = v & 1; v = (v >> 1) | (in << top); of = ((v >> top) ^ (v >> (top - 1))) & 1; break;
        case 4: cf = v >> top; v = (v << 1) & mask; of = (v >> top) ^ cf; af = v & 0x10; break;
        case 5: of = v >> top; cf = v & 1; v >>= 1; break;
        default: cf = v & 1; v = (v >> 1) | (v & msb); break;
        }
    }
    setf(c, F_CF, (int)cf);
    setf(c, F_OF, (int)of);
    if (op >= 4) { setf(c, F_AF, af != 0); szp(c, v, w); }
    return v;
}

static int cond(Cpu86 *c, unsigned n)
{
    unsigned f = c->fl;
    int cf = !!(f & F_CF), zf = !!(f & F_ZF), sf = !!(f & F_SF), of = !!(f & F_OF), r;
    switch ((n >> 1) & 7) {
    case 0: r = of; break;
    case 1: r = cf; break;
    case 2: r = zf; break;
    case 3: r = cf || zf; break;
    case 4: r = sf; break;
    case 5: r = !!(f & F_PF); break;
    case 6: r = sf != of; break;
    default: r = zf || (sf != of); break;
    }
    return (n & 1) ? !r : r;
}

/* ------------------------------------------------------------------ interrupts */
static void take_int(Cpu86 *c, int n, int clocks)
{
    unsigned ip = rw(c, 0, (unsigned)n * 4), cs = rw(c, 0, (unsigned)n * 4 + 2);   /* the vector first */
    push(c, (c->fl & FLAGS_USED) | 0xF002);
    push(c, c->s[S_CS]);
    push(c, c->ip);
    setf(c, F_IF | F_TF, 0);
    c->ip = (unsigned short)ip;
    c->s[S_CS] = (unsigned short)cs;
    c->cyc += (unsigned)clocks;
    c->rep_go = 0;
    c->last_int = n;
}

/* ------------------------------------------------------------------ MUL, DIV */
static void do_mul(Cpu86 *c, unsigned a, int w, int is_signed)
{
    unsigned long prod;
    unsigned hi, lo, x = w ? c->r[R_AX] : (c->r[R_AX] & 0xFFu), t, i, ones = 0;
    if (is_signed) {
        long sx = w ? (long)(short)x : (long)(signed char)x, sa = w ? (long)(short)a : (long)(signed char)a;
        prod = (unsigned long)(sx * sa);
    } else {
        prod = (unsigned long)x * a;
    }
    if (c->repx) prod = 0UL - prod;             /* 8086: a REP prefix turns the sign round */
    lo = (unsigned)(prod & (w ? 0xFFFF : 0xFF));
    hi = (unsigned)((prod >> (w ? 16 : 8)) & (w ? 0xFFFF : 0xFF));
    if (w) { c->r[R_AX] = (unsigned short)lo; c->r[R_DX] = (unsigned short)hi; }
    else c->r[R_AX] = (unsigned short)((hi << 8) | lo);
    /* the flags come from adding the sign of the low half to the high half (MUL: adding 0) */
    t = is_signed ? hi + (lo >> (w ? 15 : 7)) : hi;
    setf(c, F_AF, ((hi ^ t) & 0x10) != 0);
    t &= w ? 0xFFFF : 0xFF;
    szp(c, t, w);
    setf(c, F_CF | F_OF, t != 0);
    for (i = 0; i < (w ? 16u : 8u); i++) ones += (x >> i) & 1;
    c->cyc += (is_signed ? (w ? 132 : 84) : (w ? 118 : 70)) + ones;
}

/* returns 0 if the divide error interrupt was taken */
static int do_div(Cpu86 *c, unsigned dv, int w, int is_signed)
{
    unsigned long n = w ? (((unsigned long)c->r[R_DX] << 16) | c->r[R_AX]) : c->r[R_AX];
    unsigned radix_bits = w ? 16 : 8, mask = w ? 0xFFFF : 0xFF, sign = w ? 0x8000 : 0x80;
    unsigned rem, q = 0, lhs;
    int nneg = 0, dneg = 0, i;
    if (is_signed) {
        nneg = (int)((n >> (2 * radix_bits - 1)) & 1);
        dneg = (dv & sign) != 0;
        if (nneg) n = (0UL - n) & (w ? 0xFFFFFFFFUL : 0xFFFFUL);
        if (dneg) dv = (0u - dv) & mask;
    }
    rem = (unsigned)(n >> radix_bits);
    lhs = rem;
    if (rem >= dv) {                            /* by zero, or the result is too big */
        alu(c, 7, lhs, dv, w);
        take_int(c, 0, 51 + (is_signed ? 25 : 16));
        return 0;
    }
    for (i = (int)radix_bits - 1; i >= 0; i--) {
        unsigned long trial = 2UL * rem + ((n >> i) & 1);
        if (trial <= mask) lhs = (unsigned)trial;
        q <<= 1;
        if (trial >= dv) { rem = (unsigned)(trial - dv); q |= 1; } else rem = (unsigned)trial;
    }
    alu(c, 7, lhs, dv, w);                      /* the flags of the last compare */
    setf(c, F_CF, q < sign);
    if (is_signed) {
        if (q >= sign) { take_int(c, 0, w ? 215 : 145); return 0; }
        setf(c, F_CF | F_OF, 0);
        if (nneg ^ dneg ^ (c->repx != 0)) q = (0u - q) & mask;
        if (nneg) rem = (0u - rem) & mask;
    }
    if (w) { c->r[R_AX] = (unsigned short)q; c->r[R_DX] = (unsigned short)rem; }
    else c->r[R_AX] = (unsigned short)((rem << 8) | q);
    c->cyc += is_signed ? (w ? 178 : 111) : (w ? 153 : 85);
    return 1;
}

/* ------------------------------------------------------------------ string instructions */
static void string_once(Cpu86 *c, unsigned op)
{
    int w = (int)(op & 1);
    int d = (c->fl & F_DF) ? (w ? -2 : -1) : (w ? 2 : 1);
    unsigned ss = c->s[c->seg_ovr >= 0 ? c->seg_ovr : S_DS], es = c->s[S_ES];
    unsigned si = c->r[R_SI], di = c->r[R_DI], a, b;
    switch (op & 0xFE) {
    case 0xA4:      /* MOVS */
        if (w) ww(c, es, di, rw(c, ss, si)); else wb(c, es, di, rb(c, ss, si));
        c->r[R_SI] = (unsigned short)(si + (unsigned)d); c->r[R_DI] = (unsigned short)(di + (unsigned)d);
        break;
    case 0xA6:      /* CMPS */
        a = w ? rw(c, ss, si) : rb(c, ss, si);
        b = w ? rw(c, es, di) : rb(c, es, di);
        alu(c, 7, a, b, w);
        c->r[R_SI] = (unsigned short)(si + (unsigned)d); c->r[R_DI] = (unsigned short)(di + (unsigned)d);
        break;
    case 0xAA:      /* STOS */
        if (w) ww(c, es, di, c->r[R_AX]); else wb(c, es, di, c->r[R_AX] & 0xFF);
        c->r[R_DI] = (unsigned short)(di + (unsigned)d);
        break;
    case 0xAC:      /* LODS */
        if (w) c->r[R_AX] = (unsigned short)rw(c, ss, si); else set8(c, 0, rb(c, ss, si));
        c->r[R_SI] = (unsigned short)(si + (unsigned)d);
        break;
    default:        /* SCAS */
        b = w ? rw(c, es, di) : rb(c, es, di);
        alu(c, 7, w ? c->r[R_AX] : (c->r[R_AX] & 0xFFu), b, w);
        c->r[R_DI] = (unsigned short)(di + (unsigned)d);
        break;
    }
}

static void string_op(Cpu86 *c, unsigned op)
{
    /* clocks:              MOVS CMPS STOS LODS SCAS */
    static const unsigned char once[5] = { 18, 22, 11, 12, 15 };
    static const unsigned char each[5] = { 17, 22, 10, 13, 15 };
    int k, n = 0, cmp;
    switch (op & 0xFE) {
    case 0xA4: k = 0; break;
    case 0xA6: k = 1; break;
    case 0xAA: k = 2; break;
    case 0xAC: k = 3; break;
    default:   k = 4; break;
    }
    if (!c->repx) {
        string_once(c, op);
        c->cyc += once[k];
        return;
    }
    cmp = (k == 1 || k == 4);
    if (!c->rep_go) c->cyc += 9;
    c->rep_go = 0;
    while (c->r[R_CX]) {
        string_once(c, op);
        c->r[R_CX]--;
        c->cyc += each[k];
        if (cmp && ((c->repx == 0xF3) != !!(c->fl & F_ZF))) break;
        /* the 8086 looks for interrupts after every repetition (also after the last one: it
           then comes back to the instruction with CX = 0); a single-step trap counts too */
        if (c->nmi || c->trap || (c->intr && (c->fl & F_IF)) || (++n == REP_SLICE && c->r[R_CX])) {
            c->rep_go = 1;
            c->ip = c->ip0;
            return;
        }
    }
}

/* ------------------------------------------------------------------ one instruction */
static void execute(Cpu86 *c)
{
    unsigned op, a, b, t;
    int w, aop;

    c->ip0 = c->ip;
    c->cs0 = c->s[S_CS];
    c->ip_prefix = c->ip;
    c->seg_ovr = -1;
    c->repx = 0;
    for (;;) {
        unsigned at = c->ip;
        op = fetch8(c);
        if ((op & 0xE7) == 0x26) c->seg_ovr = (int)((op >> 3) & 3);
        else if (op == 0xF2 || op == 0xF3) c->repx = (int)op;
        else if (op != 0xF0 && op != 0xF1) break;            /* F1 = LOCK too */
        c->ip_prefix = at;
        if (!c->rep_go) c->cyc += 2;
    }
    if (!c->rep_go) c->insns++;
    w = (int)(op & 1);

    if (op < 0x40 && (op & 7) < 6) {        /* ALU r/m,reg  reg,r/m  acc,imm */
        aop = (int)(op >> 3);
        if ((op & 7) < 4) {
            modrm(c);
            if (op & 2) {
                b = rmget(c, w); a = regget(c, w, c->reg);
                t = alu(c, aop, a, b, w);
                if (aop != 7) regset(c, w, c->reg, t);
                c->cyc += c->mod == 3 ? 3 : 9 + c->ea_cyc;
            } else {
                a = rmget(c, w); b = regget(c, w, c->reg);
                t = alu(c, aop, a, b, w);
                if (aop != 7) rmset(c, w, t);
                c->cyc += c->mod == 3 ? 3 : (aop == 7 ? 9 : 16) + c->ea_cyc;
            }
        } else {
            b = w ? fetch16(c) : fetch8(c);
            a = regget(c, w, 0);
            t = alu(c, aop, a, b, w);
            if (aop != 7) regset(c, w, 0, t);
            c->cyc += 4;
        }
        return;
    }

    switch (op) {
    case 0x06: case 0x0E: case 0x16: case 0x1E:
        push(c, c->s[(op >> 3) & 3]); c->cyc += 10; break;
    case 0x07: case 0x0F: case 0x17: case 0x1F:              /* 0F = POP CS */
        c->s[(op >> 3) & 3] = (unsigned short)pop(c); c->cyc += 8; c->inhibit = 1; break;
    case 0x27: case 0x2F: {                                  /* DAA, DAS */
        unsigned al = c->r[R_AX] & 0xFF, r = al, add = 0, af = c->fl & F_AF, cf = c->fl & F_CF;
        unsigned lim = af ? 0x9F : 0x99;
        if ((al & 0xF) > 9 || af) { add = 6; setf(c, F_AF, 1); } else setf(c, F_AF, 0);
        if (al > lim || cf) { add += 0x60; setf(c, F_CF, 1); } else setf(c, F_CF, 0);
        if (op == 0x27) { r = (al + add) & 0xFF; setf(c, F_OF, (~al & r & 0x80) != 0); }
        else { r = (al - add) & 0xFF; setf(c, F_OF, (al & ~r & 0x80) != 0); }
        set8(c, 0, r); szp(c, r, 0); c->cyc += 4; break;
    }
    case 0x37: case 0x3F: {                                  /* AAA, AAS */
        unsigned al = c->r[R_AX] & 0xFF, ah = c->r[R_AX] >> 8, r = al;
        int adj = (al & 0xF) > 9 || (c->fl & F_AF);
        if (op == 0x37) { if (adj) { r = al + 6; ah++; } setf(c, F_OF, (~al & r & 0x80) != 0); }
        else { if (adj) { r = al - 6; ah--; } setf(c, F_OF, (al & ~r & 0x80) != 0); }
        szp(c, r, 0);
        setf(c, F_AF | F_CF, adj);
        c->r[R_AX] = (unsigned short)(((ah & 0xFF) << 8) | (r & 0x0F));
        c->cyc += 8; break;
    }
    case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
    case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F:
        c->r[op & 7] = (unsigned short)incdec(c, c->r[op & 7], op >= 0x48, 1); c->cyc += 2; break;
    case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
        push(c, op == 0x54 ? (c->r[R_SP] - 2u) & 0xFFFF : c->r[op & 7]);   /* 8086: SP after the push */
        c->cyc += 10; break;
    case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
        t = pop(c); c->r[op & 7] = (unsigned short)t; c->cyc += 8; break;
    case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66: case 0x67:
    case 0x68: case 0x69: case 0x6A: case 0x6B: case 0x6C: case 0x6D: case 0x6E: case 0x6F:
    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
    case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: {
        int d = (signed char)fetch8(c);                      /* the 8086 takes 6xH for 7xH */
        if (cond(c, op & 15)) { c->ip = (unsigned short)(c->ip + d); c->cyc += 16; }
        else c->cyc += 4;
        break;
    }
    case 0x80: case 0x81: case 0x82: case 0x83:
        modrm(c);
        a = rmget(c, w);
        if (op == 0x83) b = (unsigned)(int)(signed char)fetch8(c) & 0xFFFF;
        else b = w ? fetch16(c) : fetch8(c);
        t = alu(c, c->reg, a, b, w);
        if (c->reg != 7) rmset(c, w, t);
        c->cyc += c->mod == 3 ? 4 : (c->reg == 7 ? 11 : 17) + c->ea_cyc;
        break;
    case 0x84: case 0x85:
        modrm(c);
        alu(c, 4, rmget(c, w), regget(c, w, c->reg), w);
        c->cyc += c->mod == 3 ? 3 : 9 + c->ea_cyc;
        break;
    case 0x86: case 0x87:
        modrm(c);
        a = rmget(c, w); b = regget(c, w, c->reg);
        rmset(c, w, b); regset(c, w, c->reg, a);
        c->cyc += c->mod == 3 ? 4 : 17 + c->ea_cyc;
        break;
    case 0x88: case 0x89:
        modrm(c);
        rmset(c, w, regget(c, w, c->reg));
        c->cyc += c->mod == 3 ? 2 : 9 + c->ea_cyc;
        break;
    case 0x8A: case 0x8B:
        modrm(c);
        regset(c, w, c->reg, rmget(c, w));
        c->cyc += c->mod == 3 ? 2 : 8 + c->ea_cyc;
        break;
    case 0x8C:
        modrm(c);
        setrm16(c, c->s[c->reg & 3]);
        c->cyc += c->mod == 3 ? 2 : 9 + c->ea_cyc;
        break;
    case 0x8D:
        modrm(c);
        c->r[c->reg] = (unsigned short)c->ea_off;            /* register form: the last address used */
        c->cyc += 2 + c->ea_cyc;
        break;
    case 0x8E:
        modrm(c);
        c->s[c->reg & 3] = (unsigned short)rm16(c);
        c->cyc += c->mod == 3 ? 2 : 8 + c->ea_cyc;
        c->inhibit = 1;
        break;
    case 0x8F:
        t = c->r[R_SP];
        c->r[R_SP] = (unsigned short)(t + 2);
        modrm(c);
        setrm16(c, rw(c, c->s[S_SS], t));
        c->cyc += c->mod == 3 ? 8 : 17 + c->ea_cyc;
        break;
    case 0x90: c->cyc += 3; break;
    case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97:
        t = c->r[R_AX]; c->r[R_AX] = c->r[op & 7]; c->r[op & 7] = (unsigned short)t; c->cyc += 3; break;
    case 0x98: c->r[R_AX] = (unsigned short)(int)(signed char)(c->r[R_AX] & 0xFF); c->cyc += 2; break;
    case 0x99: c->r[R_DX] = (c->r[R_AX] & 0x8000) ? 0xFFFF : 0; c->cyc += 5; break;
    case 0x9A:
        a = fetch16(c); b = fetch16(c);
        push(c, c->s[S_CS]); push(c, c->ip);
        c->s[S_CS] = (unsigned short)b; c->ip = (unsigned short)a; c->cyc += 30; break;
    case 0x9B: c->cyc += 4; break;                           /* WAIT: the TEST pin is grounded */
    case 0x9C: push(c, (c->fl & FLAGS_USED) | 0xF002); c->cyc += 10; break;
    case 0x9D:
        t = pop(c) & FLAGS_USED;
        c->old_fl = c->fl; c->late_fl = 1;                   /* too late for the next check */
        c->fl = (unsigned short)t; c->cyc += 8; break;
    case 0x9E: c->fl = (unsigned short)((c->fl & 0xFF00) | ((c->r[R_AX] >> 8) & 0xD5)); c->cyc += 4; break;
    case 0x9F: set8(c, 4, (c->fl & 0xD5) | 0x02); c->cyc += 2; break;
    case 0xA0: case 0xA1: case 0xA2: case 0xA3: {
        unsigned off = fetch16(c), seg = c->s[c->seg_ovr >= 0 ? c->seg_ovr : S_DS];
        if (op < 0xA2) regset(c, w, 0, w ? rw(c, seg, off) : rb(c, seg, off));
        else if (w) ww(c, seg, off, c->r[R_AX]);
        else wb(c, seg, off, c->r[R_AX] & 0xFF);
        c->cyc += op < 0xA2 ? 10 : 11; break;
    }
    case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xAA: case 0xAB:
    case 0xAC: case 0xAD: case 0xAE: case 0xAF:
        string_op(c, op); break;
    case 0xA8: alu(c, 4, c->r[R_AX] & 0xFF, fetch8(c), 0); c->cyc += 4; break;
    case 0xA9: alu(c, 4, c->r[R_AX], fetch16(c), 1); c->cyc += 4; break;
    case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7:
        set8(c, (int)(op & 7), fetch8(c)); c->cyc += 4; break;
    case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
        c->r[op & 7] = (unsigned short)fetch16(c); c->cyc += 4; break;
    case 0xC0: case 0xC1: case 0xC2: case 0xC3:              /* C0, C1: the same as C2, C3 */
        t = w ? 0 : fetch16(c);
        c->ip = (unsigned short)pop(c);
        c->r[R_SP] = (unsigned short)(c->r[R_SP] + t);
        c->cyc += w ? 16 : 21; break;
    case 0xC4: case 0xC5:
        modrm(c);
        a = c->mod == 3 ? c->tmpb : rm16(c);
        b = rw(c, c->s[c->ea_seg], c->ea_off + 2);
        c->r[c->reg] = (unsigned short)a;
        c->s[op == 0xC4 ? S_ES : S_DS] = (unsigned short)b;
        c->cyc += 16 + c->ea_cyc; break;
    case 0xC6: case 0xC7:
        modrm(c);
        t = w ? fetch16(c) : fetch8(c);
        rmset(c, w, t);
        c->cyc += c->mod == 3 ? 4 : 10 + c->ea_cyc; break;
    case 0xC8: case 0xC9: case 0xCA: case 0xCB:              /* C8, C9: the same as CA, CB */
        t = w ? 0 : fetch16(c);
        c->ip = (unsigned short)pop(c);
        c->s[S_CS] = (unsigned short)pop(c);
        c->r[R_SP] = (unsigned short)(c->r[R_SP] + t);
        c->cyc += w ? 26 : 28; break;
    case 0xCC: take_int(c, 3, 52); break;
    case 0xCD: t = fetch8(c); take_int(c, (int)t, 52); break;
    case 0xCE: if (c->fl & F_OF) take_int(c, 4, 53); else c->cyc += 4; break;
    case 0xCF:
        c->ip = (unsigned short)pop(c);
        c->s[S_CS] = (unsigned short)pop(c);
        c->fl = (unsigned short)(pop(c) & FLAGS_USED);
        c->cyc += 32; break;
    case 0xD0: case 0xD1: case 0xD2: case 0xD3: {
        unsigned cnt = (op & 2) ? (c->r[R_CX] & 0xFFu) : 1;
        modrm(c);
        a = rmget(c, w);
        rmset(c, w, shift(c, c->reg, a, cnt, w));
        if (op & 2) c->cyc += (c->mod == 3 ? 8 : 20 + c->ea_cyc) + 4 * cnt;
        else c->cyc += c->mod == 3 ? 2 : 15 + c->ea_cyc;
        break;
    }
    case 0xD4: {                                             /* AAM */
        unsigned base = fetch8(c), al = c->r[R_AX] & 0xFF;
        if (!base) { alu(c, 7, 0, 0, 0); take_int(c, 0, 67); break; }
        c->r[R_AX] = (unsigned short)(((al / base) << 8) | (al % base));
        szp(c, al % base, 0);
        setf(c, F_CF | F_OF | F_AF, 0);
        c->cyc += 77; break;
    }
    case 0xD5: {                                             /* AAD */
        unsigned base = fetch8(c), al = c->r[R_AX] & 0xFF, ah = c->r[R_AX] >> 8;
        c->r[R_AX] = (unsigned short)alu(c, 0, al, (ah * base) & 0xFF, 0);
        c->cyc += 60; break;
    }
    case 0xD6: set8(c, 0, (c->fl & F_CF) ? 0xFF : 0); c->cyc += 4; break;      /* SALC */
    case 0xD7:                                               /* XLAT */
        set8(c, 0, rb(c, c->s[c->seg_ovr >= 0 ? c->seg_ovr : S_DS], c->r[R_BX] + (c->r[R_AX] & 0xFFu)));
        c->cyc += 11; break;
    case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
        modrm(c);                                            /* ESC: no 8087 on the kit */
        if (c->mod != 3) rm16(c);
        c->cyc += c->mod == 3 ? 2 : 8 + c->ea_cyc; break;
    case 0xE0: case 0xE1: case 0xE2: case 0xE3: {
        int d = (signed char)fetch8(c), jump;
        if (op == 0xE3) { jump = c->r[R_CX] == 0; c->cyc += jump ? 18 : 6; }
        else {
            c->r[R_CX]--;
            jump = c->r[R_CX] != 0;
            if (op == 0xE0) { jump = jump && !(c->fl & F_ZF); c->cyc += jump ? 19 : 5; }
            else if (op == 0xE1) { jump = jump && (c->fl & F_ZF); c->cyc += jump ? 18 : 6; }
            else c->cyc += jump ? 17 : 5;
        }
        if (jump) c->ip = (unsigned short)(c->ip + d);
        break;
    }
    case 0xE4: case 0xE5: case 0xEC: case 0xED:
        t = op < 0xE8 ? fetch8(c) : c->r[R_DX];
        c->cyc += op < 0xE8 ? 10 : 8;
        a = io_in(c, t);
        if (w) { if (t & 1) c->cyc += 4; a |= io_in(c, t + 1) << 8; }
        regset(c, w, 0, a);
        break;
    case 0xE6: case 0xE7: case 0xEE: case 0xEF:
        t = op < 0xE8 ? fetch8(c) : c->r[R_DX];
        c->cyc += op < 0xE8 ? 11 : 9;
        io_out(c, t, c->r[R_AX] & 0xFF);
        if (w) { if (t & 1) c->cyc += 4; io_out(c, t + 1, c->r[R_AX] >> 8); }
        break;
    case 0xE8:
        t = fetch16(c);
        push(c, c->ip);
        c->ip = (unsigned short)(c->ip + t); c->cyc += 18; break;
    case 0xE9: t = fetch16(c); c->ip = (unsigned short)(c->ip + t); c->cyc += 16; break;
    case 0xEA:
        a = fetch16(c); b = fetch16(c);
        c->ip = (unsigned short)a; c->s[S_CS] = (unsigned short)b; c->cyc += 16; break;
    case 0xEB: { int d = (signed char)fetch8(c); c->ip = (unsigned short)(c->ip + d); c->cyc += 15; break; }
    case 0xF4: c->halted = 1; c->cyc += 2; break;
    case 0xF5: c->fl ^= F_CF; c->cyc += 2; break;
    case 0xF6: case 0xF7:
        modrm(c);
        a = rmget(c, w);
        switch (c->reg) {
        case 0: case 1:                                      /* TEST; /1 is a twin */
            b = w ? fetch16(c) : fetch8(c);
            alu(c, 4, a, b, w);
            c->cyc += c->mod == 3 ? 5 : 11 + c->ea_cyc; break;
        case 2:
            rmset(c, w, ~a & (w ? 0xFFFF : 0xFF));
            c->cyc += c->mod == 3 ? 3 : 16 + c->ea_cyc; break;
        case 3:
            rmset(c, w, alu(c, 5, 0, a, w));
            c->cyc += c->mod == 3 ? 3 : 16 + c->ea_cyc; break;
        case 4: case 5:
            do_mul(c, a, w, c->reg == 5);
            if (c->mod != 3) c->cyc += 6 + c->ea_cyc;
            break;
        default:
            if (do_div(c, a, w, c->reg == 7) && c->mod != 3) c->cyc += 6 + c->ea_cyc;
            break;
        }
        break;
    case 0xF8: setf(c, F_CF, 0); c->cyc += 2; break;
    case 0xF9: setf(c, F_CF, 1); c->cyc += 2; break;
    case 0xFA: setf(c, F_IF, 0); c->cyc += 2; break;
    case 0xFB: c->old_fl = c->fl; c->late_fl = 1; setf(c, F_IF, 1); c->cyc += 2; break;
    case 0xFC: setf(c, F_DF, 0); c->cyc += 2; break;
    case 0xFD: setf(c, F_DF, 1); c->cyc += 2; break;
    default:                                                 /* FE, FF */
        modrm(c);
        switch (c->reg) {
        case 0: case 1:
            rmset(c, w, incdec(c, rmget(c, w), c->reg == 1, w));
            c->cyc += c->mod == 3 ? (w ? 2 : 3) : 15 + c->ea_cyc; break;
        case 2:
            t = rmget(c, w); push(c, c->ip); c->ip = (unsigned short)t;
            c->cyc += c->mod == 3 ? 16 : 21 + c->ea_cyc; break;
        case 3: case 5:
            a = c->mod == 3 ? c->tmpb : rmget(c, w);
            b = w ? rw(c, c->s[c->ea_seg], c->ea_off + 2) : (rb(c, c->s[c->ea_seg], c->ea_off + 2) | 0xFF00);
            if (c->reg == 3) { push(c, c->s[S_CS]); push(c, c->ip); }
            c->ip = (unsigned short)a; c->s[S_CS] = (unsigned short)b;
            c->cyc += (c->reg == 3 ? 37 : 24) + c->ea_cyc; break;
        case 4:
            c->ip = (unsigned short)rmget(c, w);
            c->cyc += c->mod == 3 ? 11 : 18 + c->ea_cyc; break;
        default:                                             /* 6, and 7 = the same */
            t = rmget(c, w);
            if (w && c->mod == 3 && c->rm == R_SP) t = (t - 2) & 0xFFFF;
            push(c, t);
            c->cyc += c->mod == 3 ? 11 : 16 + c->ea_cyc; break;
        }
        break;
    }
}

void cpu86_step(Cpu86 *c)
{
    unsigned long long t0 = c->cyc;
    unsigned at = PHYS(c->s[S_CS], c->ip) >> 14;
    unsigned fl = c->late_fl ? c->old_fl : c->fl;       /* the flags the interrupt logic sees now */
    int inhibit = c->inhibit, trap = c->trap;

    c->inhibit = c->late_fl = 0;
    if (!inhibit) {
        if (c->nmi || (c->intr && (fl & F_IF))) {
            if (c->rep_go) c->ip = (unsigned short)c->ip_prefix;   /* back to the last prefix only */
            c->halted = 0;
            c->trap = trap || (fl & F_TF);              /* a single-step trap comes right after it */
            if (c->nmi) { c->nmi = 0; take_int(c, 2, 50); }
            else {
                int n = c->inta ? c->inta(c->io) : 0xFF;
                c->bus_inta += 2;
                take_int(c, n & 0xFF, 61);
            }
            c->bus_code[at] += (unsigned long)(c->cyc - t0);
            return;
        }
        if (trap && !c->halted) {
            if (c->rep_go) c->ip = (unsigned short)c->ip_prefix;
            c->trap = 0;
            take_int(c, 1, 50);
            c->bus_code[at] += (unsigned long)(c->cyc - t0);
            return;
        }
    }
    if (c->halted) { c->cyc += 4; c->bus_code[at] += 4; return; }
    if (!c->rep_go) c->trap = (inhibit && trap) || (fl & F_TF);
    execute(c);
    c->bus_code[at] += (unsigned long)(c->cyc - t0);
}

void cpu86_reset(Cpu86 *c)
{
    init_tables();
    c->s[S_CS] = 0xFFFF;
    c->s[S_DS] = c->s[S_ES] = c->s[S_SS] = 0;
    c->ip = 0;
    c->fl = 0;
    c->halted = c->nmi = c->intr = 0;
    c->inhibit = c->trap = c->late_fl = c->rep_go = 0;
    c->seg_ovr = -1;
    c->cyc += 7;
}

void cpu86_bus_clear(Cpu86 *c)
{
    memset(c->bus_code, 0, sizeof c->bus_code);
    memset(c->bus_rd, 0, sizeof c->bus_rd);
    memset(c->bus_wr, 0, sizeof c->bus_wr);
    c->bus_in = c->bus_out = c->bus_inta = 0;
}
