# MDA-8086 Kit Studio 4.0 - source

Windows: one 32-bit Win32 program (C, no runtime besides Windows' own msvcrt.dll);
runs on Windows XP SP3, 7, 8, 10, 11 (32 and 64 bit).
Linux: one GTK 3 program for 64-bit (x86_64) and 32-bit (i386) PCs, Intel or AMD; built against
glibc 2.17 and the GTK 3.10 API, so it runs on Linux from about 2014 on.

## Parts
The window
- `src/main.c`        - Windows window: editor, output pane, menus, worker thread, the virtual kit
                        (right side, or its own window: Simulator > Separate window). The board is a
                        bitmap from `kitboard`; the rest is drawn with GDI+ (loaded at run time) and GDI
                        into a memory picture, then copied, so nothing flickers or stays behind when the
                        window changes its size
- `src/main_gtk.c`    - Linux window (GTK 3): the same menus, buttons and behaviour (editor with
                        undo/redo, output pane, double-click to the error line, file drop), virtual kit
                        drawn with cairo (HiDPI too), next line marked yellow
- `src/kitui.c`       - shared by both windows: Assemble and its report (messages, hints, machine
                        code, kit check), help texts, line numbers in messages
- `src/kitbuiltin.c`  - built-in examples and templates (Examples / Templates menus, no folder);
                        made by `tools/gen_builtin.py` from the .ASM files in `src/builtin`
                        (the script also makes `src/icon_png.h`, the Linux window icon)

The virtual kit (no window code in it; the same on Windows and Linux)
- `src/kitcpu.c`      - the 8086: every instruction and flag, clock counts from the manual, prefetch
                        queue not modelled; reports instructions that are not in the 8086 manual
- `src/kitvm.c`       - the board around it: memory map, port decoder, LCD (HD44780 with its busy times),
                        keypad, three 8255s, 8253, 8259, 8251, speaker, D/A + level meter, A/D, dot matrix,
                        7-segment, LEDs, stepping motor, status LEDs, all switches, jumpers and knobs.
                        Addresses and wiring: circuit sheets of the manual, board VER 9.1
- `src/kitrom.c`      - the monitor program in the kit's ROM (KIT mode: keypad + LCD, PC mode: serial
                        commands). Own work, written from the manual: source `src/rom/KITMON.ASM`,
                        assembled with this program and packed by `tools/gen_rom.py`
- `src/kitlcdfont.h`  - 5 x 7 letters of the LCD (own drawing)
- `src/kitgfx.c`      - small drawing library: smooth shapes, shadows, light, stroke-font text
- `src/kitfont.h`     - the lettering: Hershey fonts (free, with acknowledgement; `tools/gen_font.py`)
- `src/kitboard.c`    - the picture of the board in units of 1/70 inch at any size, and what can be
                        touched on it. The still picture is drawn once per size, then only the parts
                        that change
- `src/kitview.c`     - the information beside or below the board (state, registers, ports, motor,
                        voltages, hint) and the "big displays" view, through callbacks (rect, circle,
                        polygon, text, image)
- `src/kitpanel.c`    - puts these together for the windows: run / step / pause / reset, source line,
                        layout, mouse, PC keyboard, key queue, sound, serial cable
- `src/kitvport.c`    - the virtual serial cable: port "Virtual kit" for `kitcore`
- `src/kitsound.c`    - the speaker's sound (Windows waveOut, Linux ALSA; both loaded at run time)

Assembler, kit check, real kit
- `src/kitasm.c`      - built-in assembler wrapper (JWasm -> MZ image -> .ABS, like MEXE2ABS);
                        reads JWasm's listing (-Fl) for the source line of every code byte
- `src/kithint.c`     - plain-language hints for common assembler errors (looks at the error line)
- `src/kitsim.c`      - kit check, first half: 8086 interpreter + the two 8255s; pictures of the dot
                        matrix, 7-segment digits, warnings about unknown ports, missing 8255 setup,
                        INT 21H, 80186+ instructions, running off the end of the program
