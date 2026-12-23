/* The USB test card (./build.sh usbtest), in the receiver's place: plays silence from a second core that never sleeps, and shows
 * senders how late sound can be handed over. docs/designs/fast-mode.md, step 2. SPDX-License-Identifier: MIT */
#include "../rx/usb.c"
#include "../rx/eta.h"
#include "../rx/net.h"
#include "../rx/settings.h"
#include "late.h"
#include <grp.h>
#include <math.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/prctl.h>
#include <sys/wait.h>

#undef MS
#define MS 1000000ull
#ifndef QUICK_S
enum { QUICK_S = 30, LONG_S = 600 };   /* tests/test_usbtest.c is quicker */
#endif
enum { RX_USER = 1000, LEVELS = 8, MOST = 20 };
static const uint8_t level[LEVELS] = { 24, 16, 12, 8, 6, 4, 3, 2 };   /* microframes */
static const char *const ms[LEVELS] = { "3", "2", "1.5", "1", "0.75", "0.5", "0.375", "0.25" };

static struct {   /* shared by the two halves */
    late_result r[LEVELS];
    bool done[LEVELS], lasted[LEVELS];   /* the quick round; 10 minutes without running dry */
    int at;                              /* the level now; -1: none */
    unsigned ist, bad, feedback;
    double dac_ppm, usb_ppm, dac_off, usb_off;   /* off: how far the last 10 s were from it */
             /* the DAC against the USB chip's clock; that against the Pi's; averages since it last ran dry */
    char name[64], why[96];
} *S;

/* ---- the half that plays: alone on core 1 ---- */
static int look = -1;
static xfer pool[LATE_POOL];
static unsigned next, rate;
static int64_t tick;       /* microframes counted, and when the last one began: seen within a few us, so 10 s give better than 1 ppm */
static uint64_t tick_ns;
static int64_t tick_at;    /* the count at tick_ns */

bool hw_look(hw_state *s)
{
    char b[96];
    ssize_t n = pread(look, b, sizeof b - 1, 0);
    if (n <= 0) return false;
    b[n] = 0;
    if (sscanf(b, "%u %u %u", &s->mf, &s->dry, &S->ist) != 3) return false;
    static unsigned was;
    static uint64_t before;
    uint64_t now = now_ns();
    unsigned d = (s->mf - was) & 0x3fff;
    was = s->mf;
    tick += d;
    if (d == 1 && now - before < 10000) tick_ns = now, tick_at = tick;   /* only a tick we were watching for */
    before = now;
    return true;
}
bool hw_send(void)
{
    xfer *x = &pool[next++ % LATE_POOL];
    unsigned stride = u.a->subslot * 2u;
    uint32_t p = u.phase + u.fb, n = p >> 16;
    u.phase = p & 0xffff;
    if (n * stride > u.a->out_max) n = u.a->out_max / stride;
    x->u->iso_frame_desc[0].length = n * stride;
    return submit(x, u.a->ep_out, 1, n * stride);
}
static void clocks(void)   /* after each feedback transfer. The DAC asks for as much as it plays, so in the long run the average is its speed */
{
    static struct { double sum, n; int64_t mf; uint64_t ns; } first, last;
    static double sum;
    if (u.n.feedback == S->feedback || !tick_ns) return;   /* nothing valid in it */
    S->feedback = u.n.feedback;
    sum += u.fb;
    double n = S->feedback, want = rate * 65536. / 8000;
    static unsigned dry;
    static uint64_t calm;   /* for a while after running dry it asks for more (+282 ppm over 10 s on the real one): that isn't its speed */
    if (dry != L.dry) { dry = L.dry; first.ns = 0; calm = tick_ns + 15000 * MS; }
    if (tick_ns < calm) return;
    if (!first.ns) { first.sum = last.sum = sum; first.n = last.n = n; first.mf = last.mf = tick_at; first.ns = last.ns = tick_ns; return; }
    if (tick_ns - last.ns < 10000 * MS) return;
    S->dac_ppm = ((sum - first.sum) / (n - first.n) / want - 1) * 1e6;
    S->usb_ppm = ((double)(tick_at - first.mf) * 125000 / (double)(tick_ns - first.ns) - 1) * 1e6;
    S->dac_off = fabs(((sum - last.sum) / (n - last.n) / want - 1) * 1e6 - S->dac_ppm);
    S->usb_off = fabs(((double)(tick_at - last.mf) * 125000 / (double)(tick_ns - last.ns) - 1) * 1e6 - S->usb_ppm);
    last.sum = sum; last.n = n; last.mf = tick_at; last.ns = tick_ns;
}
int hw_done(void)
{
    struct usbdevfs_urb *b;
    int n = 0;
    while (!ioctl(u.fd, USBDEVFS_REAPURBNDELAY, &b)) {
        xfer *x = b->usercontext;
        u.flight--;
        if (x->fb) { take_fb(x); submit_fb(x); clocks(); continue; }
        S->bad += b->status != 0 || b->iso_frame_desc[0].status != 0;
        n++;
    }
    return errno == EAGAIN && !u.dead ? n : -1;
}
uint64_t hw_ns(void) { return now_ns(); }

