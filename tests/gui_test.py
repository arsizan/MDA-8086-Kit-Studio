#!/usr/bin/env python3
"""End-to-end test of the window with the virtual kit (Windows program under Wine, or the Linux program).

usage: gui_test.py win|linux PROGRAM OUTDIR
Needs a free display (default :91) with a window manager on it, e.g.
    Xvfb :91 -screen 0 1920x1080x24 & DISPLAY=:91 openbox &
and xdotool, wmctrl, ImageMagick (import), Pillow; for "win" also Wine with one COM port.
The board is found in the screenshots by its green colour, so the test does not depend on the size or
place of the window; the kit log (Help > Kit log) shows what went over the serial cable."""
import os, sys, subprocess, time, tempfile, shutil
from PIL import Image

kind, prog, out = sys.argv[1], os.path.abspath(sys.argv[2]), sys.argv[3]
os.makedirs(out, exist_ok=True)
home = os.path.expanduser('~') if kind == 'win' else tempfile.mkdtemp(prefix='kshome_')
env = {'HOME': home, 'PATH': '/usr/bin:/bin', 'DISPLAY': os.environ.get('KIT_DISPLAY', ':91'), 'LANG': 'C.UTF-8'}
if kind == 'win':
    env['WINEDEBUG'] = '-all'
    log = os.path.join(home, '.wine/drive_c/users/root/Temp/KitStudio/kit_log.txt')
    cmd = ['wine', os.path.basename(prog)]
else:
    env.update(NO_AT_BRIDGE='1', GSETTINGS_BACKEND='memory', XDG_CACHE_HOME=home + '/.cache')
    log = home + '/.cache/kitstudio/kit_log.txt'
    cmd = [prog]

def sh(*a): return subprocess.run(list(map(str, a)), env=env, capture_output=True, text=True)
def shot(name):
    p = os.path.join(out, name + '.png'); sh('import', '-window', 'root', p); return Image.open(p).convert('RGB')
def keys(*k, wait=0.3):
    for x in k: sh('xdotool', 'key', '--delay', '60', x); time.sleep(wait)
def near(p, q, d=16): return all(abs(a - b) <= d for a, b in zip(p, q))

class Board:
    """where the board is: the green area reaches from (68.8, 64.6) to (901.6, 798.6) in its own unit"""
    def __init__(self, im):
        w, h = im.size; px = im.load()
        green = lambda x, y: px[x, y][1] - px[x, y][0] > 45 and px[x, y][1] - px[x, y][2] > 10 and px[x, y][1] < 140
        cols = [x for x in range(0, w) if sum(green(x, y) for y in range(0, h, 12)) > 12]
        rows = [y for y in range(0, h) if sum(green(x, y) for x in range(0, w, 12)) > 12]
        self.ok = bool(cols and rows)
        if not self.ok: return
        self.x0, self.x1, self.y0, self.y1 = cols[0], cols[-1], rows[0], rows[-1]
        self.s = (self.x1 - self.x0) / (901.6 - 68.8)
    def at(self, u, v): return int(self.x0 + (u - 68.8) * self.s), int(self.y0 + (v - 64.6) * self.s)
    def click(self, u, v, hold=0.08):
        x, y = self.at(u, v); sh('xdotool', 'mousemove', x, y); time.sleep(0.05)
        sh('xdotool', 'mousedown', 1); time.sleep(hold); sh('xdotool', 'mouseup', 1); time.sleep(0.1)
KEYS = {'0':(2,3),'1':(3,3),'2':(4,3),'3':(5,3),'4':(2,2),'5':(3,2),'6':(4,2),'7':(5,2),'8':(2,1),'9':(3,1),'A':(4,1),'B':(5,1),
        'C':(2,0),'D':(3,0),'E':(4,0),'F':(5,0),':':(0,3),'STP':(1,0),'GO':(0,0),'REG':(1,1),'-':(0,2),'+':(0,1),'DA':(1,2),'AD':(1,3)}
def press(b, names):
    for n in names.split(): c, r = KEYS[n]; b.click(570.8 + c * 52.5 + 26, 569.3 + r * 52.5 + 26)
def dots(im, b):                    # colour of the first LED of each row of the dot matrix
    s = ''
    for r in range(8):
        x, y = b.at(397.1 - 3.5 * 20, 183.3 + (r - 3.5) * 20); d = max(2, int(5 * b.s))
        R, G, B = im.crop((x - d, y - d, x + d + 1, y + d + 1)).resize((1, 1), Image.BOX).getpixel((0, 0))   # mean colour
        s += '.' if max(R, G) - B < 60 else 'R' if G < 0.6 * R else 'G' if R < 0.6 * G else 'Y'
    return s
def leds(im, b):
    s = ''
    for u, v in ((124.5, 206.5), (147, 206.5), (124.5, 225.5), (147, 225.5)):
        s += '1' if sum(im.getpixel(b.at(u, v))) > 480 else '0'
    return s