- `src/kitcheck.c`    - second half: the program runs 12 s on the virtual kit; LCD, LEDs, level meter,
                        motor, speaker, keypad, A/D converter and interrupts in words
- `src/kitcore.c`     - MDA-8086 serial monitor protocol (find kit, L download, G run, commands);
                        words such as "Execute" are searched only in the visible characters the
                        kit sent (a NUL byte cannot hide them); every byte sent/received goes to
                        the kit log (Help > Kit log): Windows `%TEMP%\KitStudio\kit_log.txt`,
                        Linux `~/.cache/kitstudio/kit_log.txt`
- `src/kitport_win.c` - COM ports on Windows (registry + DOS device list, 9600 8N1)
- `src/kitport_posix.c` - serial ports on Linux: /dev/ttyS* with a UART behind it, /dev/ttyUSB*,
                        /dev/ttyACM*; used by one program at a time, 9600 8N1 raw, DTR/RTS on,
                        a clear message when the user is not in the port's group (dialout)
- `jwasm/`            - JWasm 2.21 assembler sources (Sybase Open Watcom Public License 1.0, see jwasm/License.html);
                        compiled with `-Dexit=jw_exit` so a fatal assembler error cannot close the program

Other folders
- `res/`              - icon, manifest (common controls 6, DPI aware, asInvoker), version info
- `linux/`            - `kitstudio` (starts the 64- or 32-bit program, says how to get GTK 3 if it
                        is missing) and `install.sh` (menu entry for the user, no root needed)
- `docs/`             - the web page (GitHub Pages) and the pictures of the README
- `tests/`            - `vkit/` the virtual kit driven from Python (monitor as in the manual, every built-in
                        example) and the CPU test; `gui_test.py` the real window with the virtual kit,
                        both systems; `fakekit.py` + `run_proto_tests.py` a fake kit on a pseudo-terminal
                        for the serial protocol; `sim/` kit-check tests (CPU compared with Unicorn, fuzzing)

