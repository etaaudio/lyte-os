/* How late can sound be handed to the USB chip? Keeps `level` microframes (0.125 ms) of sound queued, no more, and counts how
 * often that ran out. No system calls: the program supplies hw_*, so tests/test_late.c can stand in for the chip.
 * The chip's own counter says which microframe is playing. Finished packets are reported only every 10 ms, so where the
 * first packet started is learned: at a report, "now minus how many are done", the smallest seen. SPDX-License-Identifier: MIT */
#ifndef LATE_H
#define LATE_H
#include <stdbool.h>
#include <stdint.h>

typedef struct { unsigned mf, dry; } hw_state;   /* 14-bit microframe counter; times the chip said it ran out */
bool hw_look(hw_state *s);
bool hw_send(void);          /* one more microframe of silence; false: the DAC is gone */
int hw_done(void);           /* packets finished since the last call; -1: the DAC is gone */
uint64_t hw_ns(void);

enum { LATE_DEEP = 80, LATE_UNSURE = 40, LATE_LEARN = 2400, LATE_POOL = 256 };   /* microframes; LEARN: 0.3 s, some 30 reports */

typedef struct { unsigned dry, pause_us; double seconds; } late_result;

static struct {
    int64_t now, start, sent, done, since;   /* start: the microframe of packet 0, if none was ever late */
    int64_t low, low_from;                   /* the same as start, over the last LATE_LEARN: it rises if one was */
    unsigned mf, dry;
    uint64_t ns;
} L;

static void late_learn(void)   /* all that was sent may have played: queue plenty, then find out where we are */
{
    L.start = L.now - L.sent + LATE_UNSURE;
    L.since = L.low_from = L.now;
    L.low = INT64_MAX;
}

static bool late_begin(void)
{
    hw_state s;
    if (!hw_look(&s)) return false;
    L = (__typeof__(L)){ .mf = s.mf, .dry = s.dry, .ns = hw_ns() };
    late_learn();
    return true;
}

/* Runs for `seconds`, or until it ran dry `most` times. Adds to *r. False: the DAC is gone. */
static bool late_run(int level, double seconds, unsigned most, late_result *r)
{
    int64_t from = -1;
    unsigned dry = 0;
    L.since = L.low_from = L.now;   /* deep first, also between levels */
    L.low = INT64_MAX;
    for (;;) {
        hw_state s;
        if (!hw_look(&s)) return false;
        uint64_t ns = hw_ns();
        unsigned pause = (unsigned)((ns - L.ns) / 1000);
        L.ns = ns;
        L.now += (s.mf - L.mf) & 0x3fff;
        L.mf = s.mf;
        int n = hw_done();
        if (n < 0) return false;
        if (n) {
            L.done += n;
            if (L.now - L.done < L.low) L.low = L.now - L.done;
            if (L.low < L.start) L.start = L.low;
        }
        bool counting = from >= 0, late = s.dry != L.dry;
        if (L.now - L.low_from >= LATE_LEARN) {
            late |= counting && L.low != INT64_MAX && L.low >= L.start + 2;   /* a chip that doesn't say so */
            L.low = INT64_MAX;
            L.low_from = L.now;
        }
        L.dry = s.dry;
        if (late) {
            if (counting) { dry++; r->dry++; }
            late_learn();
        }
        bool ready = L.now - L.since >= LATE_LEARN;
        int64_t ahead = L.start + L.sent - L.now;
        if (!counting && ready && ahead <= level) { from = L.now; counting = true; }
        if (counting) {
            if (pause > r->pause_us) r->pause_us = pause;
            if (dry >= most || (double)(L.now - from) >= seconds * 8000) { r->seconds += (double)(L.now - from) / 8000; return true; }
        }
        for (int want = ready ? level : LATE_DEEP; ahead < want && L.sent - L.done < LATE_POOL; ahead++, L.sent++) if (!hw_send()) return false;
    }
}
#endif
