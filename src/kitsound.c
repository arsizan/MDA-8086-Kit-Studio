/* kitsound.c - see kitsound.h. Windows: waveOut (winmm.dll, loaded when the first sound comes).
 * Linux: ALSA (libasound.so.2, loaded the same way; PulseAudio and PipeWire answer there too). */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#else
#include <dlfcn.h>
#endif
#include <string.h>
#include "kitsound.h"
#include "kitvm.h"

#define LEAD (VM_AUDIO_RATE / 12)        /* silence in front of a sound: room for a late timer */

/* the speaker is silent most of the time: then the sound card is left alone */
static int quiet = 1 << 20;              /* samples of silence so far */

static int loud(const short *pcm, int n)
{
    int i, max = 0;
    for (i = 0; i < n; i++) { int a = pcm[i] < 0 ? -pcm[i] : pcm[i]; if (a > max) max = a; }
    return max > 60;
}

#ifdef _WIN32
#define NBUF 24
#define LEN  2048
static HMODULE lib;
static HWAVEOUT dev;
static int state;                        /* 0 = not tried, 1 = works, -1 = does not work */
static WAVEHDR hdr[NBUF];
static short data[NBUF][LEN];
static MMRESULT (WINAPI *p_open)(HWAVEOUT *, UINT, const WAVEFORMATEX *, DWORD_PTR, DWORD_PTR, DWORD);
static MMRESULT (WINAPI *p_prepare)(HWAVEOUT, WAVEHDR *, UINT);
static MMRESULT (WINAPI *p_free)(HWAVEOUT, WAVEHDR *, UINT);
static MMRESULT (WINAPI *p_write)(HWAVEOUT, WAVEHDR *, UINT);
static MMRESULT (WINAPI *p_reset)(HWAVEOUT);
static MMRESULT (WINAPI *p_close)(HWAVEOUT);

