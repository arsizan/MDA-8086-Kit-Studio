# MDA-8086 Kit Studio

A desktop program for the MDA-8086 microprocessor trainer kit. Write 8086 assembly, assemble it,
run it on a **virtual copy of the whole kit** on the screen, and send it to the real kit over a
serial cable, all in one window. No DOSBox, emu8086 or TASM needed.

![The virtual MDA-8086 kit running a program](docs/virtual-kit.jpg)

Made for the Microprocessor and Assembly Language Sessional (CSE 3210) at PUST, so anyone on a lab
PC, or at home without the kit, can run kit programs.

## Download

Get the ready-to-run program from the **[latest release](https://github.com/arsizan/MDA-8086-Kit-Studio/releases/latest)**.

| System | File |
|---|---|
| Windows XP, 7, 8, 10, 11 (32 and 64 bit) | `KitStudio_v4.0_Windows.zip` |
| Linux, 64 and 32 bit, Intel or AMD (GTK 3) | `KitStudio_v4.0_Linux.tar.gz` |

**Windows:** unzip it and run `KitStudio.exe`. If Windows SmartScreen says "Windows protected your
PC", click **More info**, then **Run anyway** (the program is not code-signed).

**Linux:** unpack it and run `./kitstudio`, or run `sh install.sh` once to add it to the menu
(no root password needed; `sh install.sh --remove` takes it out again).

## The virtual kit (new in 4.0)

The lab's board, VER 9.1, drawn part by part from its manual and wired the same way inside:

- **Everything on it works:** 8086 CPU with the real clock counts, 64 KB RAM, monitor program, 16x2 LCD,
  keypad, 8x8 three-colour dot matrix, 7-segment, LEDs, level meter, D/A and A/D converter, 8253 timer,
  8259 interrupts, 8251 serial port, stepping motor and speaker (with sound).
- **Everything can be touched:** keys, RESET, MON, GATE1, GATE2 and IR2 buttons, POWER, SPEAKER and
  SELECT MODE switches, the jumper caps on P2, P6 and P8, the DIP2 switches, and the VR1, VR2 and TH1
  knobs. Click the board and the PC's keyboard types on the keypad.
- **KIT mode:** enter a program by hand as in the lab: `AD` 0000:1000 `DA` B0 `+` 80 `+` ..., then `GO`,
  `STP` for one instruction, `REG` for the registers.
- **PC mode:** choose the port "Virtual kit" and F5 sends the program over a virtual serial cable,
  with the same messages, monitor commands (`D`, `R`, `G`, ...) and RESET as the real kit.
- **From the editor:** Run (F6), Step (F8, marks the next source line), Pause (F9), and a speed slider
  for slow motion. Beside the code or in its own window, up to full screen.

It is a model, so the real kit has the last word: the monitor in its ROM was written for this project
from the manual (programs that jump into the maker's ROM do not work), and its analog parts are ideal.

![The window: editor, output and virtual kit](docs/window.jpg)

## What else it does

- **Editor and assembler:** built-in JWasm assembler that makes the kit's `.ABS` file, plain-language
  hints for common assembler errors, and a double-click on an error jumps to its line.
- **Kit check:** after Assemble the program runs for some seconds on the kit's model. The output says what
  the displays would show and warns about unknown ports, a missing 8255 setup, `INT 21H`, 80186+
  instructions and running off the end of the program.
- **Send to the real kit:** finds the kit on a COM port (9600 8N1), downloads the program and runs it.
  Every byte is written to the kit log (Help > Kit log).
- **14 examples and 2 templates**, built in: dot matrix, 7-segment, LEDs, LCD, keypad, piano, stepping
  motor, level meter, voltmeter, interrupt counter and a program to go through step by step.

## Versions

- **4.0:** the virtual kit; the separate window can be used in full screen; 10 more examples; the kit check
  also describes LCD, LEDs, level meter, motor, speaker, keypad and A/D converter.
- **3.0:** the simulator.
- **2.0:** Linux version (GTK 3) next to the Windows one.
- **1.x:** first Windows versions.

## Build from source

See [BUILD.md](BUILD.md).

## License and credits

MIT, see [LICENSE](LICENSE), for everything in this repository except:

- `jwasm/`: the JWasm assembler, unchanged, under the
  [Sybase Open Watcom Public License 1.0](jwasm/License.html). It is also built into
  the program. By using, changing or sharing it you accept that license; if you do
  not accept it, do not use it.
- `src/kitfont.h`: the Hershey fonts, free for any use as long as the notes at the
  top of the file stay.

This is a students' project. It is not made or supported by the maker of the MDA-8086 kit.
