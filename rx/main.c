/* Lyte OS receiver: takes the DAC at power-on, keeps it running, and plays what an ETA sender sends.
 * One loop. The DAC's rhythm wakes it every 10 ms, and it reads the network then. In fast mode it never sleeps. SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "eta.h"
#include "net.h"
#include "settings.h"
#include "usb.h"
#ifdef LYTE_HAT
#include "either.h"
#endif
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/sysinfo.h>
#include <time.h>
#include <unistd.h>

enum { RX_USER = 1000, NUMBERS_FD = 0, ALIVE_FD = 3 };
#define MS 1000000ull
#ifndef RX_CMDLINE
#define RX_CMDLINE "/proc/cmdline"
#endif

#ifndef RX_CORE
#define RX_CORE 1   /* the core fast mode keeps for itself */
#endif
static settings s;
static int beats;
static uint8_t dac_bytes;       /* the DAC's format now */
static uint32_t dac_rate;
static usb_stats was;           /* at the last check of how it plays */
static uint64_t from;
static unsigned block;          /* fast mode: the USB block now, us */

static void beat(char how)   /* once a second: 'd' the DAC plays as it should, 'n' it doesn't or there is none */
{
    beats++;
    if (beats > 5 && !strcmp(s.test, "stop")) _exit(7);   /* `build.sh emulate` checks both are recovered from */
    if (beats > 5 && !strcmp(s.test, "freeze")) for (;;) pause();
    if (write(ALIVE_FD, &how, 1) < 0) _exit(2);
    char t[160];
    ssize_t n;
    if (poll(&(struct pollfd){ NUMBERS_FD, POLLIN, 0 }, 1, 0) == 1 && (n = read(NUMBERS_FD, t, sizeof t - 1)) > 0) {
        t[n] = 0;
        rx_numbers(t);   /* the starter's, every 10 seconds */
    }
}

static bool drop_rights(void)
{
    return !setgroups(0, NULL) && !setresgid(RX_USER, RX_USER, RX_USER) && !setresuid(RX_USER, RX_USER, RX_USER) &&
           !prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) && setuid(0);
}

static size_t slurp(const char *path, char *b, size_t cap)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    ssize_t n = fd < 0 ? 0 : read(fd, b, cap);
    if (fd >= 0) close(fd);
    return n > 0 ? (size_t)n : 0;
}

/* The same on every start, without storing it, and not showing the serial number it comes from. */
static void device_id(uint8_t id[ETA_DEVID_LEN])
{
    char b[128] = "lyte-os:";
    size_t n = 8;
    n += slurp("/sys/firmware/devicetree/base/serial-number", b + n, 64);
    n += slurp("/sys/class/net/eth0/address", b + n, 32);
    for (int half = 0; half < 2; half++) {   /* FNV-1a, as ETA's own eta_host_id: an identifier, not a secret */
        uint64_t x = half ? 0x84222325cbf29ce4ull : 0xcbf29ce484222325ull;
        for (size_t i = 0; i < n; i++) x = (x ^ (uint8_t)b[i]) * 0x100000001b3ull;
        eta_put64(id + 8 * half, x);
    }
}

static bool dac_start(uint8_t bytes, uint32_t rate)
{
    if (s.fast) usb_block(block = rx_block());
    if (!usb_start(bytes, rate) || (s.fast && !usb_settle())) return false;
    dac_bytes = bytes;
    dac_rate = rate;
    was = *usb_count();
    from = now_ns();
    printf("receiver: %s at %u Hz, %u bit\n", usb_name(), rate, bytes * 8);
    return true;
}

bool rx_output(eta_format f, uint32_t rate)
{
    uint8_t bytes = f == ETA_FMT_S16_LE ? 2 : f == ETA_FMT_S24_3LE ? 3 : 4;
    return (bytes == dac_bytes && rate == dac_rate && (!s.fast || block == rx_block())) || dac_start(bytes, rate);
}

static bool find_dac(void)   /* at 44.1 kHz and the largest sample size, if it can */
{
    static const uint8_t code[] = { [2] = ETA_FMT_S16_LE, [3] = ETA_FMT_S24_3LE, [4] = ETA_FMT_S32_LE };
    usb_format u[RX_FORMATS], best = { 0 };
    rx_format f[RX_FORMATS];
    if (!usb_open()) return false;
    unsigned n = usb_formats(u, RX_FORMATS);
    for (unsigned i = 0; i < n; i++) {
        f[i] = (rx_format){ code[u[i].bytes], u[i].rate };
        if (!i || u[i].rate < best.rate || (u[i].rate == best.rate && u[i].bytes > best.bytes)) best = u[i];
    }
    if (!dac_start(best.bytes, best.rate)) return false;
    rx_dac(usb_name(), f, n);
    return true;
}

static void check_dac(void)   /* once a second */
{
    static int said = -1;
    uint64_t t = now_ns() - from;
    if (t < 1000 * MS) return;
    const usb_stats *c = usb_count();
    double fps = (double)(c->frames - was.frames) * 1e9 / (double)t;   /* seen in 16 ms steps, so within 3% */
    bool ok = fps > dac_rate * .97 && fps < dac_rate * 1.03 && c->bad == was.bad && (s.fast || c->dry == was.dry) && c->feedback != was.feedback;
    if (ok != said) printf("receiver: DAC %s: %.0f samples a second, %u bad, %u dry, %u feedback\n", ok ? "good" : "NOT good",
                           fps, c->bad - was.bad, c->dry - was.dry, c->feedback - was.feedback);
    said = ok;
    was = *c;
    from += t;
    beat(ok ? 'd' : 'n');
}

