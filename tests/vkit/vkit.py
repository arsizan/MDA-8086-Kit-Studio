"""vkit.py - drive the virtual kit (src/kitvm.c) from Python, for tests.
   gcc -O2 -shared -fPIC -o /tmp/libvkit.so src/kitvm.c src/kitcpu.c src/kitrom.c"""
import ctypes as C, os, subprocess

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LIB = os.environ.get('VKIT_LIB', '/tmp/libvkit.so')

def build():
    src = [os.path.join(ROOT, 'src', f) for f in ('kitvm.c', 'kitcpu.c', 'kitrom.c')]
    subprocess.check_call(['gcc', '-O2', '-shared', '-fPIC', '-Wall', '-Wextra', '-Wno-unused-parameter',
                           '-o', LIB] + src)

class Switches(C.Structure):
    _fields_ = [('power', C.c_int), ('pc_mode', C.c_int), ('speaker', C.c_int), ('p2', C.c_int * 3),
                ('p6_adc', C.c_int), ('p8', C.c_int), ('dip2', C.c_int * 4),
                ('vr1', C.c_double), ('vr2', C.c_double), ('temp', C.c_double), ('h1', C.c_double)]

class View(C.Structure):
    _fields_ = [(n, C.c_ushort) for n in 'ax bx cx dx si di bp sp cs ds es ss ip flags'.split()] + [
        ('cycles', C.c_ulonglong), ('insns', C.c_ulonglong), ('in_rom', C.c_int),
        ('stop', C.c_int), ('ended', C.c_int), ('what', C.c_int), ('stop_cs', C.c_ushort), ('stop_ip', C.c_ushort),
        ('p1', C.c_ubyte * 3), ('p2', C.c_ubyte * 3), ('p3', C.c_ubyte * 3),
        ('p1cr', C.c_ubyte), ('p2cr', C.c_ubyte), ('p3cr', C.c_ubyte),
        ('dm_red', C.c_ubyte * 64), ('dm_green', C.c_ubyte * 64), ('seg', C.c_ubyte * 8), ('led', C.c_ubyte * 4),
        ('level', C.c_ubyte * 10), ('status', C.c_ubyte * 12), ('spk_led', C.c_ubyte),
        ('lcd_dots', C.c_ubyte * 8 * 16 * 2), ('lcd', C.c_char * 17 * 2), ('lcd_on', C.c_int),
        ('motor', C.c_double), ('motor_used', C.c_int), ('dac_v', C.c_double), ('adc_v', C.c_double),
        ('adc_code', C.c_ubyte), ('key', C.c_int), ('keys', C.c_ulong), ('busy_lost', C.c_int),
        ('used_out', C.c_ulong * 2), ('used_in', C.c_ulong * 2)]

KEYS = {**{'%X' % i: i for i in range(16)}, ':': 0x10, 'STP': 0x11, 'GO': 0x12, 'REG': 0x13, '-': 0x14,
        '+': 0x15, 'DA': 0x16, 'AD': 0x17, 'MON': 0x18, 'RES': 0x19, 'GATE1': 0x1A, 'GATE2': 0x1B, 'IR2': 0x1C}
STOPS = {-1: '', 1: 'INT3', 2: 'HLT', 3: 'DOS', 4: 'INTR', 5: 'BADOP', 6: 'NOT8086', 7: 'EMPTY', 8: 'ROM', 9: 'DIV0', 10: 'MON'}

class Kit:
    def __init__(self, mode='pc', power=True):
        L = self.L = C.CDLL(LIB)
        L.vm_new.restype = C.c_void_p
        L.vm_switches.restype = C.POINTER(Switches); L.vm_switches.argtypes = [C.c_void_p]
        L.vm_run.argtypes = [C.c_void_p, C.c_double, C.c_double]
        for f in ('vm_switched', 'vm_step', 'vm_free'): getattr(L, f).argtypes = [C.c_void_p]
        L.vm_key.argtypes = [C.c_void_p, C.c_int, C.c_int]
        L.vm_freeze.argtypes = [C.c_void_p, C.c_int]; L.vm_guard.argtypes = [C.c_void_p, C.c_int]
        L.vm_load.argtypes = [C.c_void_p, C.c_char_p, C.c_int, C.c_uint]
        L.vm_view.argtypes = [C.c_void_p, C.POINTER(View)]
        L.vm_peek.argtypes = [C.c_void_p, C.c_uint]; L.vm_poke.argtypes = [C.c_void_p, C.c_uint, C.c_uint]
        L.vm_serial_read.argtypes = [C.c_void_p, C.c_char_p, C.c_int]
        L.vm_serial_write.argtypes = [C.c_void_p, C.c_char_p, C.c_int]
        L.vm_audio.argtypes = [C.c_void_p, C.POINTER(C.c_short), C.c_int]
        self.v = C.c_void_p(L.vm_new())
        self.sw = L.vm_switches(self.v).contents
        self.sw.pc_mode = 1 if mode == 'pc' else 0
        self.rate = 1.0
        if power: self.set(power=1); self.run(200)
    def set(self, **kw):
        for k, x in kw.items():
            if k in ('p2', 'dip2'):
                for i, y in enumerate(x): getattr(self.sw, k)[i] = y
            else: setattr(self.sw, k, x)
        self.L.vm_switched(self.v)
    def run(self, ms, slice_ms=15):
        while ms > 0:
            t = min(ms, slice_ms); r = self.L.vm_run(self.v, t / 1000.0, self.rate); ms -= t
        return STOPS[r]
    def step(self): return STOPS[self.L.vm_step(self.v)]
    def key(self, names, ms=80, gap=60):
        for n in names.split():
            k = KEYS[n]; self.L.vm_key(self.v, k, 1); self.run(ms); self.L.vm_key(self.v, k, 0); self.run(gap)
    def down(self, n): self.L.vm_key(self.v, KEYS[n], 1)
    def up(self, n): self.L.vm_key(self.v, KEYS[n], 0)
    def view(self):
        w = View(); self.L.vm_view(self.v, C.byref(w)); return w
    def lcd(self):
        w = self.view(); return [bytes(w.lcd[i].value).decode('latin-1').ljust(16)[:16] for i in (0, 1)]
    def load(self, code, base=0x1000): self.L.vm_load(self.v, bytes(code), len(code), base)
    def tx(self, s):
        b = s.encode('latin-1') if isinstance(s, str) else s
        self.L.vm_serial_write(self.v, b, len(b))
    def rx(self):
        buf = C.create_string_buffer(8192); n = self.L.vm_serial_read(self.v, buf, 8192)
        return buf.raw[:n].decode('latin-1')
    def audio(self):
        a = (C.c_short * 8192)(); n = self.L.vm_audio(self.v, a, 8192); return list(a[:n])
    def peek(self, a, n=1): return bytes(self.L.vm_peek(self.v, a + i) for i in range(n))
    def poke(self, a, data):
        for i, x in enumerate(data): self.L.vm_poke(self.v, a + i, x)

def read_abs(path):
    mem = {}
    for line in open(path, errors='replace'):
        line = line.strip().lstrip('\x1a')
        if not line.startswith(':'): continue
        b = bytes.fromhex(line[1:]) if len(line) % 2 else bytes.fromhex(line[1:-1])
        if b[0] == 0: break
        if len(b) > 3 and b[3] == 1: break
        a = b[1] << 8 | b[2]
        for i in range(b[0]): mem[a + i] = b[4 + i]
    lo, hi = min(mem), max(mem) + 1
    return lo, bytes(mem.get(a, 0xFF) for a in range(lo, hi))
