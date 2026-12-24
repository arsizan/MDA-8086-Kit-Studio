#!/usr/bin/env python3
"""The virtual kit's monitor against the manual: KIT mode keys and LCD, the single-step table
of chapter 3 (28 steps), register pages, and every serial command of PC mode."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vkit
vkit.build()
fails = 0
def check(what, got, want):
    global fails
    if got != want:
        fails += 1
        print('FAIL', what, '\n   got ', got, '\n   want', want)

# ---------------------------------------------------------------- KIT mode
k = vkit.Kit('kit')
check('title', k.lcd(), ['MDE8086 Kit V9.5', 'Midas2109-5964/5'])
SEG = 'Seg.  0set  data'
def at(seg, off, data): return [SEG, '%s  %s  %s  ' % (seg, off, data)]
# example 1 of the manual
k.key('AD'); check('AD', k.lcd(), at('0000', '1000', 'FF'))
for key, seg in (('F', '000F'), ('0', '00F0'), ('0', '0F00'), ('0', 'F000')):
    k.key(key); check('AD ' + key, k.lcd(), at(seg, '1000', 'FF'))
k.key(':'); check(':', k.lcd(), at('F000', '1000', 'FF'))
k.key('0'); check(': 0', k.lcd(), at('F000', '0000', 'FF'))
# AD + -
k.key('RES'); check('RES', k.lcd(), ['MDE8086 Kit V9.5', 'Midas2109-5964/5'])
k.key('AD'); check('AD', k.lcd(), at('0000', '1000', 'FF'))
k.key('+'); check('AD +', k.lcd(), at('0001', '1000', 'FF'))
k.key('+'); check('AD ++', k.lcd(), at('0002', '1000', 'FF'))
k.key('-'); check('AD -', k.lcd(), at('0001', '1000', 'FF'))
# example 2: AB CD EF 34 at 1000H
k.key('RES AD DA'); check('DA', k.lcd(), at('0000', '1000', 'FF'))
for i, b in enumerate(('AB', 'CD', 'EF', '34')):
    k.key(' '.join(b)); check('data', k.lcd(), at('0000', '100%d' % i, b))
    k.key('+'); check('+', k.lcd(), at('0000', '100%d' % (i + 1), 'FF'))
check('memory', k.peek(0x1000, 5).hex(), 'abcdef34ff')
# registers
k.key('RES REG'); check('REG', k.lcd(), ['AX=0000  BX=0000', 'CX=0000  DX=0000'])
k.key('+'); check('REG +', k.lcd(), ['SP=0540  BP=0000', 'SI=0000  DI=0000'])
k.key('+'); check('REG ++', k.lcd(), ['DS=0000  ES=0000', 'SS=0000  CS=0000'])
k.key('+'); check('REG +++', k.lcd(), ['IP=1000  FL=0000', '=.........      '])
k.key('-'); check('REG -', k.lcd(), ['DS=0000  ES=0000', 'SS=0000  CS=0000'])
k.key('-'); check('REG --', k.lcd(), ['SP=0540  BP=0000', 'SI=0000  DI=0000'])

# chapter 3: the program typed in, then STP and + for every line
PROG = ('B80000 9E 058947 158864 0488 80D433 2D6735 1D0080 2C45 80DC78 B0FF FEC0 FEC8 98 F6D8 B0F0 B311 '
        'F6E3 B800F0 BB3412 F7EB B8F000 B310 F6F3 BAFFFF B8FFFF BB0100 F7FB CC').replace(' ', '')
STEPS = [  # IP, FL, flags, AX, BX, DX as printed in the manual
 ('1003','0100','...t.....','0000','0000','0000'), ('1004','0100','...t.....','0000','0000','0000'),
 ('1007','0100','...t.....','4789','0000','0000'), ('100A','0994','o..ts.ap.','AC11','0000','0000'),
 ('100C','0184','...ts..p.','AC99','0000','0000'), ('100F','0180','...ts....','DF99','0000','0000'),
 ('1012','0180','...ts....','AA32','0000','0000'), ('1015','0100','...t.....','2A32','0000','0000'),
 ('1017','0195','...ts.apc','2AED','0000','0000'), ('101A','0185','...ts..pc','B1ED','0000','0000'),
 ('101C','0185','...ts..pc','B1FF','0000','0000'), ('101E','0155','...t.zapc','B100','0000','0000'),
 ('1020','0195','...ts.apc','B1FF','0000','0000'), ('1021','0195','...ts.apc','FFFF','0000','0000'),
 ('1023','0111','...t..a.c','FF01','0000','0000'), ('1025','0111','...t..a.c','FFF0','0000','0000'),
 ('1027','0111','...t..a.c','FFF0','0011','0000'), ('1029','0905','o..t...pc','0FF0','0011','0000'),
 ('102C','0905','o..t...pc','F000','0011','0000'), ('102F','0905','o..t...pc','F000','1234','0000'),
 ('1031','0985','o..ts..pc','C000','1234','FEDC'), ('1034','0985','o..ts..pc','00F0','1234','FEDC'),
 ('1036','0985','o..ts..pc','00F0','1210','FEDC'), ('1038','0145','...t.z.pc','000F','1210','FEDC'),
 ('103B','0145','...t.z.pc','000F','1210','FFFF'), ('103E','0145','...t.z.pc','FFFF','1210','FFFF'),
 ('1041','0145','...t.z.pc','FFFF','0001','FFFF'), ('1043','0144','...t.z.p.','FFFF','0001','0000')]
k.key('RES AD DA', 20, 40)
for i in range(0, len(PROG), 2): k.key(PROG[i] + ' ' + PROG[i + 1] + ' +', 20, 40)
check('typed program', k.peek(0x1000, len(PROG) // 2).hex().upper(), PROG)
k.key('RES AD'); check('program at 1000', k.lcd(), at('0000', '1000', 'B8'))
for n, (ip, fl, flags, ax, bx, dx) in enumerate(STEPS):
    k.key('STP', 20, 40); check('step %d' % (n + 1), k.lcd(), ['IP=%s  FL=%s' % (ip, fl), '=%s      ' % flags])
    k.key('+', 20, 40); check('step %d +' % (n + 1), k.lcd(), ['AX=%s  BX=%s' % (ax, bx), 'CX=0000  DX=%s' % dx])
# GO from 1000H: runs to INT 3
k.key('RES AD GO'); k.run(50)
check('GO, INT 3', k.lcd(), ['IP=1044  FL=0044', '=.....z.p.      '])
w = k.view(); check('ended', (vkit.STOPS[w.ended], w.stop_ip, w.ax, w.bx, w.dx), ('INT3', 0x1043, 0xFFFF, 1, 0))
# GO with ":" and an address
k.key('AD : 1 0 3 1 GO'); k.run(50)
check('GO 1031', k.lcd(), ['IP=1044  FL=0044', '=.....z.p.      '])
k.key('AD : 1 0 4 1 GO'); k.run(50)            # 0000FFFF / 1 does not fit
check('GO 1041', k.lcd(), ['Divide Error !! ', 'CS:IP=0000:1043 '])
# MON stops an endless loop
k.poke(0x2000, bytes.fromhex('40 EB FD'))
k.key('AD : 2 0 0 0 GO'); k.run(300); check('no change of the LCD while running', k.lcd()[0], SEG)
k.key('MON'); l = k.lcd(); check('MON', l[0][:5], 'IP=20'); k.key('+'); check('AX counts', k.lcd()[0][:8] != 'AX=0000', True)
w = k.view(); check('ended by MON', vkit.STOPS[w.ended], 'MON')
k.key('MON'); check('MON in the monitor changes nothing', k.lcd()[0][:3], 'AX=')
# interrupts nobody set up
k.poke(0x1000, bytes.fromhex('B83412 B300 F6F3 90 90 CC')); k.key('RES AD GO'); k.run(20)
check('divide error', k.lcd(), ['Divide Error !! ', 'CS:IP=0000:1007 ']); check('ended', vkit.STOPS[k.view().ended], 'DIV0')
k.key('+'); check('AX after the divide error', k.lcd()[0], 'AX=1234  BX=0000')
k.poke(0x1000, bytes.fromhex('B83412 BB3472 03C3 CE 90 90 CC')); k.key('RES AD GO'); k.run(20)
check('INTO', k.lcd(), ['Overflow !!     ', 'CS:IP=0000:1009 '])
k.L.vm_guard(k.v, 0); k.poke(0x1000, bytes.fromhex('CD45 CC')); k.key('RES AD GO'); k.run(20)
check('INT 45H', k.lcd(), ['Interrupt 45 !! ', 'CS:IP=0000:1002 '])

# ---------------------------------------------------------------- PC mode
k = vkit.Kit('pc')
check('PC title', k.lcd(), ['Serial monitor !', 'Midas2109-5964/5'])
check('banner', k.rx(), '\r\n** 8086 Monitor 9.5 **\r\n** Midas 2109-9964/5 **\r\n\r\n8086 >')
def cmd(s, ms=1200):
    """send line by line, as a person types: the kit cannot listen while it prints"""
    out, parts = '', s.split('\r')
    for i, p in enumerate(parts):
        last = i == len(parts) - 1
        if p or not last: k.tx(p + ('' if last else '\r')); k.run(ms if i >= len(parts) - 2 else 120); out += k.rx()
    return out
check('Enter', cmd('\r'), '\r\n8086 >')
check('unknown', cmd('X\r'), 'X\r\n   Command Error !!\x07\r\n8086 >')
h = cmd('?\r'); check('help', (h.count('\r\n'), 'Enter Data To Memory' in h, h.endswith('8086 >')), (10, True, True))
check('E', cmd('E 0000:1000\r11\r22\r33\r44\r55\r/\r/\r\r'),
      'E 0000:1000\r\n0000:1000 FF ? 11\r\n0000:1001 FF ? 22\r\n0000:1002 FF ? 33\r\n0000:1003 FF ? 44\r\n'
      '0000:1004 FF ? 55\r\n0000:1005 FF ? /\r\n0000:1004 55 ? /\r\n0000:1003 44 ? \r\n8086 >')
d = cmd('D 0000:1000\r', 1500).split('\r\n')
check('D', (len(d), d[1], d[8][:9]), (10, '0000:1000 11 22 33 44 55 FF FF FF - FF FF FF FF FF FF FF FF  ."3DU...........', '0000:1070'))
check('F', cmd('F 1000 FF 1234\r'), 'F 1000 FF 1234\r\n8086 >')
check('F fills', k.peek(0x1000, 0x101), bytes.fromhex('1234') * 128 + b'\xff')
d = cmd('D 0000:1000 FF\r', 1800).split('\r\n'); check('D FF', (len(d), d[16][:15]), (18, '0000:10F0 12 34'))
d = cmd('D\r', 1500).split('\r\n'); check('D goes on', d[1][:12], '0000:1100 FF')
check('M', cmd('M 1000 100 2000\r'), 'M 1000 100 2000\r\n8086 >'); check('M moved', k.peek(0x2000, 0x101), bytes.fromhex('1234') * 128 + b'\xff')
k.poke(0x3000, bytes(range(32))); cmd('M 3000 20 3008\r'); check('M overlapping', k.peek(0x3008, 32), bytes(range(32)))
R = '   AX=%s   BX=%s   CX=%s   DX=%s\r\n   SP=0540   BP=0000   SI=0000   DI=0000\r\n   DS=0000   ES=0000   SS=0000   CS=0000\r\n   IP=%s   FL=%s   = %s \r\n'
check('R', cmd('R\r'), 'R\r\n' + R % ('0000', '0000', '0000', '0000', '1000', '0000', ' '.join('.' * 9)) + '8086 >')
check('R AX', cmd('R AX\r1234\r4567\r7788\r1111\r\r'), 'R AX\r\nAX=0000 1234\r\nBX=0000 4567\r\nCX=0000 7788\r\nDX=0000 1111\r\nSP=0540 \r\n8086 >')
check('R after', cmd('R\r')[3:], R % ('1234', '4567', '7788', '1111', '1000', '0000', ' '.join('.' * 9)) + '8086 >')
check('L', cmd('L\r'), 'L\r\n\r\n   Down load start !!\r\n')
rec = ':14100000B83412BB7856B90010BA00208BF08BFBBD0030BC08\r\n:0910140000408EDA8ED18EC0CCB2\r\n'
check('L records', cmd(rec), rec)
check('L end', cmd(':00000001FF\r\n'), ':00\r\n   OK Completed !!\r\n\r\n8086 >')
check('loaded', k.peek(0x1000, 29).hex().upper(), 'B83412BB7856B90010BA00208BF08BFBBD0030BC00408EDA8ED18EC0CC')
check('R IP', cmd('R IP\r\r'), 'R IP\r\nIP=1000 \r\n8086 >')
T = ' '.join('...t.....')
check('T', cmd('T\r'), 'T\r\n' + R % ('1234', '4567', '7788', '1111', '1003', '0100', T) + '8086 >')
check('T', cmd('T\r'), 'T\r\n' + R % ('1234', '5678', '7788', '1111', '1006', '0100', T) + '8086 >')
check('T', cmd('T\r'), 'T\r\n' + R % ('1234', '5678', '1000', '1111', '1009', '0100', T) + '8086 >')
check('T', cmd('t\r'), 't\r\n' + R % ('1234', '5678', '1000', '2000', '100C', '0100', T) + '8086 >')
k.key('RES'); k.run(200); k.rx()
k.poke(0x1000, bytes.fromhex('B83412 BB7856 03C3 CC'))
g = cmd('G 0000:1000\r'); check('G', (g[:51], g[-8:], 'AX=68AC   BX=5678   CX=0000   DX=0000' in g, 'IP=1009   FL=0004' in g),
      ('G 0000:1000\r\n\r\nExecute Address = 0000:1000 \r\n\r\n   A', '\r\n8086 >'[-8:], True, True))
check('bad sum', cmd('L\r:0110000000EE\r\n').endswith('   Check Sum Error !!\x07\r\n8086 >'), True)
check('bad data', 'Data Error' in cmd('L\r:01100000XX\r\n'), True)
# the program returns by itself; an endless one is stopped with MON
k.key('RES'); k.run(200); k.rx()
k.poke(0x1000, bytes.fromhex('40 EB FD')); cmd('G 1000\r', 60)
k.key('MON'); k.run(600); check('MON in PC mode', k.rx()[-8:], '\r\n8086 >')
# switch to KIT + RESET: the program stays in the RAM (the way the AUST manual works)
k.set(pc_mode=0); k.key('RES AD'); check('KIT after download', k.lcd()[1], '0000  1000  40  ')
print('monitor: %s' % ('all as in the manual' if not fails else '%d differences' % fails))
sys.exit(fails != 0)
