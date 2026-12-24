/* Direct USB Audio Class 2 output, from ODE's usb_out.c (etaaudio/ETA, branch usb-direct). The DAC's explicit
 * feedback sets how many frames each packet carries. Finished pieces are only reported about every 16 ms
 * (kernel/0001-*.patch), so how much is queued is worked out from the clock. SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "usb.h"
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/usbdevice_fs.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

enum { N_FB = 8, MAX_PACKS = 32, SLOT = 8192, HIGH_SPEED = 3, NUDGE_NS = 10000 };   /* SLOT: 8 packets of at most 1,024 bytes */
enum { FAST_PIECES = 256, FAST_SLOT = 1024, FB_AT = FAST_PIECES, N_ALL = FAST_PIECES + N_FB };   /* fast mode: one packet a piece */
_Static_assert(FAST_PIECES * FAST_SLOT == USB_PIECES * SLOT, "both modes share the room; the feedback's comes after it");
#define MEM_BYTES ((size_t)USB_PIECES * SLOT + N_FB * FAST_SLOT)

typedef struct {
    uint8_t alt, ep_out, ep_fb, subslot, bits, ch, term;
    unsigned out_max, out_shift, fb_max, fb_shift;   /* bytes a packet; one every 1 << shift microframes */
} usb_alt;

typedef struct { struct usbdevfs_urb *u; uint8_t *buf; uint32_t frames; bool fb; } xfer;

static struct {
    int fd, ac_if, as_if, clock;
    usb_alt alt[3];               /* 16, 24 and 32 bits; alt 0: not offered */
    const usb_alt *a;             /* the one in use */
    uint8_t *mem;
    xfer x[N_ALL];
    unsigned head, count;         /* pieces in order from head, all of them with the DAC */
    uint32_t nominal, fb, phase, next;  /* 16.16 frames a microframe */
    uint64_t began;               /* when the piece now playing started, as well as is known */
    bool dead, ran, stopping;     /* stopping: nothing new is queued */
    unsigned flight;              /* transfers with the kernel */
    usb_format f[30];
    unsigned nf;
    usb_stats n;
    char name[64], why[96], lost[48];   /* lost: why the last one went, until one works */
} u = { .fd = -1 };

/* Fast mode: what is playing, by the USB chip's own count of microframes (0.125 ms). `start` is when piece 0 began, had none ever been
 * late. Finished pieces are reported every 16 ms, all there are: "now minus how many are done", the least seen, is start. A wrong
 * start is always too early, so there is never less queued than it thinks. */
static struct {
    int look;                        /* the chip's count, times it ran out (kernel/0002-*.patch) */
    int64_t now, start, sent, done, low, from, calm;   /* calm: until then, running out has been counted already */
    unsigned mf, dry;
    uint64_t tick;                   /* when `now` last went up */
    bool on, sure;
} F = { .look = -1 };
enum { F_LEARN = 480, F_CHECK = 2400, F_SAME = 160 };   /* microframes; SAME: longer than between two reports */

uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
const usb_stats *usb_count(void) { return &u.n; }
const char *usb_name(void) { return u.name; }
const char *usb_why(void) { return u.why; }
unsigned usb_formats(usb_format *f, unsigned max)
{
    unsigned n = u.nf < max ? u.nf : max;
    memcpy(f, u.f, n * sizeof *f);
    return n;
}
bool usb_fast(void) { return F.on = (F.look = open("/sys/module/xhci_hcd/parameters/lyte", O_RDONLY | O_CLOEXEC)) >= 0; }

static void learn(bool sure) { F.sure = sure; F.from = F.now; F.low = INT64_MAX; }

static void ran_dry(void)
{
    if (F.now >= F.calm) u.n.dry += u.ran;
    F.calm = F.now + F_SAME;
}

