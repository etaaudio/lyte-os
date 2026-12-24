/* rx/usb.c against a pretend DAC: 1 ms pieces play one after another in pretend time, and finished ones are
 * reported at most every 10 ms, as the Pi's USB chip should do. SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/usbdevice_fs.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>
#undef NDEBUG
#include <assert.h>

static const uint8_t good[] = {
    18, 1, 0, 2, 0xef, 2, 1, 64, 0x34, 0x12, 0x78, 0x56, 0, 1, 1, 2, 0, 1,   /* device */
    9, 2, 0, 0, 2, 1, 0, 0x80, 50,                                            /* configuration */
    9, 4, 0, 0, 0, 1, 1, 0x20, 0,                                             /* audio control */
    8, 0x24, 0x0a, 9, 3, 7, 0, 0,                                             /* clock source 9 */
    17, 0x24, 2, 1, 1, 1, 0, 9, 2, 3, 0, 0, 0, 0, 0, 0, 0,                    /* input terminal 1, clock 9 */
    9, 4, 1, 0, 0, 1, 2, 0x20, 0,                                             /* streaming, off */
    9, 4, 1, 1, 2, 1, 2, 0x20, 0,                                             /* streaming, setting 1 */
    16, 0x24, 1, 1, 0, 1, 1, 0, 0, 0, 2, 3, 0, 0, 0, 0,                       /* PCM, 2 channels, terminal 1 */
    6, 0x24, 2, 1, 4, 32,                                                     /* 32 bits in 4 bytes */
    7, 5, 0x01, 0x05, 112, 0, 1,                                              /* sound out, every microframe */
    7, 5, 0x81, 0x11, 4, 0, 4,                                                /* feedback, every 1 ms */
    9, 4, 1, 2, 2, 1, 2, 0x20, 0,                                             /* streaming, setting 2: 16 bits */
    16, 0x24, 1, 1, 0, 1, 1, 0, 0, 0, 2, 3, 0, 0, 0, 0,
    6, 0x24, 2, 1, 2, 16,
    7, 5, 0x01, 0x05, 104, 0, 1,
    7, 5, 0x81, 0x11, 4, 0, 4,
};
static uint8_t desc[sizeof good + 9];
static size_t desc_n;

#define MS 1000000ull
static uint64_t T, busy_until, fb_until, last_irq, reported;   /* reported: what the program has been told about */
static struct { struct usbdevfs_urb *u; uint64_t end; } q[400];
static int nq, alt_set;
static uint32_t rate_now;
static int pin;     /* the clock selector's input; -1: any answer, for damaged ones */
static int picky;   /* 1: refuses to be asked for more rates than it has; 2: won't say at all */
static bool unplugged;
static int pieces = 8;             /* packets in each transfer of sound */
static uint64_t need_ns;           /* how long before it plays sound must be there */
static uint64_t start_ns = MS / 2;   /* from queueing the first piece to it playing */
static double dac_ppm, usb_ppm;
static uint64_t every = 10 * MS;   /* between two reports */
static unsigned long long irqs, underruns;
static unsigned cancelled;   /* transfers cut off by a change of format */

