/* kitcheck.h - second half of the kit check after Assemble: the program runs on the virtual kit and
 * everything besides the dot matrix and the 7-segment is described (LCD, LEDs, level meter, motor,
 * speaker, keypad, A/D converter, interrupts). */
#ifndef KITCHECK_H
#define KITCHECK_H
/* text for the output pane, '\n' separated; lines that start with '!' are warnings. malloc'd */
char *kit_device_text(const unsigned char *code, int len, unsigned base, double seconds);
#endif
