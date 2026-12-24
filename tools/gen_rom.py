#!/usr/bin/env python3
"""Turn the assembled monitor (KITMON.ABS) into src/kitrom.c.

  1. build tests/asmtest.c with the assembler of this program (see BUILD.md)
  2. asmtest TMPDIR OUTDIR src/rom/KITMON.ASM        -> OUTDIR/KITMON.ABS
  3. python3 tools/gen_rom.py OUTDIR/KITMON.ABS      -> src/kitrom.c
"""
import os, re, sys

BASE = 0x2000                       # ORG of KITMON.ASM; the reset vector jumps there
here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

mem = {}
for line in open(sys.argv[1]):
    line = line.strip()
    if not line.startswith(':'):
        continue
    b = bytes.fromhex(line[1:])
    assert sum(b) & 0xFF == 0, 'check sum'
    if b[3] == 1:
        break
    for i in range(b[0]):
        mem[(b[1] << 8 | b[2]) + i] = b[4 + i]
code = bytes(mem.get(a, 0xFF) for a in range(BASE, max(mem) + 1))
assert len(code) + BASE <= 0x4000, 'the monitor must stay inside F2000H-F3FFFH'

# addresses in the RAM that the C side looks at
src = open(os.path.join(here, 'src', 'rom', 'KITMON.ASM')).read()
def equ(name):
    return int(re.search(r'^%s\s+EQU\s+0?([0-9A-F]+)H' % name, src, re.M).group(1), 16)

with open(os.path.join(here, 'src', 'kitrom.h'), 'w', newline='\n') as f:
    f.write('/* kitrom.h - the monitor of the virtual kit (made by tools/gen_rom.py from rom/KITMON.ASM) */\n'
            '#ifndef KITROM_H\n#define KITROM_H\n\n'
            '#define KIT_ROM_BASE  0x%04X      /* it starts at F000:%04X */\n'
            '#define KIT_ROM_LEN   %d\n'
            '#define KIT_ROM_REGS  0x%04X      /* RAM: AX BX CX DX SP BP SI DI DS ES SS CS IP FL of the program */\n'
            '#define KIT_ROM_WAIT  0x%04X      /* RAM: 1 = the monitor waits for a key or a character */\n\n'
            'extern const unsigned char KIT_ROM[KIT_ROM_LEN];\n\n#endif\n'
            % (BASE, BASE, len(code), equ('REGS'), equ('WAITF')))
with open(os.path.join(here, 'src', 'kitrom.c'), 'w', newline='\n') as f:
    f.write('/* kitrom.c - the monitor of the virtual kit as bytes.\n'
            ' * Made by tools/gen_rom.py from src/rom/KITMON.ASM - do not edit, change the .ASM. */\n'
            '#include "kitrom.h"\n\nconst unsigned char KIT_ROM[KIT_ROM_LEN] = {\n')
    for i in range(0, len(code), 16):
        f.write('    ' + ''.join('0x%02X,' % x for x in code[i:i + 16]) + '\n')
    f.write('};\n')
print('monitor: %d bytes at F000:%04X' % (len(code), BASE))