static void start(void)
{
    WAVEFORMATEX f;
    int i;
    state = -1;
    lib = LoadLibraryA("winmm.dll");
    if (!lib) return;
    p_open = (MMRESULT (WINAPI *)(HWAVEOUT *, UINT, const WAVEFORMATEX *, DWORD_PTR, DWORD_PTR, DWORD))GetProcAddress(lib, "waveOutOpen");
    p_prepare = (MMRESULT (WINAPI *)(HWAVEOUT, WAVEHDR *, UINT))GetProcAddress(lib, "waveOutPrepareHeader");
    p_free = (MMRESULT (WINAPI *)(HWAVEOUT, WAVEHDR *, UINT))GetProcAddress(lib, "waveOutUnprepareHeader");
    p_write = (MMRESULT (WINAPI *)(HWAVEOUT, WAVEHDR *, UINT))GetProcAddress(lib, "waveOutWrite");
    p_reset = (MMRESULT (WINAPI *)(HWAVEOUT))GetProcAddress(lib, "waveOutReset");
    p_close = (MMRESULT (WINAPI *)(HWAVEOUT))GetProcAddress(lib, "waveOutClose");
    if (!p_open || !p_prepare || !p_free || !p_write || !p_reset || !p_close) return;
    memset(&f, 0, sizeof f);
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = 1;
    f.nSamplesPerSec = VM_AUDIO_RATE;
    f.wBitsPerSample = 16;
    f.nBlockAlign = 2;
    f.nAvgBytesPerSec = VM_AUDIO_RATE * 2;
    if (p_open(&dev, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) return;
    for (i = 0; i < NBUF; i++) hdr[i].dwFlags = WHDR_DONE;
    state = 1;
}

static void send(const short *pcm, int n)        /* pcm = NULL: silence */
{
    int i, waiting = 0;
    for (i = 0; i < NBUF; i++) if (!(hdr[i].dwFlags & WHDR_DONE)) waiting++;
    if (waiting > 9) return;                     /* the card is slower than the kit: drop a piece */
    while (n > 0) {
        int m = n < LEN ? n : LEN;
        for (i = 0; i < NBUF && !(hdr[i].dwFlags & WHDR_DONE); i++) {}
        if (i == NBUF) return;                   /* the card is behind: drop it */
        if (pcm) { memcpy(data[i], pcm, (size_t)m * 2); pcm += m; } else memset(data[i], 0, (size_t)m * 2);
        if (hdr[i].dwFlags & WHDR_PREPARED) p_free(dev, &hdr[i], sizeof hdr[i]);
        memset(&hdr[i], 0, sizeof hdr[i]);
        hdr[i].lpData = (LPSTR)data[i];
        hdr[i].dwBufferLength = (DWORD)m * 2;
        if (p_prepare(dev, &hdr[i], sizeof hdr[i]) != MMSYSERR_NOERROR ||
            p_write(dev, &hdr[i], sizeof hdr[i]) != MMSYSERR_NOERROR) { hdr[i].dwFlags |= WHDR_DONE; return; }
        n -= m;
    }
}

void kitsound_close(void)
{
    if (state == 1) { p_reset(dev); p_close(dev); }
    state = -1;
}

#else
static void *lib, *dev;
static int state;
static int (*p_open)(void **, const char *, int, int);
static int (*p_params)(void *, int, int, unsigned, unsigned, int, unsigned);
static long (*p_write)(void *, const void *, unsigned long);
static int (*p_prepare)(void *);
static int (*p_close)(void *);
typedef void (*Handler)(const char *file, int line, const char *function, int err, const char *fmt, ...);
static int (*p_handler)(Handler);

/* no messages on the terminal when there is no sound card */
static void hush(const char *file, int line, const char *function, int err, const char *fmt, ...)
{ (void)file; (void)line; (void)function; (void)err; (void)fmt; }

static void start(void)
{
    state = -1;
    lib = dlopen("libasound.so.2", RTLD_NOW);
    if (!lib) return;
    *(void **)&p_open = dlsym(lib, "snd_pcm_open");
    *(void **)&p_params = dlsym(lib, "snd_pcm_set_params");
    *(void **)&p_write = dlsym(lib, "snd_pcm_writei");
    *(void **)&p_prepare = dlsym(lib, "snd_pcm_prepare");
    *(void **)&p_close = dlsym(lib, "snd_pcm_close");
    if (!p_open || !p_params || !p_write || !p_prepare || !p_close) return;
    *(void **)&p_handler = dlsym(lib, "snd_lib_error_set_handler");
    if (p_handler) p_handler(hush);
    if (p_open(&dev, "default", 0 /* playback */, 1 /* do not wait */) < 0) { dev = NULL; return; }
    if (p_params(dev, 2 /* S16_LE */, 3 /* interleaved */, 1, VM_AUDIO_RATE, 1, 160000) < 0) { p_close(dev); dev = NULL; return; }
    state = 1;
}

static void send(const short *pcm, int n)
{
    static const short none[1024];
    while (n > 0) {
        int m = pcm ? n : n < 1024 ? n : 1024;
        long k = p_write(dev, pcm ? pcm : none, (unsigned long)m);
        if (k == -32) {                          /* it ran empty: start again */
            if (p_prepare(dev) < 0) return;
            k = p_write(dev, pcm ? pcm : none, (unsigned long)m);
        }
        if (k <= 0) return;                      /* full, or gone: drop it */
        if (pcm) pcm += k;
        n -= (int)k;
    }
}

void kitsound_close(void)
{
    if (state == 1) p_close(dev);
    state = -1;
}
#endif

void kitsound_play(const short *pcm, int n)
{
    int was = quiet;
    if (loud(pcm, n)) quiet = 0;
    else if (quiet < 1 << 20) quiet += n;
    if (quiet > VM_AUDIO_RATE / 2) return;
    if (state == 0) start();
    if (state != 1) return;
    if (was > VM_AUDIO_RATE / 2) send(NULL, LEAD);
    send(pcm, n);
}
