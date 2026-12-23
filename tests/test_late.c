/* usbtest/late.h against a pretend USB chip that must have a packet `need` microframes before it plays, reports finished ones
 * every 80, and takes up to 9 to start again. SPDX-License-Identifier: MIT */
#include "../usbtest/late.h"
#include <stdio.h>
#undef NDEBUG
#include <assert.h>

static double T;   /* microframes */
static int need, told, says, stall_every;
static int64_t queued, finished, reported, next_at;   /* next_at: the microframe of the next packet to play; -1: stopped */
static unsigned dry, tick, real_dry;
static bool started;

static void chip(void)   /* up to T */
{
    static int64_t at;
    if (T < 1) at = 0;
    for (; at <= (int64_t)T; at++) {
        if (next_at == at) {
            if (finished < queued) { finished++; next_at++; }
            else { next_at = -1; real_dry++; dry += (unsigned)says; }
        }
        if (at % 80 == 0) reported = finished;
    }
}
bool hw_look(hw_state *s)
{
    T += .02;   /* one turn of the loop: 2.5 us */
    if (stall_every && ++tick % (unsigned)stall_every == 0) T += 3;   /* something held it up for 0.375 ms */
    chip();
    *s = (hw_state){ (unsigned)(int64_t)T & 0x3fff, dry };
    return true;
}
bool hw_send(void)
{
    int64_t play = next_at + (queued - finished);
    if (next_at >= 0 && play - (int64_t)T < need) { next_at = -1; real_dry++; dry += (unsigned)says; finished = queued; }   /* too late for the chip */
    queued++;
    if (next_at < 0) { next_at = (int64_t)T + need + 5; started = true; }
    return true;
}
int hw_done(void) { int n = (int)(reported - told); told += n; return n; }
uint64_t hw_ns(void) { return (uint64_t)(T * 125000); }

static late_result go(int level, int needs, int speaks, int stall)
{
    T = 0; need = needs; says = speaks; stall_every = stall; told = 0; queued = finished = reported = 0; next_at = -1; dry = tick = real_dry = 0; started = false;
    late_result r = { 0 };
    assert(late_begin() && late_run(level, 5, 20, &r) && started);
    return r;
}

int main(void)
{
    for (int says_so = 0; says_so < 2; says_so++) {
        for (int n = 0; n <= 8; n++)
            for (int l = 1; l <= 24; l++) {
                late_result r = go(l, n, says_so, 0);
                if (l >= n + 2) assert(!r.dry && !real_dry && r.seconds > 4.9);   /* enough: never dry */
                if (l < n - 1) assert(r.dry >= 5);                                  /* too little: always found */
            }
        late_result r = go(8, 1, says_so, 200000);   /* held up 0.375 ms now and then: 1 ms outlasts that ... */
        assert(!r.dry && r.pause_us >= 370);
        r = go(3, 1, says_so, 200000);               /* ... and 0.375 ms doesn't */
        assert(r.dry && r.pause_us >= 370);
    }
    printf("ok how late: a chip needing 0 to 8 microframes is told apart, whether or not it says it ran dry\n");
    return 0;
}
