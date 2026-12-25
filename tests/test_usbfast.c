/* rx/usb.c in fast mode against test_usb.c's pretend DAC: knows what is playing, and recovers after running dry. SPDX-License-Identifier: MIT */
#define PRETEND_ONLY
#include "test_usb.c"
static uint64_t from;
static bool says = true;
static unsigned long long told, told_at;   /* the chip says that it ran out with its next report, not at once */
static ssize_t f_pread(int fd, char *b, size_t n, off_t o)
{
    assert(fd == 78 && !o);
    run_to(T + 5000);
    if (irqs != told_at) { told_at = irqs; told = underruns; }
    return snprintf(b, n, "%u %llu 1\n", (unsigned)((double)(T - from) / (125000 * (1 - usb_ppm * 1e-6))) & 0x3fff, says ? told : 0);
}
static int f_open2(const char *path, int flags) { return strstr(path, "/parameters/lyte") ? 78 : f_open(path, flags); }
#undef open
#define open f_open2
#define pread f_pread
#include "../rx/usb.c"

/* Keeps `keep` ns queued. Returns the worst error in what it thinks is queued: over what there is, and under. */
static double over, under;
static void run(double secs, int64_t keep)
{
    uint64_t end = T + (uint64_t)(secs * 1e9);
    uint32_t n;
    over = under = 0;
    while (T < end) {
        assert(usb_collect());
        while (usb_left_ns() < keep && usb_piece(&n) && usb_send()) {}
        double e = ((double)usb_left_ns() - (double)(busy_until > T ? busy_until - T : 0)) / 1e6;
        if (e > over) over = e;
        if (-e > under) under = -e;
    }
}

int main(int argc, char **argv)
{
    need_ns = 100000;
    pieces = argc > 1 ? atoi(argv[1]) : 1;   /* packets in one: 1 is 0.125 ms, 16 is 2 ms */
    for (int i = 0; i < 12; i++) {
        const double most = .27 + .125 * (pieces - 1);
        const uint64_t hold = 3 * MS + (uint64_t)(pieces - 1) * 500000;   /* longer than what can be queued */
        every = i < 6 ? 16 * MS : MS;   /* by interrupt, or collected by the sound core itself (kernel/0004-*.patch) */
        memcpy(desc, good, desc_n = sizeof good);
        says = i % 2;
        usb_ppm = i % 6 < 2 ? 0 : i % 6 < 4 ? 160 : -160;
        dac_ppm = 80;
        T = 1000 * MS; from = T - 77000;
        busy_until = fb_until = last_irq = reported = 0; nq = alt_set = 0; underruns = told = 0; rate_now = 48000;
        start_ns = (uint64_t)(i % 6 + 1) * MS / 4;
        usb_block((unsigned)pieces * 125);
        assert(usb_fast() && usb_open() && usb_start(4, 44100) && usb_settle() && F.sure);
        run(5, 500000);
        printf("pieces of %g ms, USB %+.0f ppm: thinks at most %.2f ms too much, %.2f too little, dry %u\n", pieces * .125, usb_ppm, over, under, u.n.dry);
        assert(over < .06 && under < most && !u.n.dry && !underruns);
        uint64_t f = u.n.frames, fb = u.n.feedback, k = irqs;
        run(5, 750000);
        assert((double)(irqs - k) < 5e9 / (double)every + 2);
        assert(u.n.feedback - fb > 5 * 245);   /* the DAC's feedback never pauses: one every 4 ms */
        assert((double)(u.n.frames - f) > 5 * 44100 * .995 && (double)(u.n.frames - f) < 5 * 44100 * 1.005);
        run_to(T + hold);   /* held up for longer than what is queued */
        run(1, 750000);
        assert(underruns == 1 && u.n.dry == 1 && over < .06);   /* noticed once; never thinks there is more than there is */
        run(3, 750000);
        assert(over < .06 && under < most && u.n.dry == 1);
        for (int k = 1; k <= 40; k++) {   /* whenever the next report comes, running out counts once */
            run(.4 + k * .0004, 750000);
            run_to(T + hold);
        }
        run(1, 750000);
        fprintf(stderr, "held up 41 times: ran out %llu times, noticed %u; thinks at most %.2f ms too much, %.2f too little\n", underruns, u.n.dry, over, under);
        assert(underruns == 41 && u.n.dry == 41 && over < .06);
        assert(usb_start(2, 48000) && usb_settle());   /* another format */
        run(2, 500000);
        assert(over < .06 && under < most && !u.n.dry && !u.n.bad);
        usb_close();
    }
    puts("ok USB output in fast mode");
    return 0;
}