static void fast_look(void)
{
    char b[64];
    unsigned mf, dry;
    ssize_t n = pread(F.look, b, sizeof b - 1, 0);
    if (n <= 0) { u.dead = true; return; }
    b[n] = 0;
    if (sscanf(b, "%u %u", &mf, &dry) != 2) { u.dead = true; return; }
    unsigned d = (mf - F.mf) & 0x3fff;
    F.mf = mf;
    F.now += d;
    if (d) F.tick = now_ns();
    if (dry != F.dry) { F.dry = dry; ran_dry(); learn(false); }
}

static void fast_done(unsigned n)
{
    F.done += n;
    if (n && F.now - F.done < F.low) F.low = F.now - F.done;
    if (F.low < F.start) F.start = F.low;
    if (F.now - F.from < (F.sure ? F_CHECK : F_LEARN) || F.low == INT64_MAX) return;
    if (F.sure && F.low >= F.start + 2) { ran_dry(); F.start = F.low; }   /* a chip that doesn't say so */
    if (!F.sure) F.start = F.low;
    learn(true);
}

static uint32_t get32(const uint8_t *b) { return b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }

/* ---- descriptors (untrusted: they come from the device) ---- */
static unsigned ep_bytes(const uint8_t *d) { unsigned w = d[4] | d[5] << 8; return (w & 0x7ff) * (1 + (w >> 11 & 3)); }

static int control(uint8_t type, uint8_t req, uint16_t value, uint16_t index, void *data, uint16_t len)
{
    struct usbdevfs_ctrltransfer c = { type, req, value, index, len, 500, data };
    return ioctl(u.fd, USBDEVFS_CONTROL, &c);
}

static int find_clock(const uint8_t *b, size_t n, int term)   /* a terminal's clock source; 0: none */
{
    int id = 0;
    for (int hop = 0; hop < 4; hop++) {
        int next = 0;
        for (size_t i = 0; i + 2 < n && b[i] >= 2 && i + b[i] <= n; i += b[i]) {
            const uint8_t *d = b + i;
            if (d[1] != 0x24 || d[0] < 5) continue;
            if (!hop && d[2] == 0x02 && d[0] >= 17 && d[3] == term) next = d[7];   /* input terminal */
            if (!hop && d[2] == 0x03 && d[0] >= 12 && d[3] == term) next = d[8];   /* output terminal */
            if (hop && d[3] == id) {
                if (d[2] == 0x0a && d[0] == 8) return id;                           /* clock source */
                if (d[2] == 0x0b) {                                                 /* selector: which input is it on? 1 is the first */
                    uint8_t pin = 0;
                    if (control(0xa1, 1, 0x0100, (uint16_t)(id << 8 | u.ac_if), &pin, 1) != 1) pin = d[4] == 1;   /* no answer, but no choice either */
                    if (pin && pin <= d[4] && pin + 4 < d[0]) next = d[4 + pin];
                }
                if (d[2] == 0x0c && d[0] == 7) next = d[4];                         /* multiplier */
                if (d[2] >= 0x0a && d[2] <= 0x0c) break;                            /* ids are used once: copies would each cost a request */
            }
        }
        if (!next) return 0;
        id = next;
    }
    return 0;
}

