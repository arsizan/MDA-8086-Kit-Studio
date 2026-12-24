/* kitvport.h - the serial cable between Kit Studio and its virtual kit. The program that talks to
 * the kit (kitcore, in its own thread) uses it through kitport like any other serial port. */
#ifndef KITVPORT_H
#define KITVPORT_H

#define KP_VIRTUAL "Virtual kit"         /* its name in the list of ports */

/* the PC's end (called by kitport) */
int  vport_open(void);                   /* 0 = in use already */
void vport_close(void);
int  vport_write(const char *buf, int n);
int  vport_read(char *buf, int max);
void vport_flush(void);

/* the kit's end (called by kitpanel) */
int  vport_in_use(void);
int  vport_next(void);                   /* next byte the PC sent, or -1 */
void vport_answer(const unsigned char *buf, int n);

#endif
