/* kitcpu.h - the 8086 of the virtual kit.
 *
 * The whole 8086: every documented instruction, the undocumented ones a real 8086 also
 * executes (POP CS, SALC, the 60H-6FH / C0H / C1H / C8H / C9H twins ...), the flags as the real
 * chip leaves them after MUL/DIV/AAA..., HLT, NMI, INTR, the single-step trap, interrupted REP
 * instructions and the one-instruction delay after STI and segment-register loads.
 * Clock counts are those of Intel's tables (+4 for a word at an odd address). */
#ifndef KITCPU_H
#define KITCPU_H

#define F_CF 0x0001
#define F_PF 0x0004
#define F_AF 0x0010
#define F_ZF 0x0040
#define F_SF 0x0080
#define F_TF 0x0100
#define F_IF 0x0200
#define F_DF 0x0400
#define F_OF 0x0800

enum { R_AX, R_CX, R_DX, R_BX, R_SP, R_BP, R_SI, R_DI };
enum { S_ES, S_CS, S_SS, S_DS };

typedef struct Cpu86 {
    unsigned short r[8], s[4], ip, fl;
    unsigned short ip0, cs0;             /* where the instruction being executed starts */
    unsigned long long cyc;              /* clock cycles */
    unsigned long long insns;            /* instructions executed */

    unsigned char *rd[16], *wr[16];      /* 64 KB blocks of the address space, NULL = nothing there */
    unsigned char *written;              /* 64 KB map: byte of block 0 was written (or NULL) */
    void *io;                            /* the board, passed to these functions: */
    unsigned (*in)(void *io, unsigned port);
    void (*out)(void *io, unsigned port, unsigned v);
    int (*inta)(void *io);               /* interrupt acknowledge, returns the vector number */

    int halted;                          /* after HLT, until an interrupt or RESET */
    int nmi;                             /* rising edge on the NMI pin seen */
    int intr;                            /* level of the INTR pin */
    int last_int;                        /* number of the last interrupt taken (set it to -1 yourself) */

    /* what the bus did since cpu86_bus_clear(), by address bits A14-A19 (index 0..63):
       cycles of instruction fetch / waiting, number of data bytes read / written, I/O cycles */
    unsigned long bus_code[64], bus_rd[64], bus_wr[64], bus_in, bus_out, bus_inta;

    /* inside */
    int inhibit;                         /* no interrupt after this instruction */
    int trap;                            /* this instruction was started with TF = 1 */
    int late_fl; unsigned short old_fl;  /* after STI / POPF the next check still sees the old flags */
    int rep_go;                          /* in the middle of a REP string instruction */
    int seg_ovr, repx, mod, reg, rm, ea_seg;
    unsigned ea_off, ea_cyc, ip_prefix;
    unsigned tmpb;                       /* last word read as a memory operand */
} Cpu86;

void cpu86_reset(Cpu86 *c);              /* the RESET pin: CS:IP = FFFF:0000 */
void cpu86_step(Cpu86 *c);               /* take an interrupt, or execute one instruction */
void cpu86_bus_clear(Cpu86 *c);
unsigned cpu86_rb(Cpu86 *c, unsigned seg, unsigned off);     /* look at memory (not counted) */

#endif