static bool find_alts(const uint8_t *b, size_t n)
{
    usb_alt c = { 0 };
    int ac = -1, as_if = -1;
    bool as = false, pcm = false;
    memset(u.alt, 0, sizeof u.alt);
    u.ac_if = u.as_if = -1;
    for (size_t i = 0;;) {
        bool end = i + 2 > n || b[i] < 2 || i + b[i] > n;
        const uint8_t *d = b + i;
        if (end || d[1] == 4) {   /* a new interface setting: is the one before it usable? */
            int k = c.subslot - 2;
            if (as && pcm && c.ch == 2 && c.ep_out && c.ep_fb && k >= 0 && k <= 2 && c.bits == c.subslot * 8 && c.out_max && c.out_max <= 1024 &&
                c.out_shift <= 3 && c.fb_shift <= 5 && c.fb_max >= 3 && !u.alt[k].alt && (u.as_if < 0 || u.as_if == as_if)) {
                u.alt[k] = c;
                u.as_if = as_if;
                u.ac_if = ac;
            }
            as = false;
            if (end) break;
            if (d[0] >= 9 && d[5] == 1 && d[6] == 1 && d[7] == 0x20) ac = d[2];
            if (d[0] >= 9 && d[5] == 1 && d[6] == 2 && d[7] == 0x20 && d[3]) {
                c = (usb_alt){ .alt = d[3] };
                as_if = d[2];
                as = true;
                pcm = false;
            }
        } else if (as && d[1] == 0x24 && d[0] >= 16 && d[2] == 1) {
            c.term = d[3]; pcm = d[5] == 1 && (d[6] & 1); c.ch = d[10];
        } else if (as && d[1] == 0x24 && d[0] >= 6 && d[2] == 2) {
            c.subslot = d[4]; c.bits = d[5];
        } else if (as && d[1] == 5 && d[0] >= 7 && (d[3] & 3) == 1) {
            unsigned shift = d[6] ? d[6] - 1u : 0;
            if (!(d[2] & 0x80)) { c.ep_out = d[2]; c.out_max = ep_bytes(d); c.out_shift = shift; }
            else if ((d[3] >> 4 & 3) == 1) { c.ep_fb = d[2]; c.fb_max = ep_bytes(d); c.fb_shift = shift; }
        }
        i += b[i];
    }
    return u.as_if >= 0 && u.ac_if >= 0;
}

/* ---- the device ---- */
static int set_alt(int alt)
{
    struct usbdevfs_setinterface s = { (unsigned)u.as_if, (unsigned)alt };
    return ioctl(u.fd, USBDEVFS_SETINTERFACE, &s);
}

static uint32_t clock_rate(void)
{
    uint8_t r[4] = { 0 };
    return control(0xa1, 1, 0x0100, (uint16_t)(u.clock << 8 | u.ac_if), r, 4) == 4 ? get32(r) : 0;
}

static bool set_rate(uint32_t rate)
{
    if (clock_rate() == rate) return true;
    uint8_t w[4] = { (uint8_t)rate, (uint8_t)(rate >> 8), (uint8_t)(rate >> 16), (uint8_t)(rate >> 24) };
    control(0x21, 1, 0x0100, (uint16_t)(u.clock << 8 | u.ac_if), w, 4);
    nanosleep(&(struct timespec){ 0, 50000000 }, NULL);   /* clocks need a moment to settle */
    return clock_rate() == rate;
}

static uint32_t nominal_fb(uint32_t rate) { return (uint32_t)(((uint64_t)rate << 16) / 8000); }

/* Fits the packets, 1/8 over the rate as the feedback may ask for. */
static bool rate_fits(const usb_alt *a, uint32_t rate)
{
    uint64_t most = ((uint64_t)(nominal_fb(rate) + nominal_fb(rate) / 8) << a->out_shift) + 0xffff;
    return (most >> 16) * a->subslot * 2 <= a->out_max;
}