static uint64_t next_irq(void)   /* the first moment there is something to report and the 10 ms have passed */
{
    uint64_t e = UINT64_MAX;
    for (int i = 0; i < nq; i++) if (q[i].end > reported && q[i].end < e) e = q[i].end;
    return e == UINT64_MAX || e > last_irq + every ? e : last_irq + every;
}
static void run_to(uint64_t t)
{
    for (uint64_t e; (e = next_irq()) <= t;) { last_irq = reported = e; irqs++; }
    T = t;
}
static int f_ioctl(int fd, unsigned long req, ...)
{
    va_list a;
    va_start(a, req);
    void *p = va_arg(a, void *);
    va_end(a);
    assert(fd == 77);
    if (unplugged) { errno = ENODEV; return -1; }
    switch (req) {
    case USBDEVFS_GET_SPEED: return 3;
    case USBDEVFS_CLAIMINTERFACE: assert(*(unsigned *)p < 2); return 0;
    case USBDEVFS_SETINTERFACE: assert(((struct usbdevfs_setinterface *)p)->interface == 1); alt_set = (int)((struct usbdevfs_setinterface *)p)->altsetting;
        cancelled += (unsigned)nq;
        for (int i = 0; i < nq; i++) q[i].end = 0;   /* ends what is under way */
        busy_until = fb_until = 0;
        return 0;
    case USBDEVFS_CONTROL: {
        struct usbdevfs_ctrltransfer *c = p;
        if (pin && c->wLength == 1) {
            if (pin > 0) assert(c->wIndex == (7 << 8 | 0) && c->bRequestType == 0xa1 && c->bRequest == 1 && c->wValue == 0x0100);
            if (pin == 3) { errno = EPIPE; return -1; }
            *(uint8_t *)c->data = (uint8_t)(pin < 0 ? rand() : pin);
            return 1;
        }
        assert(c->wIndex == (9 << 8 | 0));
        if (c->bRequest == 2) {   /* its rates: 44.1 to 96 kHz, one by one */
            uint8_t *r = c->data;
            uint32_t v[4] = { 44100, 48000, 88200, 96000 };
            if (picky == 2 || (picky == 1 && c->wLength > 2 + 4 * 12)) { errno = EPIPE; return -1; }
            if (c->wLength == 2) { r[0] = 4; r[1] = 0; return 2; }
            memset(r, 0, 2 + 4 * 12);
            r[0] = 4;
            for (int i = 0; i < 4; i++) { memcpy(r + 2 + 12 * i, v + i, 4); memcpy(r + 6 + 12 * i, v + i, 4); }
            return 2 + 4 * 12;
        }
        assert(c->wLength == 4);
        if (c->bRequestType == 0x21) {
            uint32_t want;
            memcpy(&want, c->data, 4);
            if (want <= 96000) rate_now = want;
        } else memcpy(c->data, &rate_now, 4);
        return 4;
    }
    case USBDEVFS_SUBMITURB: {
        struct usbdevfs_urb *u = p;
        assert(nq < 400 && alt_set);
        bool in = u->endpoint & 0x80;
        uint64_t *b = in ? &fb_until : &busy_until;
        int sum = 0;
        for (int i = 0; i < u->number_of_packets; i++) {
            sum += (int)u->iso_frame_desc[i].length;
            assert(in ? u->iso_frame_desc[i].length == 4 : u->iso_frame_desc[i].length <= 112 && u->iso_frame_desc[i].length % (alt_set == 1 ? 8 : 4) == 0);
        }
        assert(sum == u->buffer_length && sum <= 8192);
        if (!in) { assert(u->number_of_packets == pieces); for (int i = 0; i < sum; i++) assert(!((uint8_t *)u->buffer)[i]); }
        if (*b < T + (in ? 0 : need_ns)) { underruns += !in && *b; *b = T + start_ns; }
        *b += (uint64_t)((in ? 4e6 : 125e3 * pieces) * (1 - usb_ppm * 1e-6) + .5);
        q[nq].u = u;
        q[nq++].end = *b;
        return 0;
    }
    case USBDEVFS_REAPURBNDELAY:
        for (int i = 0; i < nq; i++) if (q[i].end <= reported) {
            struct usbdevfs_urb *u = q[i].u;
            u->status = 0;
            uint32_t v = (uint32_t)(rate_now * (1 + dac_ppm * 1e-6) * 65536 / 8000 + .5);
            for (int k = 0; k < u->number_of_packets; k++) {
                u->iso_frame_desc[k].status = 0;
                u->iso_frame_desc[k].actual_length = u->iso_frame_desc[k].length;
                if (u->endpoint & 0x80) memcpy((uint8_t *)u->buffer + 4 * k, &v, 4);
            }
            memmove(q + i, q + i + 1, (size_t)(--nq - i) * sizeof *q);
            *(struct usbdevfs_urb **)p = u;
            return 0;
        }
        errno = EAGAIN;
        return -1;
    }
    assert(!"unexpected ioctl");
    return -1;
}
static bool red;     /* a second one on USB: the HoloAudio Red's own */
static char last;    /* which was opened last */
static int f_open(const char *path, int flags)
{
    (void)flags;
    if (unplugged || (strcmp(path, "/dev/bus/usb/001/003") && (!red || strcmp(path, "/dev/bus/usb/001/004")))) return -1;
    last = path[strlen(path) - 1];
    return 77;
}
static int f_close(int fd) { assert(fd == 77); nq = 0; return 0; }
static ssize_t f_read(int fd, void *b, size_t n) { assert(fd == 77 && n >= desc_n); memcpy(b, desc, desc_n); if (last == '4') memcpy((uint8_t *)b + 8, "\x2a\x15\xc0\x87", 4); return (ssize_t)desc_n; }
static void *f_mmap(void *a, size_t n, int pr, int fl, int fd, off_t o) { (void)a; (void)pr; (void)fl; (void)fd; (void)o; return calloc(1, n); }
static int f_munmap(void *p, size_t n) { (void)n; free(p); return 0; }
static int f_glob(glob_t *g)
{
    static char *v[] = { "/dev/bus/usb/001/001", "/dev/bus/usb/001/003", "/dev/bus/usb/001/004" };
    g->gl_pathc = red ? 3 : 2;
    g->gl_pathv = v;
    return 0;
}
static int f_clock(clockid_t c, struct timespec *t) { (void)c; t->tv_sec = (time_t)(T / 1000000000); t->tv_nsec = (long)(T % 1000000000); return 0; }
static int f_ppoll(struct pollfd *p, nfds_t n, const struct timespec *d, const sigset_t *m)
{
    (void)p; (void)n; (void)m;
    uint64_t end = T + (uint64_t)d->tv_sec * 1000000000 + (uint64_t)d->tv_nsec, e = next_irq();
    for (int i = 0; i < nq; i++) if (q[i].end <= reported) return 1;
    run_to(e < end ? e : end);
    return 1;
}
static int f_sleep(const struct timespec *d, struct timespec *r) { (void)r; run_to(T + (uint64_t)d->tv_nsec); return 0; }

