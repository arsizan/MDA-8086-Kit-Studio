/* kitvport.c - see kitvport.h. One ring for each direction; each has one writer and one reader,
 * so no locks are needed (the ends are in two threads). */
#include "kitvport.h"

#define SIZE 16384                       /* a power of 2 */
typedef struct { volatile unsigned rd, wr; unsigned char b[SIZE]; } Ring;
static Ring to_kit, to_pc;
static volatile int in_use;

static int put(Ring *r, const unsigned char *s, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        unsigned w = r->wr;
        if (w - r->rd >= SIZE) break;
        r->b[w % SIZE] = s[i];
        __sync_synchronize();
        r->wr = w + 1;
    }
    return i;
}

static int get(Ring *r, unsigned char *s, int max)
{
    int i;
    for (i = 0; i < max; i++) {
        unsigned q = r->rd;
        if (q == r->wr) break;
        __sync_synchronize();
        s[i] = r->b[q % SIZE];
        __sync_synchronize();
        r->rd = q + 1;
    }
    return i;
}

int vport_open(void)
{
    if (__sync_lock_test_and_set(&in_use, 1)) return 0;
    vport_flush();
    return 1;
}

void vport_close(void) { __sync_lock_release(&in_use); }
int vport_in_use(void) { return in_use; }
int vport_write(const char *buf, int n) { return put(&to_kit, (const unsigned char *)buf, n); }
int vport_read(char *buf, int max) { return get(&to_pc, (unsigned char *)buf, max); }
void vport_flush(void) { unsigned char b[64]; while (get(&to_pc, b, sizeof b) > 0) {} }

int vport_next(void)
{
    unsigned char b;
    return get(&to_kit, &b, 1) ? b : -1;
}

void vport_answer(const unsigned char *buf, int n) { put(&to_pc, buf, n); }