static void read_formats(void)   /* the clock's rates x the sample sizes */
{
    static const uint32_t rates[] = { 44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000, 705600, 768000 };
    static uint8_t r[2 + 12 * 64];
    uint16_t at = (uint16_t)(u.clock << 8 | u.ac_if);
    /* How many first, then exactly those, as Linux's own driver asks: some DACs refuse a request for more. */
    unsigned k = control(0xa1, 2, 0x0100, at, r, 2) == 2 ? r[0] | (unsigned)r[1] << 8 : 0;
    if (k > 64) k = 64;
    int n = k ? control(0xa1, 2, 0x0100, at, r, (uint16_t)(2 + 12 * k)) : 0;
    k = n >= 14 ? (unsigned)(n - 2) / 12 : 0;
    u.nf = 0;
    for (size_t i = 0; i < sizeof rates / sizeof rates[0]; i++) {
        bool ok = false;
        for (unsigned j = 0; j < k && !ok; j++) {
            uint32_t lo = get32(r + 2 + 12 * j), hi = get32(r + 6 + 12 * j), step = get32(r + 10 + 12 * j);
            ok = rates[i] >= lo && rates[i] <= hi && !(step && (rates[i] - lo) % step);
        }
        bool fits = false;
        for (int a = 0; a < 3; a++) fits |= u.alt[a].alt && rate_fits(&u.alt[a], rates[i]);
        if (!k && fits) ok = set_rate(rates[i]);   /* it won't say: try each */
        for (int a = 0; a < 3 && ok; a++)
            if (u.alt[a].alt && rate_fits(&u.alt[a], rates[i])) u.f[u.nf++] = (usb_format){ (uint8_t)(a + 2), rates[i] };
    }
}

static void read_name(void)   /* its product name, as Linux read it, in plain letters */
{
    char path[64];
    struct stat st;
    ssize_t n = 0;
    if (!fstat(u.fd, &st)) {
        snprintf(path, sizeof path, "/sys/dev/char/%u:%u/product", major(st.st_rdev), minor(st.st_rdev));
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd >= 0) { n = read(fd, u.name, sizeof u.name - 1); close(fd); }
    }
    while (n > 0 && u.name[n - 1] == '\n') n--;
    for (ssize_t i = 0; i < n; i++) if (u.name[i] < ' ' || u.name[i] > '~') u.name[i] = '?';
    if (n > 0) u.name[n] = 0; else strcpy(u.name, "USB DAC");
}

static void let_go(void)   /* closing cancels whatever is still queued */
{
    if (u.mem) munmap(u.mem, MEM_BYTES);
    if (u.fd >= 0) close(u.fd);
    for (int i = 0; i < N_ALL; i++) { free(u.x[i].u); u.x[i].u = NULL; }
    u.mem = NULL;
    u.fd = -1;
    u.flight = 0;
    u.dead = true;
}

static bool lost(const char *step)   /* said until a DAC plays again: "nothing on USB" alone hides what went wrong */
{
    int e = errno;
    uint64_t t = now_ns();
    let_go();
    snprintf(u.lost, sizeof u.lost, "%s (%d), %u ms", step, e, (unsigned)((now_ns() - t) / 1000000));   /* ms: to let go of it */
    snprintf(u.why, sizeof u.why, "DAC lost: %s", u.lost);
    return false;
}

void usb_close(void) { if (u.fd >= 0) lost("it stopped"); }

static bool give_up(const char *why)
{
    snprintf(u.why, sizeof u.why, "%s", why);
    let_go();
    return false;
}

static bool take(const char *path)
{
    static uint8_t b[16384];
    if ((u.fd = open(path, O_RDWR | O_CLOEXEC)) < 0) return false;   /* not ours yet: the starter hands it over */
    ssize_t n = read(u.fd, b, sizeof b);
    if (n < 18 || b[4] == 9) { let_go(); return false; }   /* a USB hub, such as the Pi's own */
    if (ioctl(u.fd, USBDEVFS_GET_SPEED) != HIGH_SPEED) return give_up("no DAC: the USB device is not high speed");
    if (!find_alts(b, (size_t)n)) return give_up("no DAC: the USB device is not a suitable DAC");
    u.mem = mmap(NULL, MEM_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, u.fd, 0);
    if (u.mem == MAP_FAILED) { u.mem = NULL; return give_up("DAC found: no USB memory"); }
    for (int i = 0; i < N_ALL; i++) {
        bool fb = i >= FB_AT;
        size_t at = fb ? (size_t)USB_PIECES * SLOT + (size_t)(i - FB_AT) * FAST_SLOT : F.on ? (size_t)i * FAST_SLOT : (size_t)i % USB_PIECES * SLOT;
        u.x[i] = (xfer){ .buf = u.mem + at, .fb = fb };
        if (!(u.x[i].u = calloc(1, sizeof *u.x[i].u + MAX_PACKS * sizeof(struct usbdevfs_iso_packet_desc)))) return give_up("DAC found: no memory");
    }
    for (int i = 0; F.on && i < 3; i++) if (u.alt[i].alt && u.alt[i].out_shift) return give_up("DAC found: not fast enough for fast mode");
    unsigned ifs[2] = { (unsigned)u.ac_if, (unsigned)u.as_if };
    for (int i = 0; i < 2; i++) if (ioctl(u.fd, USBDEVFS_CLAIMINTERFACE, &ifs[i])) return give_up("DAC found: could not take it");
    u.clock = 0;
    for (int i = 0; i < 3 && !u.clock; i++) if (u.alt[i].alt) u.clock = find_clock(b, (size_t)n, u.alt[i].term);
    if (!u.clock) return give_up("DAC found: it doesn't say which clock it uses");
    set_alt(0);
    read_name();
    read_formats();
    if (!u.nf) return give_up("DAC found: it accepts no known rate");
    u.why[0] = 0;
    return true;
}