static int f_fstat(int fd, struct stat *s) { (void)fd; (void)s; return -1; }
#define fstat f_fstat
#define ioctl f_ioctl
#define open f_open
#define close f_close
#define read f_read
#define mmap f_mmap
#define munmap f_munmap
#define glob(a, b, c, g) f_glob(g)
#define globfree(g) ((void)(g))
#define clock_gettime f_clock
#define ppoll f_ppoll
#define nanosleep f_sleep
#ifndef PRETEND_ONLY   /* tests/test_usbtest.c */
#include "../rx/usb.c"

static void fresh(void)
{
    if (u.fd >= 0) let_go();
    memcpy(desc, good, desc_n = sizeof good);
    T = 1000 * MS;
    busy_until = fb_until = last_irq = reported = 0;
    nq = alt_set = 0;
    irqs = underruns = 0;
    rate_now = 48000;
    unplugged = false;
}

static bool usb_add_silence(void) { uint32_t n; return usb_piece(&n) && usb_send(); }

/* The receiver's loop for `secs`, each wake-up `late` ns late. Returns the worst error in how much is queued. */
static double run(double secs, uint64_t late)
{
    uint64_t end = T + (uint64_t)(secs * 1e9);
    double worst = 0;
    while (T < end) {
        while (usb_left_ns() < 14 * (int64_t)MS && usb_add_silence()) {}
        double e = (double)usb_left_ns() - (double)(busy_until - T);
        if (e < 0) e = -e;
        if (T > 1100 * MS && e > worst) worst = e;
        usb_wait(T + 100 * MS);
        run_to(T + late);
        assert(usb_collect());
    }
    return worst / 1e6;
}

