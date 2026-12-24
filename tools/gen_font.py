#!/usr/bin/env python3
"""Make src/kitfont.h: the two stroke fonts printed on the virtual kit's board.

usage: gen_font.py ROWMANS.JHF TIMESR.JHF   (Hershey fonts, Roman Simplex and Times Roman)

The Hershey Fonts were originally created by Dr. A. V. Hershey while working at the
U. S. National Bureau of Standards. The format of the font data was originally created by
James Hurt, Cognition, Inc., 900 Technology Park Drive, Billerica, MA 01821.
The lab's board is printed with fonts of the same family."""
import os, sys
here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

def load(path):
    glyphs = []
    for line in open(path, encoding='latin-1').read().split('\n'):
        if line and not line.startswith('#'):
            glyphs.append(line[8:].rstrip('\r'))
    return glyphs[:95]                          # ASCII 32..126

def c_string(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('??', '?\\?') + '"'

with open(os.path.join(here, 'src', 'kitfont.h'), 'w', newline='\n') as f:
    f.write('/* kitfont.h - stroke fonts for the printing on the virtual kit\'s board (made by tools/gen_font.py).\n'
            ' * The Hershey Fonts were originally created by Dr. A. V. Hershey while working at the U. S. National\n'
            ' * Bureau of Standards. The format of the font data was originally created by James Hurt, Cognition,\n'
            ' * Inc., 900 Technology Park Drive, Billerica, MA 01821. (Free for any use with these two notes.)\n'
            ' * Each string: two characters = left and right edge, then points (x, y as characters, R = 0);\n'
            ' * " R" lifts the pen. Capitals reach from y = -12 to 9. Characters 32 to 126. */\n')
    for name, path in (('FONT_SANS', sys.argv[1]), ('FONT_SERIF', sys.argv[2])):
        g = load(path)
        assert len(g) == 95
        if name == 'FONT_SANS':
            g[ord('0') - 32] += ' RWHMY'        # the board prints its zeros with a stroke
        f.write('static const char *const %s[95] = {\n' % name)
        for i, s in enumerate(g):
            f.write('    %s,\n' % c_string(s))
        f.write('};\n')