static char seen[40];   /* everything on USB but hubs, as maker:product */
static const char *own;  /* the HoloAudio Red's own converter: it comes before a DAC in its USB-OUT socket */
static void note(const char *path)
{
    static uint8_t b[16384];
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    ssize_t n = read(fd, b, sizeof b);
    close(fd);
    size_t k = strlen(seen);
    if (n >= 18 && b[4] != 9) snprintf(seen + k, sizeof seen - k, "%s%02x%02x:%02x%02x", k ? " " : "", b[9], b[8], b[11], b[10]);
    if (n >= 18 && !memcmp(b + 8, "\x2a\x15\xc0\x87", 4)) own = path;   /* 152a:87c0 */
}

bool usb_open(void)
{
    glob_t g;
    bool ok = false;
    /* The Pi 4 has a USB chip on its PCI bus, with a hub of its own. If that is gone too, the chip has stopped. Other boards have neither. */
    bool stopped = u.lost[0] && !access("/sys/bus/pci/devices/0000:01:00.0", F_OK) && access("/sys/bus/usb/devices/1-1", F_OK);
    snprintf(u.why, sizeof u.why, "no DAC: %s%s%s", stopped ? "USB chip stopped" : access("/sys/bus/usb/devices/usb1", F_OK) ? "USB did not start" : "nothing on USB",
             u.lost[0] ? "; " : "", u.lost);
    seen[0] = 0;
    own = NULL;
    if (!glob("/dev/bus/usb/*/*", 0, NULL, &g)) {
        for (size_t i = 0; i < g.gl_pathc; i++) note(g.gl_pathv[i]);
        if (own) ok = take(own);
        for (size_t i = 0; i < g.gl_pathc && !ok; i++) ok = take(g.gl_pathv[i]);
    }
    globfree(&g);
    if (seen[0]) {   /* the sender shows it: nobody here has every DAC */
        char *at = ok ? u.name : u.why, was[96];
        size_t cap = ok ? sizeof u.name : sizeof u.why;
        snprintf(was, sizeof was, "%s", at);
        if (ok) snprintf(at, cap, "%.21s [%s]", was, seen);
        else snprintf(at, cap, "[%s] %.50s", seen, was);
    }
    return ok;
}

/* ---- transfers ---- */
static bool submit(xfer *x, uint8_t ep, unsigned packs, unsigned bytes)
{
    *x->u = (struct usbdevfs_urb){ .type = USBDEVFS_URB_TYPE_ISO, .endpoint = ep, .flags = USBDEVFS_URB_ISO_ASAP, .buffer = x->buf,
                                   .buffer_length = (int)bytes, .number_of_packets = (int)packs, .usercontext = x };
    if (ioctl(u.fd, USBDEVFS_SUBMITURB, x->u)) u.dead = true;
    else u.flight++;
    return !u.dead;
}

