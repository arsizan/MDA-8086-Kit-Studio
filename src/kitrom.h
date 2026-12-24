/* kitrom.h - the monitor of the virtual kit (made by tools/gen_rom.py from rom/KITMON.ASM) */
#ifndef KITROM_H
#define KITROM_H

#define KIT_ROM_BASE  0x2000      /* it starts at F000:2000 */
#define KIT_ROM_LEN   3913
#define KIT_ROM_REGS  0x0F80      /* RAM: AX BX CX DX SP BP SI DI DS ES SS CS IP FL of the program */
#define KIT_ROM_WAIT  0x0E50      /* RAM: 1 = the monitor waits for a key or a character */

extern const unsigned char KIT_ROM[KIT_ROM_LEN];

#endif