static int play(void)
{
    cpu_set_t one;
    CPU_ZERO(&one);
    CPU_SET(1, &one);
    if (sched_setaffinity(0, sizeof one, &one)) { snprintf(S->why, sizeof S->why, "no second core"); return 1; }
    if ((look = open("/sys/module/xhci_hcd/parameters/lyte", O_RDONLY | O_CLOEXEC)) < 0) { snprintf(S->why, sizeof S->why, "no USB clock"); return 1; }
    if (!usb_open()) { snprintf(S->why, sizeof S->why, "%s", usb_why()); return 1; }
    snprintf(S->name, sizeof S->name, "%s", usb_name());
    usb_format f[30];
    unsigned n = usb_formats(f, 30), best = 0;
    for (unsigned i = 0; i < n; i++) if (f[i].rate < f[best].rate || (f[i].rate == f[best].rate && f[i].bytes > f[best].bytes)) best = i;
    _Static_assert(LATE_POOL * 1024 <= USB_PIECES * SLOT, "the feedback's room comes after ours");
    rate = f[best].rate;
    S->feedback = 0;
    if (!usb_start(f[best].bytes, rate)) { snprintf(S->why, sizeof S->why, "%s", usb_why()); return 1; }
    if (u.a->out_shift) { snprintf(S->why, sizeof S->why, "this DAC doesn't take sound every 0.125 ms"); return 1; }
    for (int i = 0; i < LATE_POOL; i++) {
        pool[i].buf = memset(u.mem + (size_t)i * 1024, 0, 1024);
        if (!(pool[i].u = calloc(1, sizeof *pool[i].u + sizeof(struct usbdevfs_iso_packet_desc)))) return 1;
    }
    S->why[0] = 0;
    bool ok = late_begin();
    for (int i = 0; ok && i < LEVELS; i++) {
        if (S->done[i]) continue;   /* it went on after the DAC was away */
        S->at = i;
        ok = late_run(level[i], QUICK_S, MOST, &S->r[i]);
        S->done[i] = ok;
    }
    while (ok)
        for (int i = LEVELS - 1; ok && i >= 0; i--) {   /* the smallest that was clean first: that is the answer */
            if (S->r[i].dry) { if (i) continue; }   /* the largest always runs, so that something does */
            S->at = i;
            unsigned was = S->r[i].dry;
            ok = late_run(level[i], LONG_S, MOST, &S->r[i]);
            S->lasted[i] |= ok && S->r[i].dry == was && !was;
        }
    S->at = -1;
    snprintf(S->why, sizeof S->why, "DAC lost (%d)", errno);
    return 1;
}

/* ---- the half that answers senders: core 0 ---- */
bool rx_output(eta_format f, uint32_t rate) { (void)f; (void)rate; return false; }

static void add(char *t, size_t cap, const char *f, ...) __attribute__((format(printf, 3, 4)));
static void add(char *t, size_t cap, const char *f, ...)
{
    va_list a;
    size_t n = strlen(t);
    va_start(a, f);
    vsnprintf(t + n, cap - n, f, a);
    va_end(a);
}