static void submit_fb(xfer *x)   /* 4 ms each, so eight of them outlast the 16 ms between reports */
{
    unsigned packs = 32u >> u.a->fb_shift, len = u.a->fb_max < 4 ? u.a->fb_max : 4;
    if (!packs) packs = 1;
    for (unsigned i = 0; i < packs; i++) x->u->iso_frame_desc[i].length = len;
    submit(x, u.a->ep_fb, packs, packs * len);
}

/* The average of a feedback transfer's valid values. */
static void take_fb(const xfer *x)
{
    uint64_t sum = 0;
    unsigned n = 0, off = 0;
    for (int i = 0; i < x->u->number_of_packets; off += x->u->iso_frame_desc[i].length, i++) {
        const struct usbdevfs_iso_packet_desc *p = &x->u->iso_frame_desc[i];
        if (p->status || p->actual_length < 3) continue;
        uint32_t f = x->buf[off] | (uint32_t)x->buf[off + 1] << 8 | (uint32_t)x->buf[off + 2] << 16 | (p->actual_length > 3 ? (uint32_t)x->buf[off + 3] << 24 : 0);
        if (f < u.nominal - u.nominal / 8 || f > u.nominal + u.nominal / 8) continue;
        sum += f;
        n++;
    }
    if (n) { u.fb = (uint32_t)((sum + n / 2) / n); u.n.feedback++; }
}

/* Lets everything queued play out, at most 24 ms, rather than cancel it. Cancelling some 20 transfers under way, with the
 * USB chip answering only every 10 ms then, is the suspect for the DAC vanishing at a change of rate on the real Pi. */
static void drain(void)
{
    uint64_t end = now_ns() + 100000000;
    for (u.stopping = true; u.flight && !u.dead && now_ns() < end;) {
        if (!usb_collect()) break;
        if (u.flight) usb_wait(now_ns() + 5000000);
    }
    u.stopping = false;
}

bool usb_start(uint8_t bytes, uint32_t rate)
{
    const usb_alt *a = &u.alt[bytes - 2];
    struct usbdevfs_urb *b;
    drain();
    if (!a->alt || !rate_fits(a, rate) || set_alt(0)) return lost("could not stop it");
    while (u.flight && !ioctl(u.fd, USBDEVFS_REAPURBNDELAY, &b)) u.flight--;   /* set_alt has ended them all */
    if (u.flight) return lost("old sound stuck");
    if (!set_rate(rate)) return lost("it refused the rate");
    if (set_alt(a->alt)) return lost("it refused the sample size");
    u.a = a;
    u.nominal = u.fb = nominal_fb(rate);
    u.phase = u.head = u.count = 0;
    u.dead = u.ran = false;
    u.n = (usb_stats){ 0 };
    if (F.on) {
        F.sent = F.done = 0;
        fast_look();
        F.start = F.now + 1;
        F.calm = F.now + F_SAME;   /* the end of what played before */
        learn(false);
    }
    for (int i = FB_AT; i < N_ALL && !u.dead; i++) submit_fb(&u.x[i]);
    return !u.dead || lost("it refused to start");
}

static unsigned most_pieces(void) { return F.on ? FAST_PIECES : USB_PIECES; }

int64_t usb_left_ns(void)
{
    if (F.on) {
        int64_t part = (int64_t)(now_ns() - F.tick), left = (F.start + F.sent - F.now) * 125000 - (part < 125000 ? part : 125000);
        return left > 0 ? left : 0;
    }
    return u.count ? (int64_t)(u.began + u.count * USB_PIECE_NS) - (int64_t)now_ns() : 0;
}

