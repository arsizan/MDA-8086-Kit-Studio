/* kitsound.h - plays the sound of the kit's speaker (16 bit mono, VM_AUDIO_RATE). No sound card or
 * no sound system: nothing is heard, nothing else happens. */
#ifndef KITSOUND_H
#define KITSOUND_H
void kitsound_play(const short *pcm, int n);     /* called about every 30 ms; never waits */
void kitsound_close(void);
#endif
