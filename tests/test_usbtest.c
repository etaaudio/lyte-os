/* The USB test card's playing half against test_usb.c's pretend DAC, with a known speed and a known "must be there this early".
 * SPDX-License-Identifier: MIT */
#define PRETEND_ONLY
#define QUICK_S 3
#define LONG_S 15
#include "test_usb.c"
#include <math.h>
#include <sched.h>

static uint64_t from, unplug_at;
static ssize_t f_pread(int fd, char *b, size_t n, off_t o)   /* the kernel's line: microframe, times dry, threshold */
{
    assert(fd == 78 && !o);
    run_to(T + 5000);
    if (T > unplug_at) unplugged = true;
    return snprintf(b, n, "%u %llu 1\n", (unsigned)((double)(T - from) / (125000 * (1 - usb_ppm * 1e-6))) & 0x3fff, underruns);
}
static int f_open2(const char *path, int flags) { return strstr(path, "/parameters/lyte") ? 78 : f_open(path, flags); }
#undef open
#define open f_open2
#define pread f_pread
#define sched_setaffinity(a, b, c) 0
#define main card_main
#include "../usbtest/usbtest.c"
#undef main

int main(void)
{
    static __typeof__(*S) s;
    S = &s;
    memcpy(desc, good, desc_n = sizeof good);
    T = from = 1000 * MS;
    pieces = 1;
    need_ns = 400000;   /* 3.2 microframes: 0.5 ms is just enough, 0.25 ms never */
    dac_ppm = 80;
    usb_ppm = -40;
    rate_now = 48000;
    unplug_at = T + 110000 * MS;
    assert(play() == 1 && strstr(s.why, "DAC lost"));
    for (int i = 0; i < LEVELS; i++) printf("%s ms: dry %u, %s\n", ms[i], s.r[i].dry, s.lasted[i] ? "lasted" : "-");
    printf("DAC %+.2f+-%.2f, USB %+.2f+-%.2f ppm, %u bad\n", s.dac_ppm, s.dac_off, s.usb_ppm, s.usb_off, s.bad);
    for (int i = 0; i < 5; i++) assert(!s.r[i].dry && s.lasted[i]);
    assert(s.r[6].dry >= 5 && s.r[7].dry >= 5 && !s.lasted[6] && !s.lasted[7]);
    assert(fabs(s.dac_ppm - 80) < 1.5 && s.dac_off < .5);   /* its figure comes in steps of 2.8 ppm */
    assert(fabs(s.usb_ppm + 40) < 1 && s.usb_off < 1);
    printf("ok USB test card: finds how early, and both clocks' ppm\n");
    return 0;
}