uint8_t *usb_piece(uint32_t *frames)
{
    if (u.dead || u.count == most_pieces()) return NULL;
    xfer *x = &u.x[(u.head + u.count) % most_pieces()];
    unsigned stride = u.a->subslot * 2u, packs = F.on ? 1 : 8u >> u.a->out_shift;
    u.next = u.phase;
    x->frames = 0;
    for (unsigned i = 0; i < packs; i++) {   /* as many frames a packet as the DAC asks for, the fraction carried over */
        uint64_t p = u.next + ((uint64_t)u.fb << u.a->out_shift);
        uint32_t n = (uint32_t)(p >> 16);
        u.next = (uint32_t)(p & 0xffff);
        if (n * stride > u.a->out_max) n = u.a->out_max / stride;
        x->u->iso_frame_desc[i].length = n * stride;
        x->frames += n;
    }
    *frames = x->frames;
    return memset(x->buf, 0, x->frames * stride);
}

bool usb_send(void)
{
    xfer *x = &u.x[(u.head + u.count) % most_pieces()];
    if (F.on) fast_look();
    bool ran_out = usb_left_ns() <= 0;   /* by the clock: finished pieces may not have been reported yet */
    if (!submit(x, u.a->ep_out, F.on ? 1 : 8u >> u.a->out_shift, x->frames * u.a->subslot * 2u)) return false;
    if (F.on) {
        if (ran_out) {
            if (u.ran) ran_dry();
            F.start = F.now + 1 - F.sent;   /* at the earliest */
            learn(false);
        }
        F.sent++;
    } else if (ran_out) {   /* this one starts within a millisecond, after those already played */
        u.began = now_ns() + USB_PIECE_NS / 2 - u.count * USB_PIECE_NS;
        u.n.dry += u.ran;
    }
    u.phase = u.next;
    u.ran = true;
    u.count++;
    return true;
}

bool usb_collect(void)
{
    struct usbdevfs_urb *b;
    unsigned done = 0;
    int r;
    if (u.fd < 0) return false;
    if (F.on) fast_look();
    while (!(r = ioctl(u.fd, USBDEVFS_REAPURBNDELAY, &b))) {
        xfer *x = b->usercontext;
        u.flight--;
        if (x->fb) {
            take_fb(x);
            if (!u.stopping) submit_fb(x);
            continue;
        }
        u.n.bad += b->status != 0;
        for (int i = 0; i < b->number_of_packets; i++) u.n.bad += b->iso_frame_desc[i].status != 0;
        u.n.frames += x->frames;
        u.head = (u.head + 1) % most_pieces();   /* a DAC plays them in order */
        u.count--;
        done++;
        u.lost[0] = 0;   /* it plays */
    }
    if (errno != EAGAIN) u.dead = true;
    if (F.on) fast_done(done);
    else if (done) {   /* each lasts exactly 1 ms, and the last of them has ended */
        uint64_t now = now_ns(), t = u.began + done * USB_PIECE_NS;
        if (t > now) t = now;
        /* It ended less than 1 ms ago, unless we woke late, which we can't tell. So follow slowly: enough for the
         * USB chip's clock drifting against ours, and one late wake-up hardly matters. */
        else if (t + USB_PIECE_NS < now) t += now - USB_PIECE_NS - t < NUDGE_NS ? now - USB_PIECE_NS - t : NUDGE_NS;
        u.began = t;
    }
    return !u.dead;
}

bool usb_settle(void)
{
    uint32_t n;
    for (uint64_t end = now_ns() + 300000000; F.on && !F.sure && now_ns() < end;) {
        if (!usb_collect()) return false;
        while (usb_left_ns() < 2000000 && usb_piece(&n) && usb_send()) {}
    }
    return !u.dead;
}

void usb_wait(uint64_t until)
{
    if (F.on) return;
    uint64_t now = now_ns(), d = until > now ? until - now : 0;
    struct pollfd p = { u.fd, POLLOUT, 0 };
    ppoll(&p, 1, &(struct timespec){ (time_t)(d / 1000000000), (long)(d % 1000000000) }, NULL);
}
