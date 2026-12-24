#!/usr/bin/env python3
"""usage: gui_test_linux.py PROGRAM OUTDIR   (since 4.0 the test itself is in gui_test.py, for both systems)"""
import os, sys
here = os.path.dirname(os.path.abspath(__file__))
os.execv(sys.executable, [sys.executable, os.path.join(here, 'gui_test.py'), 'linux'] + sys.argv[1:])