def example(n):
    keys('alt+x', *['Down'] * (n - 1), 'Return', wait=0.15); time.sleep(0.8)
def logged(): return open(log, errors='replace').read() if os.path.exists(log) else ''

results = []
def check(name, ok, more=''):
    results.append(bool(ok)); print(('PASS ' if ok else 'FAIL ') + name, more, flush=True)

if os.path.exists(log): os.remove(log)
app = subprocess.Popen(cmd, cwd=os.path.dirname(prog), env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
time.sleep(8 if kind == 'win' else 4)
im = shot('01_start'); b = Board(im)
check('the window shows the board', b.ok and b.x1 - b.x0 > 400, b.ok and (b.x1 - b.x0, b.y1 - b.y0))
check('nothing is lit on the dot matrix', dots(im, b) == '........', dots(im, b))
example(2); keys('F6'); time.sleep(1.5); im = shot('02_run')
check('F6: three-colour rows on the dot matrix', dots(im, b) == 'RGYRGYRG', dots(im, b))
b.click(856, 514); time.sleep(0.6); im = shot('03_reset')
check('RESET button: dark again', dots(im, b) == '........', dots(im, b))

b.click(912 if kind == 'win' else 899, 255); time.sleep(1.2); keys('F5'); time.sleep(6); im = shot('04_f5')
t = logged()
check('F5 over the virtual cable: found, sent, started', 'Kit found on Virtual kit' in t and 'OK Completed' in t.replace('\n', '') or 'Program is running on the kit' in t,
      t.count('-- '))
check('F5: the program runs on the virtual kit', dots(im, b) == 'RGYRGYRG', dots(im, b))
keys('F5'); time.sleep(3)
check('F5 again: it waits for RESET, as in the lab', 'press RESET' in logged())
b.click(856, 514); time.sleep(6); im = shot('05_after_reset')
check('RESET, then the program is sent again', logged().count('Program is running on the kit') == 2 and dots(im, b) == 'RGYRGYRG', dots(im, b))

# by hand: KIT mode, type a program that lights LED11 and LED13
b.click(853, 445); b.click(856, 514); time.sleep(1.0)
press(b, 'AD 0 0 0 0 : 1 0 0 0 DA')
for byte in 'B0 80 E6 1F B0 FF E6 19 B0 F5 E6 1B EB FE'.split(): press(b, byte[0] + ' ' + byte[1] + ' +')
time.sleep(1.5); shot('06_typed')
press(b, 'AD 0 0 0 0 : 1 0 0 0 GO'); time.sleep(1.5); im = shot('07_go')
check('typed on the keypad and started with GO: LED11 and LED13', leds(im, b) == '1010', leds(im, b))
b.click(853, 445)

# separate window, full screen: one complete board, no remains of a smaller picture
keys('alt+s', 'w'); time.sleep(2)
im = shot('08_window'); small = Board(im)
wid = sh('xdotool', 'search', '--name', 'Virtual kit').stdout.split()
check('separate window', bool(wid))
if wid:
    sh('wmctrl', '-r', 'Virtual kit - MDA-8086 Kit Studio', '-b', 'add,maximized_vert,maximized_horz'); time.sleep(2.5)
    im = shot('09_full_screen'); big = Board(im)
    check('maximised: the board grew', big.ok and big.s > small.s * 1.08, (round(small.s, 2), round(big.s, 2)))
    check('maximised: exactly one board, in its right shape', abs((big.x1 - big.x0) / (big.y1 - big.y0) - 832.8 / 734) < 0.02,
          (big.x1 - big.x0, big.y1 - big.y0))
    keys('F6'); time.sleep(1.5); im = shot('10_full_screen_run')
    check('F6 in the full window', dots(im, big) == 'RGYRGYRG', dots(im, big))
    # closed: the board is back beside the editor and still works
    sh('wmctrl', '-c', 'Virtual kit - MDA-8086 Kit Studio'); time.sleep(2)
    im = shot('11_back'); back = Board(im)
    check('separate window closed: the board is back in the main window', back.ok and abs(back.s - b.s) < 0.03, back.ok and round(back.s, 2))
    if back.ok:
        back.click(856, 514); time.sleep(0.6); keys('F6'); time.sleep(1.5); im = shot('12_back_run')
        check('F6 there', dots(im, back) == 'RGYRGYRG', dots(im, back))
app.terminate()
if kind == 'win': sh('wineserver', '-k')
try: text = app.communicate(timeout=10)[0].decode(errors='replace')
except subprocess.TimeoutExpired: app.kill(); text = ''
if kind == 'linux':
    text = '\n'.join(l for l in text.split('\n') if 'pixbuf' not in l)      # (a test machine without SVG icons)
    check('no GTK warnings on the terminal', 'CRITICAL' not in text and 'WARNING' not in text, text[-300:])
    shutil.rmtree(home, ignore_errors=True)
print('RESULT:', 'ALL PASS' if all(results) else 'FAILURES')
sys.exit(not all(results))
