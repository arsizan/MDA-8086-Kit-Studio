#!/usr/bin/env python3
"""The built-in examples on the virtual kit: does each one do what its first line says?
usage: test_examples.py FOLDER_WITH_ABS   (made with asmtest from src/builtin/EX*.ASM)"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vkit
vkit.build()
D = sys.argv[1]
bad = 0
def check(name, cond, more=''):
    global bad
    bad += not cond
    print(('PASS ' if cond else 'FAIL ') + name, more)
def kit(name, **kw):
    k = vkit.Kit(**kw)
    base, code = vkit.read_abs(os.path.join(D, name + '.ABS'))
    k.load(code, base)
    return k
SEG = {0x3F: '0', 0x06: '1', 0x5B: '2', 0x4F: '3', 0x66: '4', 0x6D: '5', 0x7D: '6', 0x07: '7', 0x7F: '8', 0x6F: '9'}
def digit_of(w): return SEG.get(sum((w.seg[i] > 100) << i for i in range(7)), '?')
def digit(k): return digit_of(k.view())

k = kit('EX1_SEG7_COUNT'); s = ''
for _ in range(300):
    k.view(); k.run(4); d = digit(k); k.run(36)
    if d != '?' and (not s or s[-1] != d): s += d
check('1 seven-segment counts', '012345678' in s, s)
k = kit('EX2_DOT_3COLOUR'); k.run(300); k.view(); k.run(60); w = k.view()
rows = ''.join('RGY'[(w.dm_red[r*8] > 100 and w.dm_green[r*8] > 100) * 2 or (w.dm_green[r*8] > 100)] for r in range(8))
check('2 three colours', rows == 'RGYRGYRG', rows)
k = kit('EX5_LED_CHASE'); seen = []
for _ in range(60):
    k.run(50); w = k.view(); on = [i for i in range(4) if w.led[i] > 200]
    if len(on) == 1 and (not seen or seen[-1] != on[0]): seen.append(on[0])
check('5 LEDs one after the other', seen[:6] in ([0, 1, 2, 3, 0, 1], ), seen)
check('5 the motor stays without current', not k.view().motor_used)
k = kit('EX6_LCD_TEXT'); k.run(100); check('6 LCD text', k.lcd() == ['HELLO MDA-8086 !', 'LCD: 16 X 2 TEXT'], k.lcd())
k = kit('EX7_KEY_CODE'); k.run(100); out = []
for n in vkit.KEYS:
    if vkit.KEYS[n] < 0x18: k.key(n); out.append(k.lcd()[1].strip())
check('7 all 24 key codes', out == ['%02X' % i for i in range(24)], out)
k = kit('EX8_PIANO'); k.run(50); res = []
for i in range(8):
    k.audio(); k.down(str(i)); k.run(60); k.up(str(i)); a = k.audio(); k.run(200); a = k.audio()
    up = sum(1 for x, y in zip(a, a[1:]) if x <= 0 < y); res.append(round(up / (len(a) / 22050.0)))
    k.run(300)
want = [523, 587, 659, 698, 784, 880, 988, 1047]
check('8 notes C D E F G A B C', all(abs(a - b) < b * 0.02 for a, b in zip(res, want)), res)
k = kit('EX9_STEP_MOTOR'); pos = []
for _ in range(120): k.run(20); pos.append(k.view().motor)
d = [((b - a + 180) % 360) - 180 for a, b in zip(pos, pos[1:])]
right = sum(x for x in d if x > 0); left = -sum(x for x in d if x < 0)
check('9 motor turns right, then left', d[5] > 0 and right > 300 and left > 100, (round(right), round(left)))
k = kit('EX10_LEVEL_METER'); bars = []
for _ in range(100):
    k.run(30); w = k.view(); n = sum(x > 100 for x in w.level)
    if not bars or bars[-1] != n: bars.append(n)
check('10 level meter rises 0..10', bars[:11] == list(range(11)) or bars[:10] == list(range(1, 11)), bars)
k = kit('EX11_VOLTMETER'); k.set(p6_adc=1, dip2=[0, 0, 0, 1], vr2=0.5); k.run(300); a = k.lcd()[0].strip()
k.set(vr2=1.0); k.run(300); b = k.lcd()[0].strip(); k.set(vr2=0.0); k.run(300); c = k.lcd()[0].strip()
check('11 voltmeter', a in ('2.48 V', '2.50 V') and b == '4.98 V' and c == '0.00 V', (a, b, c))
k = kit('EX12_IR2_COUNTER'); k.run(50); s = ''
for _ in range(12): k.view(); k.run(40); s += digit(k); k.key('IR2')
check('12 IR2 counts', s == '012345678901', s)
k = kit('EX13_ADD_STEP'); st = ''
for _ in range(30):
    st = k.step()
    if st: break
k.run(30); w = k.view()
check('13 ends with INT 3, results', w.ended == 1 and w.dx == 0xFFFE and k.peek(0x2000, 2) == b'\x80\x00', (w.ended, hex(w.dx), k.peek(0x2000, 2)))
k = kit('EX14_ALL_DISPLAYS'); ok = 0; k.run(300)
for n in range(10):
    k.view(); k.run(200); w = k.view()
    ok += (digit_of(w) == str(n) and sum((w.led[i] > 100) << i for i in range(4)) == n and sum(x > 60 for x in w.level) == n)
    k.run(795)
m = ''.join('.RGY'[(w.dm_red[8 * 3 + c] > 60) + 2 * (w.dm_green[8 * 3 + c] > 60)] for c in range(8))
check('14 all displays show the same number, LCD text, 8 red and 6 green', ok == 10 and m == 'RRR.GGG.' and k.lcd()[1] == 'ALL DISPLAYS ON ', (ok, m, k.lcd()))
print('RESULT:', 'ALL PASS' if not bad else '%d FAILED' % bad)
sys.exit(bad > 0)