/* Songs sent ahead (SPEC 10.4) may use all memory that is free, less what eta.c keeps for the system. */
static uint64_t room(void)
{
    struct sysinfo i;
    return sysinfo(&i) ? 0 : (uint64_t)i.freeram * i.mem_unit;
}
static void back(uint8_t *at, size_t n) { madvise(at, n, MADV_DONTNEED); }
static void songs(void)
{
    struct sysinfo i;
    if (sysinfo(&i)) return;
    size_t n = (size_t)i.totalram * i.mem_unit;
    void *m = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);   /* addresses only */
    if (m == MAP_FAILED) { printf("receiver: no songs ahead: no addresses for them\n"); return; }
    rx_songs(m, n, room, back);
    printf("receiver: up to %u MB for songs sent ahead\n", (unsigned)(room() >> 20));
}

int main(void)
{
    static uint8_t b[ETA_MAX_PACKET];
    char line[4096] = "";
    uint8_t id[ETA_DEVID_LEN];
    uint16_t epoch;
    uint32_t most = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    slurp(RX_CMDLINE, line, sizeof line - 1);
    int bad = settings_parse(&s, line);
    if (bad) printf("receiver: %d bad setting(s) in lyte.txt, using the defaults for them\n", bad);
    if (!net_open(&most)) sleep(1);   /* ends here, and the starter tries again */
    if (!most) return 4;
    device_id(id);
    if (!drop_rights()) { printf("receiver: could not give up its rights\n"); return 1; }
    if (getrandom(&epoch, sizeof epoch, GRND_NONBLOCK) != sizeof epoch) epoch = (uint16_t)(now_ns() / 1000);
    rx_init(s.name, s.buffer_ms, id, epoch, most);
    if (s.fast) {   /* a core of its own, which it never lets go of */
        cpu_set_t one;
        CPU_ZERO(&one);
        CPU_SET(RX_CORE, &one);
        if (sched_setaffinity(0, sizeof one, &one) || !usb_fast()) { printf("receiver: FAIL fast mode: no second core or USB clock\n"); sleep(1); return 5; }
        rx_fast(s.buffer_us);
        rx_blocks(125);
        rx_usual_block(125);
        printf("receiver: name %s, fast mode, buffer %g ms, user %u\n", s.name, s.buffer_us / 1000., (unsigned)getuid());
    } else printf("receiver: name %s, buffer %u ms, user %u\n", s.name, s.buffer_ms, (unsigned)getuid());

    songs();
    bool dac = false;
    uint64_t look = 0, tell = now_ns() + 1000 * MS;
    for (int tries = 0;;) {
        if (dac && !usb_collect()) {   /* look for it again; the senders stay paired */
            usb_close();
            printf("receiver: %s\n", usb_why());
            rx_dac(usb_why(), NULL, 0);
            dac = false;
            dac_rate = 0;
            look = now_ns() + 500 * MS;
        }
        size_t n;
        rx_addr a;
        int in = 0;
        for (; in < 64 && net_next(b, sizeof b, &n, &a); in++) rx_packet(b, n, &a, now_ns());   /* a flood, or a song sent ahead, must not hold up USB */
        if (dac && s.fast && block != rx_block() && !dac_start(dac_bytes, dac_rate)) continue;   /* `eta rx usb`; false: usb_collect sees it */
        uint64_t now = now_ns();
        if (!dac && now >= tell) { tell = now + 1000 * MS; beat('n'); }   /* before every search too: one can wait seconds for a DAC that doesn't answer */
        if (now >= look) {   /* ten times a second */
            look = now + 95 * MS;
            if (!net_cable()) rx_cable_out();
            if (!dac && !(dac = find_dac())) {
                static char why[96];
                if (strcmp(why, usb_why())) {   /* the PC shows it as the DAC's name */
                    snprintf(why, sizeof why, "%s", usb_why());
                    printf("receiver: %s\n", why);
                    rx_dac(why, NULL, 0);
                }
                if (++tries == 30) printf("receiver: no suitable DAC found, still looking\n");
            }
        }
        uint8_t *p;
        uint32_t k;
        while (dac && (p = usb_piece(&k)) && rx_take(p, k, usb_left_ns()) && usb_send()) {}
        rx_tick(now_ns(), dac ? usb_left_ns() : 0, usb_count()->dry);   /* the time now: a group is kept together by it */
        if (!dac) { if (in < 64) net_wait(strcmp(s.test, "wake") ? 100 : 10); continue; }   /* "wake": as often as a DAC does, for `build.sh emulate` */
        check_dac();
        int64_t spare = usb_left_ns() - RX_LAST_NS;   /* the extra wake-up, just before the queue runs out */
        now = now_ns();
        if (in < 64) usb_wait(now + (spare < 0 ? 0 : spare > 100 * (int64_t)MS ? 100 * MS : (uint64_t)spare));
    }
}