## Build
Windows program (built on Linux):
    sudo apt install gcc-mingw-w64-i686-win32 binutils-mingw-w64-i686
    sh build.sh                 # -> build/KitStudio.exe
  (or on Windows: MSYS2 "MINGW32" shell, `pacman -S mingw-w64-i686-gcc`,
   `CC=gcc WINDRES=windres sh build.sh`; MSYS2's newer runtime may not run on XP)

Linux program:
    sh build_linux.sh native    # -> build/kitstudio with this PC's gcc + GTK 3 (libgtk-3-dev)
    sh build_linux.sh           # -> build/kitstudio-x86_64 and build/kitstudio-i386 (release)
  The release build uses zig (pip install ziglang) for glibc 2.17 and plain x86-64 / i686 code,
  the GTK 3 headers (cairo is linked too), the 32-bit GTK 3 libraries (libgtk-3-0:i386) and the 32-bit glibconfig.h
  from the libglib2.0-dev:i386 package (see the top of build_linux.sh).
  Files are saved with CR LF line ends on Linux too, as the lab's DOS/Windows tools expect.

Built-in examples/templates: change the .ASM files in src/builtin, then `python3 tools/gen_builtin.py`.
Monitor program: change src/rom/KITMON.ASM, assemble it (tests/asmtest.c), then `python3 tools/gen_rom.py KITMON.ABS`.

## Tests that were run (4.0)
The virtual kit
- CPU: 74,545 recordings of single instructions on a real 8086 chip (SingleStepTests/8086, 400 files):
  same registers, flags and memory every time (tests/vkit/cputest.c)
- monitor program: the KIT mode key sequences and the PC mode commands of the manual give the texts of
  the manual on the LCD and the serial line (tests/vkit/test_monitor.py)
- all 14 built-in examples do what their first line says: digits, colours, LCD text, all 24 key codes,
  the pitch of 8 notes, motor angle, level meter, voltages, interrupts (tests/vkit/test_examples.py)
- the 72 sample programs of the kit's own CD run as described; a Tic-Tac-Toe game that other students
  wrote for the real kit (BCV_mp.asm on GitHub, two typing errors corrected) can be played
- 5,000 random programs with random clicks, keys, serial bytes, switches and window sizes under
  AddressSanitizer / UBSan (tests/vkit/fuzz.c): one overflow in the baud rate comparison found and
  fixed, none in the 2,700 programs after that
- sound: the Linux (ALSA) and Windows (waveOut) output written into a file instead of a sound card:
  every piece complete and in order, right pitch

The windows (tests/gui_test.py, 1920 x 1080; it finds the board in screenshots)
- Windows program under Wine, Linux native, x86_64 and i386 release programs: F6 shows the three-colour
  rows, RESET makes them dark, F5 over the virtual cable (found, sent, started, waits for RESET the
  second time, sent again), a program typed on the keypad and started with GO, separate window
  maximised = one complete board, F6 there, closed again = board back beside the editor, no GTK warnings
- by hand: 100 %, 125 % and 150 % scaling, 1024 x 768 (separate window opens by itself), 1366 x 768
- the Windows program running with all displays on in the maximised window for 5.5 minutes: right speed
  (329 s of kit time), memory constant at 69 MB

Everything else
- serial protocol (tests/run_proto_tests.py, fake kit on a pseudo-terminal): the 9 scenarios pass with
  the Linux and the Windows port code
- kit check on 91 programs (the CD's and the built-in ones) compared with 3.0: same dot matrix pictures,
  digits and warnings; the "not shown by this check" lines are gone, because `kitcheck.c` now describes
  those parts, and ports 11H-17H (speaker) and 18H as A/D converter no longer give a warning
- assembler: unchanged since 3.0
- release programs: need at most GLIBC_2.17; libraries: GTK 3, GDK, GLib/GIO/GObject, Pango,
  gdk-pixbuf, cairo, libdl; ALSA only if it is there; no SSE in the 32-bit and no AVX in the 64-bit
  program; the Windows program imports only functions that Windows XP has
- not tested: a real sound card, Windows on real hardware, and the points where the manual
  contradicts itself (key codes of REG, + and -; built as in its table: 13H, 15H, 14H)

## Tests that were run (3.0)
Kept short on purpose (3.0 adds the Simulator; the kit protocol code did not change).
- Simulator machine: three-colour rows, letter A, letter A scrolling, 7-segment 0-9 and
  Template 2 show the expected pictures; the instruction -> source line map was checked on them
- assembler: the 13 programs still give bytes identical to the lab's TASM + LINK + MEXE2ABS
  (the listing option changes nothing in the code)
- Windows under Wine + Xvfb (1024 x 768): the Simulator opens in its own window by itself,
  letter A runs, F6 works from the main window, Simulator menu (Separate window checked)
- Linux under Xvfb, native and both release programs (x86_64; i386 with the 32-bit GTK 3):
  examples run in the simulator, Pause + Step mark the next line yellow, the separate window
- release programs: need at most GLIBC_2.17; libraries: GTK 3, GDK, GLib/GIO/GObject, Pango,
  gdk-pixbuf, cairo (every GTK 3 install has it) and libc; GTK API <= 3.10 (compiler checked)
- not run again: tests/gui_test.py and tests/gui_test_linux.py (their menu positions are from 2.0;
  the new Simulator menu moved Examples, Templates and Help to the right)

## Tests that were run (2.0)
- built-in examples 1, 3, 4 (7-segment 0-9, letter A, A scrolling): machine code identical to
  the programs run on the lab's kit (K28, K27_A, K27 in the kit log of 28 Oct); example 2
  (three-colour rows) and both templates assemble without errors; the kit check draws the rows
  red / green / yellow
- kit check: the "almost all LEDs are lit" warning no longer comes for a full picture in several
  colours, and still comes for one colour left on everywhere (red port not set to 0FFH, letter
  with 1 = on); everything else it prints is unchanged on 30 programs
- assembler: the 13 programs still give bytes identical to the lab's TASM + LINK + MEXE2ABS
  (JWasm now gets -eq: messages only in its .err file, nothing on a Linux terminal)
- kit protocol: the 9 scenarios (incl. NUL bytes) pass with the new Linux port code
- Windows GUI under Wine + Xvfb (tests/gui_test.py, fake kit sending NUL bytes): Templates menu,
  built-in examples, kit check, run, RESET wait, kit command, error hint, Stop, kit log
- Linux GUI under Xvfb (tests/gui_test_linux.py, fake kit sending NUL bytes), 20 checks each for
  the native build and for both release programs (x86_64; i386 with the 32-bit GTK 3): templates,
  three-colour picture, File > New, program arrives in the kit, RESET wait, kit command in
  capitals, error line + hint, Undo, Save As (CR LF) + NAME.ABS, Stop, Help > Kit log,
  "save changes?" when closing, no warnings on the console
- release programs: need at most GLIBC_2.17; need only GTK 3, GLib, Pango, gdk-pixbuf and libc;
  the 32-bit code uses no MMX/SSE (i686), the 64-bit code no AVX/SSE3+ (only the `rep bsf`
  form of tzcnt, which every x86-64 runs); GTK API <= 3.10 and GLib <= 2.40 (compiler checked)
- bug found by the Linux test and fixed in both windows: Assemble of a saved file copied the
  file name onto itself (snprintf with the same buffer), which emptied it with Linux's C library

## Tests that were run (1.1.1)
- 1.1.1 fixes "The kit did not confirm the start (no "Execute Address")", which the lab's kit
  test showed right after the kit's "Execute Address = 0000:1000" (the program did run)
- kit protocol (tests/run_proto_tests.py, fake kit on a pseudo-terminal): 9 scenarios - kit ready,
  dead port first, RESET wait, no wait, Stop, and NUL bytes from the kit (in the G answer,
  30 ms after the download prompt, after every CR LF, all together with a RESET wait):
  all pass with the Linux build and with the Windows build under Wine. The 1.1 code fails the
  4 NUL scenarios: the program arrives in the kit, then the same false warning as in the lab
  (or "Kit not found" when every line ends with a NUL)
- GUI under Wine + Xvfb (tests/gui_test.py), with the normal fake kit and with
  FAKEKIT_ARGS="--nul=g,late": all pass; the kit log shows the NUL bytes and 3 confirmed runs;
  Help > Kit log opens it in Notepad

## Tests that were run (1.1)
- assembler: 13 programs (6 lab samples + K27, K27_A, K27_REV, K28, SIZAN, SIZAN_LR, JOY):
  bytes identical to the lab's TASM 1.0 + LINK 3.60 + MEXE2ABS output (tests/cmpabs.py)
- templates: .MODEL SMALL forms (with/without .STACK/.DATA, data above or below the code,
  CS: tables) assembled with the app and with the lab's TASM 1.0 + LINK 3.60 in DOSBox:
  identical bytes; code always at 1000H
- kit check CPU: over 30,000 random single 8086 instructions compared with Unicorn (QEMU):
  no differences (flags the 8086 leaves undefined are masked; 8086-only behaviour such as
  PUSHF bits 12-15 and PUSH SP is kept); 25 whole programs x 300,000 instructions: same
  registers and memory (the 3 that end with INT 3 / INT 21H stop at the INT by design)
  (tests/sim/difftest.py, progtest.py)
- kit check robustness: 9,000 random byte programs and 320 random looping display programs
  under AddressSanitizer/UBSan: no faults; slowest case 18 million instructions in ~0.1 s
- GUI under Wine + Xvfb with the fake kit: empty editor at start, Examples menu from the folder,
  File > New empty, assemble with kit check, run, RESET wait, kit command, error hint, Stop
  (tests/gui_test.py)
- the same L/G protocol and 2 ms character gap were used on the lab's real kit (kit.ps1 log)