static void show(unsigned irqs)   /* two lines of up to 64 letters, no spaces, and the DAC's name */
{
    char a[65] = "dry", b[65] = "10min", t[160], name[64];
    unsigned pause = 0;
    bool any = false;
    for (int i = 0; i < LEVELS; i++) {
        if (S->done[i] || S->r[i].dry) add(a, sizeof a, "%c%s:%u", i ? ',' : '>', ms[i], S->r[i].dry); else add(a, sizeof a, "%c%s:-", i ? ',' : '>', ms[i]);
        if (S->lasted[i]) { add(b, sizeof b, "%c%s", any ? '/' : ':', ms[i]); any = true; }
        if (S->r[i].pause_us > pause) pause = S->r[i].pause_us;
    }
    if (!any) add(b, sizeof b, ":-");
    add(b, sizeof b, ",at:%s,late:%uus,ist:%x", S->at < 0 ? "-" : ms[S->at], pause, S->ist);
    snprintf(t, sizeof t, "%s %s", a, b);
    rx_numbers(t);
    if (S->why[0]) snprintf(name, sizeof name, "USB test: %.50s", S->why);
    else snprintf(name, sizeof name, "USB test %u/s, %u bad, DAC %+.1f+-%.1f, USB %+.1f+-%.1f ppm", irqs, S->bad, S->dac_ppm, S->dac_off, S->usb_ppm, S->usb_off);
    static char was[64];
    if (strcmp(was, name)) { strcpy(was, name); rx_dac(name, NULL, 0); }
    static char said[160];
    if (strcmp(said, t)) { strcpy(said, t); printf("usbtest: %s; %s\n", name, t); }
}

int main(void)
{
    static uint8_t b[ETA_MAX_PACKET];
    settings s;
    char line[4096] = "", t[160];
    uint32_t most = 0;
    int fd = open("/proc/cmdline", O_RDONLY | O_CLOEXEC);
    ssize_t n = fd < 0 ? 0 : read(fd, line, sizeof line - 1);
    setvbuf(stdout, NULL, _IOLBF, 0);
    settings_parse(&s, n > 0 ? line : "");
    if (!net_open(&most)) sleep(1);
    if (!most) return 4;
    if (setgroups(0, NULL) || setresgid(RX_USER, RX_USER, RX_USER) || setresuid(RX_USER, RX_USER, RX_USER) || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) return 1;
    S = mmap(NULL, sizeof *S, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (S == MAP_FAILED) return 1;
    S->at = -1;
    rx_init(s.name, 20, (const uint8_t *)"lyte-os-usb-test", (uint16_t)(now_ns() / 1000), most);
    pid_t kid = -1;
    unsigned irqs = 0;
    uint64_t second = 0, again = 0;
    for (;;) {
        size_t k;
        rx_addr from;
        net_wait(100);
        while (net_next(b, sizeof b, &k, &from)) rx_packet(b, k, &from, now_ns());
        uint64_t now = now_ns();
        rx_tick(now, 0, 0);
        if (now < second) continue;
        second = now + 950 * MS;
        if (!net_cable()) rx_cable_out();
        if (kid > 0 && waitpid(kid, NULL, WNOHANG) == kid) { kid = -1; again = now + 2000 * MS; S->at = -1; if (!S->why[0]) snprintf(S->why, sizeof S->why, "the playing half stopped"); }
        if (kid < 0 && now >= again) {
            kid = fork();
            if (!kid) { prctl(PR_SET_PDEATHSIG, SIGKILL); _exit(play()); }
        }
        if (poll(&(struct pollfd){ 0, POLLIN, 0 }, 1, 0) == 1 && (n = read(0, t, sizeof t - 1)) > 0) {   /* the starter's figures: only the total */
            t[n] = 0;
            const char *p = strstr(t, "interrupts/s:");
            if (p) irqs = (unsigned)atoi(p + 13);
        }
        static unsigned beat;   /* every 10 s: serial has interrupts too */
        if (beat++ % 10 == 2) show(irqs);
        char how = kid > 0 && S->at >= 0 ? 'd' : 'n';
        if (write(3, &how, 1) < 0) return 2;
    }
}