int main(void)
{
    static const double ppms[] = { 0, 200, -200, 0, 0 }, usb[] = { 0, 0, 0, 100, -100 };
    for (int i = 0; i < 5; i++) {   /* follows the DAC's own clock, and the USB chip's */
        fresh();
        dac_ppm = ppms[i];
        usb_ppm = usb[i];
        start_ns = i % 2 ? MS / 10 : MS * 95 / 100;
        assert(usb_open() && usb_start(4, 44100) && rate_now == 44100);
        run(1, 0);
        uint64_t f = u.n.frames;
        unsigned long long k = irqs;
        double worst = run(20, 200000), got = (double)(u.n.frames - f) / 20;
        printf("DAC %+.0f, USB %+.0f ppm: %.1f samples a second, %.1f USB interrupts a second, position within %.2f ms, dry %u\n",
               dac_ppm, usb_ppm, got, (double)(irqs - k) / 20, worst, u.n.dry);
        assert(got > 44100 * (1 + dac_ppm * 1e-6) - 30 && got < 44100 * (1 + dac_ppm * 1e-6) + 30);
        assert((double)(irqs - k) / 20 > 90 && (double)(irqs - k) / 20 < 105 && !u.n.dry && !underruns && !u.n.bad && worst < 1.3);
    }
    usb_ppm = 0;
    start_ns = MS / 2;
    fresh();   /* wake-ups 2 ms late are still in time; 8 ms late is noticed, and it goes on */
    assert(usb_open() && usb_start(4, 44100));
    run(5, 2 * MS);
    assert(!u.n.dry);
    unsigned long long under = underruns;
    run(1, 8 * MS);
    printf("8 ms late: ran dry %u times, noticed %u\n", (unsigned)(underruns - under), u.n.dry);
    assert(u.n.dry && underruns > under);
    unsigned d = u.n.dry;
    run(.2, 0);
    d = u.n.dry;
    run(5, 0);
    assert(u.n.dry == d);
    unplugged = true;
    assert(!usb_collect());
    usb_close();
    assert(!strncmp(usb_why(), "DAC lost: it stopped (", 22));
    assert(!usb_open() && strstr(usb_why(), "; it stopped ("));   /* still says what went wrong */
    unplugged = false;
    assert(usb_open() && usb_start(4, 44100));   /* and back */
    run(1, 0);
    unplugged = true;
    assert(!usb_start(2, 48000) && !strncmp(usb_why(), "DAC lost: could not stop it (", 29));   /* gone while changing format */
    assert(u.fd < 0 && !usb_collect() && !usb_piece(&(uint32_t){ 0 }));

    fresh();   /* what it offers, and changing format while it runs */
    dac_ppm = 0;
    usb_format f[30];
    for (picky = 2; picky >= 0; picky--) {
        if (picky < 2) fresh();
        assert(usb_open() && !strcmp(usb_name(), "USB DAC [1234:5678]") && !*usb_why() && usb_formats(f, 30) == 8);
        if (picky) assert(usb_start(4, 44100) && rate_now == 44100);
    }
    picky = 0;
    assert(f[0].bytes == 2 && f[0].rate == 44100 && f[7].bytes == 4 && f[7].rate == 96000);
    static const struct { uint8_t bytes; uint32_t rate; } to[] = { { 4, 44100 }, { 2, 44100 }, { 4, 96000 }, { 2, 48000 }, { 4, 44100 } };
    cancelled = 0;
    for (int i = 0; i < 5; i++) {
        uint64_t t0 = T;
        assert(usb_start(to[i].bytes, to[i].rate) && rate_now == to[i].rate && alt_set == (to[i].bytes == 4 ? 1 : 2));
        assert(!cancelled && T - t0 < 120 * MS);   /* what was queued has played out */
        run(1.1, 0);
        uint64_t f0 = u.n.frames;
        run(2, 0);
        double got = (double)(u.n.frames - f0) / 2;
        assert(got > to[i].rate * .99 && got < to[i].rate * 1.01 && !u.n.dry && !u.n.bad);
    }
    assert(!usb_start(3, 44100) && !usb_piece(&(uint32_t){ 0 }));   /* 24 bits in 3 bytes: not offered */

    static const uint8_t sel[] = { 9, 0x24, 0x0b, 7, 2, 8, 9, 0, 0 };   /* clock selector 7: input 1 is clock 8, input 2 clock 9 */
    size_t at = 18 + 9 + 9 + 8;   /* before the input terminal, which then runs from the selector */
    for (pin = 2; pin <= 3; pin++) {
        fresh();
        memcpy(desc + at, sel, sizeof sel);
        memcpy(desc + at + sizeof sel, good + at, sizeof good - at);
        desc[at + sizeof sel + 7] = 7;
        desc_n = sizeof good + sizeof sel;
        assert(usb_open() == (pin == 2));   /* clock 9 is the one asked, or the pretend DAC objects; 3: it won't say */
        assert(pin == 2 ? usb_start(4, 44100) && rate_now == 44100 : !!strstr(usb_why(), "which clock"));
    }
    pin = -1;

    fresh();
    red = true;   /* its own comes first, though it is last in the list */
    assert(usb_open() && last == '4' && !strcmp(usb_name(), "USB DAC [1234:5678 152a:87c0]"));
    usb_close();
    red = false;

    fresh();
    desc_n = 18;   /* on USB, but not a DAC: the sender is told what it is */
    assert(!usb_open() && !strncmp(usb_why(), "[1234:5678] no DAC: ", 20));

    for (size_t n = 0; n < sizeof good; n++) {   /* cut short */
        fresh();
        desc_n = n;
        uint8_t *b = malloc(n ? n : 1);
        memcpy(b, good, n);
        find_alts(b, n);
        free(b);
    }
    srand(1);
    for (int i = 0; i < 300000; i++) {   /* damaged */
        uint8_t *b = malloc(sizeof good);
        memcpy(b, good, sizeof good);
        for (int k = rand() % 6 + 1; k--;) b[(size_t)rand() % sizeof good] = (uint8_t)rand();
        u.fd = 77;
        find_clock(b, sizeof good, 1);
        u.fd = -1;
        if (find_alts(b, sizeof good))
            for (int k = 0; k < 3; k++) assert(!u.alt[k].alt || (u.alt[k].out_max <= 1024 && u.alt[k].out_shift <= 3 && u.alt[k].fb_shift <= 5));
        free(b);
    }
    puts("ok USB output");
}
#endif
