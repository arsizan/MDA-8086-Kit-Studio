/* kitvm.h - the whole MDA-8086 kit as a machine: 8086, 64 KB RAM, monitor ROM, LCD, keypad,
 * three 8255s, 8253, 8259, 8251, speaker, D/A and A/D converter, level meter, dot matrix,
 * 7-segment, LEDs, stepping motor, and every switch, jumper, knob and button of the board.
 * Port addresses, wiring and defaults follow the circuit sheets of the manual (board VER 9.1). */
#ifndef KITVM_H
#define KITVM_H

#define VM_CLOCK 4915200.0               /* CPU clock: 14.7456 MHz crystal / 3 */
#define VM_AUDIO_RATE 22050

typedef struct KitVm KitVm;

/* keys: 00H-17H = the code the keypad gives (manual, "Position code") */
enum {
    KK_COLON = 0x10, KK_STP = 0x11, KK_GO = 0x12, KK_REG = 0x13, KK_MINUS = 0x14, KK_PLUS = 0x15,
    KK_DA = 0x16, KK_AD = 0x17,
    KK_MON = 0x18, KK_RESET = 0x19,      /* these two are wired to NMI and to the reset circuit */
    KK_GATE1 = 0x1A, KK_GATE2 = 0x1B, KK_IR2 = 0x1C,
    KK_COUNT = 0x1D
};

/* what a hand can set on the board */
typedef struct {
    int power;                           /* POWER switch */
    int pc_mode;                         /* SELECT MODE (P1): 1 = PC, 0 = KIT */
    int speaker;                         /* SPEAKER switch */
    int p2[3];                           /* caps on P2: OUT1-CLK2, OUT1-IR0, OUT2-IR1 */
    int p6_adc;                          /* P6: 0 = DOT/CS (dot matrix), 1 = AD/CS (A/D converter) */
    int p8;                              /* P8: 1 = D/A output to the level meter, 2 = to DIP2-1, 0 = no cap */
    int dip2[4];                         /* A/D input: D/A output, thermistor, H1 pin, VR2 */
    double vr1;                          /* LCD contrast, 0..1 */
    double vr2;                          /* voltage knob of the A/D converter, 0..1 */
    double temp;                         /* temperature at the thermistor, degrees C */
    double h1;                           /* voltage put on the H1 pin */
} KitSwitches;

/* why the machine stands still (stop), or how a program ended (ended) */
enum {
    VM_NONE = -1,
    VM_INT3 = 1,         /* INT 3: the monitor has taken over */
    VM_HLT,              /* HLT with interrupts off: only RESET or MON helps */
    VM_DOS,              /* INT 21H, not set up by the program */
    VM_INTR,             /* another INT that the program did not set up */
    VM_BADOP,            /* not an instruction in the 8086 manual */
    VM_NOT8086,          /* an 80186+ or 8087 instruction */
    VM_EMPTY,            /* ran into memory that holds no program */
    VM_ROM,              /* CALL/JMP into the monitor ROM */
    VM_DIV0,             /* divide error, no own handler */
    VM_MON               /* the MON key */
};

typedef struct {
    /* the user program's registers (while the monitor runs: as they were when it took over) */
    unsigned short ax, bx, cx, dx, si, di, bp, sp, cs, ds, es, ss, ip, flags;
    unsigned long long cycles, insns;
    int in_rom;                          /* the monitor is running */
    int stop, ended, what;               /* VM_..., what = INT number or opcode */
    unsigned short stop_cs, stop_ip;

    unsigned char p1[3], p2[3], p3[3];   /* 8255s: CS1 dot matrix, CS2 LEDs/7-seg/DAC, external */
    unsigned char p1cr, p2cr, p3cr;      /* control words, 0 = not set up since RESET */

    /* light, 0..255, averaged over the time since the last vm_view() */
    unsigned char dm_red[64], dm_green[64];      /* row * 8 + column, 0 = top left */
    unsigned char seg[8];                        /* a b c d e f g dp */
    unsigned char led[4];                        /* PB0..PB3 = LED11..LED14 */
    unsigned char level[10];                     /* level meter, 0 = bottom */
    unsigned char status[12];                    /* A14..A19, RD, WR, ROM, RAM, M/IO, INTA */
    unsigned char spk_led;                       /* LED2 */

    unsigned char lcd_dots[2][16][8];            /* 5 dots per row, bit 4 = left; row 7 = cursor line */
    char lcd[2][17];                             /* the same as text */
    int lcd_on;

    double motor;                                /* stepping motor on P10, degrees, clockwise */
    int motor_used;
    double dac_v, adc_v;                         /* D/A output, A/D input in volts */
    unsigned char adc_code;
    int key;                                     /* key held down, or -1 */
    unsigned long keys;                          /* all of them, bit n = KK_ n */
    int busy_lost;                               /* LCD writes that came too early and were lost */
    unsigned long used_out[2], used_in[2];       /* ports 00-3FH the program has written / read (bit n of [n / 32]) */
} KitVmView;

KitVm *vm_new(void);                             /* power off, switches as in the lab */
void vm_free(KitVm *v);
KitSwitches *vm_switches(KitVm *v);              /* change them, then call vm_switched() */
void vm_switched(KitVm *v);
void vm_key(KitVm *v, int key, int down);        /* press or release a key or button */
int vm_key_waiting(KitVm *v);                    /* a key was pressed and no program has taken it yet */

/* Let the kit run for 'seconds' of real time. rate = speed of programs in RAM (1 = as the
   real kit; the monitor ROM always runs at full speed). Returns the stop reason or VM_NONE. */
int vm_run(KitVm *v, double seconds, double rate);
int vm_step(KitVm *v);                           /* one instruction (an interrupt counts as one) */
void vm_freeze(KitVm *v, int on);                /* time stands still; keys wait for the program */

/* Put a program into the RAM and start it as RESET + AD + GO (or L + G) would. */
void vm_load(KitVm *v, const unsigned char *code, int len, unsigned base);
void vm_guard(KitVm *v, int on);                 /* stop with a reason when a program goes wrong (on) */

void vm_view(KitVm *v, KitVmView *w);
unsigned vm_peek(KitVm *v, unsigned addr);       /* one byte of memory */
void vm_poke(KitVm *v, unsigned addr, unsigned val);

/* the RS-232C socket */
int vm_serial_read(KitVm *v, unsigned char *buf, int cap);         /* bytes the kit sent */
int vm_serial_write(KitVm *v, const unsigned char *buf, int n);    /* returns how many were taken */
int vm_serial_waiting(KitVm *v);                 /* bytes on the way to the kit */

/* speaker sound made since the last call, 16 bit mono at VM_AUDIO_RATE */
int vm_audio(KitVm *v, short *pcm, int cap);

#endif
