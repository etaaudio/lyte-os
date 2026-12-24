/* Lyte OS starter: the first program (PID 1). Checks the hardware, brings the network port up, keeps the
 * receiver running, gives it the DAC's USB file, feeds the watchdog. Keeps full rights and never touches
 * network data. SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/watchdog.h>
#include <net/if.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { RX_USER = 1000, RX_NUMBERS_FD = 0, RX_ALIVE_FD = 3, HANG_S = 3, WATCHDOG_S = 15, FIND_S = 5, COUNT_S = 10, USB_GONE_S = 9 };

static double now_s(void)   /* since power-on, as far as Linux knows */
{
    struct timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static void nap_ms(long ms)
{
    struct timespec t = { ms / 1000, ms % 1000 * 1000000 };
    nanosleep(&t, NULL);
}

__attribute__((format(printf, 1, 2))) static void say(const char *f, ...)
{
    va_list a;
    va_start(a, f);
    printf("lyte: [%.2f] ", now_s());
    vprintf(f, a);
    putchar('\n');
    fflush(stdout);
    va_end(a);
}

static bool slurp(const char *path, char *b, size_t cap)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    ssize_t n, got = 0;
    if (fd < 0) return false;
    while ((size_t)got < cap - 1 && (n = read(fd, b + got, cap - 1 - (size_t)got)) > 0) got += n;
    close(fd);
    b[got] = 0;
    return got > 0;
}

static const char *led;   /* the green light, once found */

static void light(bool on)
{
    int fd = led ? open(led, O_WRONLY | O_CLOEXEC) : -1;
    if (fd < 0) return;
    if (write(fd, on ? "1" : "0", 1) != 1) led = NULL;
    close(fd);
}

static bool wait_for(const char *path)
{
    double end = now_s() + FIND_S;
    while (access(path, F_OK)) {
        if (now_s() > end) return false;
        nap_ms(20);
    }
    return true;
}

static bool put(const char *path, const char *v)
{
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    bool ok = fd >= 0 && write(fd, v, strlen(v)) == (ssize_t)strlen(v);
    if (fd >= 0) close(fd);
    return ok;
}

/* The receiver empties the network chip all the time, so its interrupts may wait: up to 50 ms, should it ever stop (500 saves nothing, docs/designs/quiet-test.md). */
static bool network_up(void)
{
    if (!put("/sys/class/net/eth0/napi_defer_hard_irqs", "1") || !put("/sys/class/net/eth0/gro_flush_timeout", "50000000")) return false;
    struct ifreq r = { .ifr_name = "eth0" };
    int s = socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (s < 0) return false;
    bool ok = !ioctl(s, SIOCGIFFLAGS, &r);
    r.ifr_flags = (short)(r.ifr_flags | IFF_UP);
    ok = ok && !ioctl(s, SIOCSIFFLAGS, &r);
    close(s);
    return ok;
}

/* A DAC plugged in later gets a new file that belongs to us: hand it over. */
static void give_usb(void)
{
    glob_t g;
    if (!glob("/dev/bus/usb/*/*", 0, NULL, &g))
        for (size_t i = 0; i < g.gl_pathc; i++) {
            struct stat st;
            if (!stat(g.gl_pathv[i], &st) && st.st_uid != RX_USER && chown(g.gl_pathv[i], RX_USER, RX_USER))
                say("could not hand over %s: %s", g.gl_pathv[i], strerror(errno));
        }
    globfree(&g);
}

/* Interrupts by source, all cores together. */
enum { SOURCES = 48 };
typedef struct { char name[16]; unsigned long long n; } source;
static unsigned long long sound_core;   /* all that reached core 1, which plays */

/* Adds up the kernel's list, b (it is cut up). "Err" lines count faults, not interrupts. */
static void sources(char *b, source s[SOURCES])
{
    int cores = 0;
    memset(s, 0, SOURCES * sizeof *s);
    sound_core = 0;
    char *save, *line = strtok_r(b, "\n", &save);
    for (char *p = line; p && (p = strstr(p, "CPU")); p += 3) cores++;
    while ((line = strtok_r(NULL, "\n", &save))) {
        char *p = strchr(line, ':'), *e, name[16];
        if (!p || strstr(line, "Err:")) continue;
        *p++ = 0;
        unsigned long long n = 0;
        for (int i = 0; i < cores; i++, p = e) {
            unsigned long long v = strtoull(p, &e, 10);
            if (e == p) break;
            n += v;
            if (i == 1) sound_core += v;
        }
        line += strspn(line, " ");
        char *w = strrchr(p, ' ');   /* a device's name comes last; the cores' own signals go by their label */
        snprintf(name, sizeof name, "%s", *line >= '0' && *line <= '9' && w && w[1] ? w + 1 : line);
        for (source *f = s; f < s + SOURCES; f++)
            if (!f->name[0] || !strcmp(f->name, name)) { strcpy(f->name, name); f->n += n; break; }
    }
}

/* Since the last call: the total a second, and the three busiest as "arch_timer:110,xhci_hcd:100". */
static double interrupts(double seconds, char *top, size_t cap)
{
    static char b[32768];
    static source was[SOURCES], now[SOURCES];
    double sum = 0, each[SOURCES] = { 0 };
    unsigned long long c0 = sound_core;
    top[0] = 0;
    memcpy(was, now, sizeof was);
    if (!slurp("/proc/interrupts", b, sizeof b)) return 0;
    sources(b, now);
    for (int i = 0; i < SOURCES && now[i].name[0]; i++) {
        unsigned long long old = 0;
        for (int j = 0; j < SOURCES; j++) if (!strcmp(was[j].name, now[i].name)) old = was[j].n;
        sum += each[i] = (double)(now[i].n - old) / seconds;
    }
    for (int k = 0; k < 3; k++) {
        int m = 0;
        for (int i = 1; i < SOURCES; i++) if (each[i] > each[m]) m = i;
        size_t n = strlen(top);
        if (each[m] >= .5) snprintf(top + n, cap - n, "%s%s:%.0f", n ? "," : "", now[m].name, each[m]);
        each[m] = 0;
    }
    static unsigned long long rests;   /* how often the first core rested */
    unsigned long long r0 = rests;
    static char tl[32768];
    char *p;
    if (slurp("/proc/timer_list", tl, sizeof tl) && (p = strstr(tl, ".idle_calls")) && (p = strchr(p, ':'))) {
        rests = strtoull(p + 1, NULL, 10);
        size_t n = strlen(top);
        snprintf(top + n, cap - n, "%srests:%.0f,core1:%.0f", n ? "," : "", (double)(rests - r0) / seconds, (double)(sound_core - c0) / seconds);
    }
    return sum;
}

static int programs(void)   /* running programs, the kernel's own threads left out */
{
    glob_t g;
    int n = 0;
    char b[8];
    if (!glob("/proc/[0-9]*/cmdline", 0, NULL, &g))
        for (size_t i = 0; i < g.gl_pathc; i++) n += slurp(g.gl_pathv[i], b, sizeof b);
    globfree(&g);
    return n;
}

static long kb(const char *path, const char *key)   /* a "Key:  123 kB" line; 0: not there */
{
    char b[4096], *p;
    return slurp(path, b, sizeof b) && (p = strstr(b, key)) ? strtol(p + strlen(key), NULL, 10) : 0;
}

/* The test card (lyte.test=quiet) goes through these by itself while music plays, so all of them meet the same conditions.
 * usb: ms between the USB chip's reports, "0": the sound core collects them. net: ms the network chip may stay quiet. */
static const struct { const char *usb, *net; } ways[] = { { "10", "50" }, { "16", "50" }, { "0", "50" }, { "10", "500" }, { "16", "500" }, { "0", "500" } };
enum { WAYS = sizeof ways / sizeof *ways, WINDOWS = 3 };   /* windows of COUNT_S for each; tests/quiet.py leaves the first one out */
static int way = -1;   /* -1: not the test card */
static unsigned window;

static bool go(int w)
{
    char net[16];
    snprintf(net, sizeof net, "%s000000", ways[w].net);
    way = w;
    return put("/sys/module/xhci_hcd/parameters/lyte_report", ways[w].usb) && put("/sys/class/net/eth0/gro_flush_timeout", net);
}

static int numbers[2] = { -1, -1 };   /* a pipe: the owner's figures, for the receiver to pass on to the senders */

/* The figures of the last few seconds. Shown in eta-tui beside the DAC's name, so at most 64 letters a line and no spaces in it. */
static void report(double seconds, double ready, pid_t rx, bool log)
{
    char t[160], p[32], top[65];
    double each = interrupts(seconds, top, sizeof top);
    long all = kb("/proc/meminfo", "MemTotal:");
    double used = (double)(all - kb("/proc/meminfo", "MemAvailable:")) / 1024;
    int n = programs(), k = snprintf(t, sizeof t, "interrupts/s:%.0f,memory:%.1fMB,programs:%d", each, used, n);
    if (way >= 0) k = snprintf(t, sizeof t, "interrupts/s:%.0f,memory:%.1fMB,test:%s/%s,n:%u", each, used, ways[way].usb, ways[way].net, ++window);
    else if (ready > 0) k += snprintf(t + k, sizeof t - (size_t)k, ",started-in:%.1fs", ready);
    snprintf(t + k, sizeof t - (size_t)k, " %s", top);   /* a second line */
    if (write(numbers[1], t, strlen(t)) < 0 && errno != EAGAIN) say("could not pass the figures on");   /* full: the receiver is busy */
    if (!log) return;
    snprintf(p, sizeof p, "/proc/%d/status", rx);
    say("interrupts: %.0f a second (%s)", each, top);
    say("memory: %.1f MB used of %.0f MB; starter %ld kB, receiver %ld kB", used, (double)all / 1024, kb("/proc/self/status", "VmRSS:"), kb(p, "VmRSS:"));
}

/* The timer test card (lyte.test=ethernet), while music plays, always with the Ethernet fix (kernel/0005): three windows of COUNT_S with the
 * kernel's clean-ups (RCU) at once, three with them saved up (RCU_LAZY), then the timers that went off on core 0 in that minute, a page each LIST_S. Then again. The fix is never on for longer
 * than that. tests/ethernet.py reads it. */
enum { LIST_S = 2, STEPS = 6, TIMERS = 97 };
static int step = -1;   /* -1: not this card */
#define FIX "/sys/module/rcutree/parameters/enable_rcu_lazy"
#define HELD "/sys/module/genet/parameters/lyte_held"

static int timers(char name[TIMERS][32], unsigned n[TIMERS])
{
    static char b[8192];
    char *save, *l;
    int k = 0;
    if (!slurp("/proc/lyte_timers", b, sizeof b)) return 0;
    for (l = strtok_r(b, "\n", &save); l && k < TIMERS; l = strtok_r(NULL, "\n", &save)) {
        char at[17], who[17] = "";
        if (sscanf(l, "%16s %u %16[^\n]", at, &n[k], who) < 2) continue;
        for (char *c = who; *c; c++) if (strchr(" :,", *c)) *c = '-';
        snprintf(name[k++], 32, "%.8s/%s", at, who);
    }
    return k;
}

static void ethernet(double seconds)
{
    static char name[TIMERS][32];
    static unsigned was[TIMERS], now[TIMERS];
    static unsigned long long sent;
    static int listed, all, page;
    char t[160], top[65], held[16] = "", b[32] = "";
    int k;
    if (step < STEPS) {
        double each = interrupts(seconds, top, sizeof top);
        slurp("/sys/class/net/eth0/statistics/tx_packets", b, sizeof b);
        unsigned long long s = strtoull(b, NULL, 10);
        slurp(HELD, held, sizeof held);
        put(HELD, "0");
        k = snprintf(t, sizeof t, "interrupts/s:%.0f,fix:%d,sent:%.0f,held:%d,n:%u %s", each, step >= STEPS / 2, (double)(s - sent) / seconds, atoi(held), ++window, top);
        sent = s;
        if (++step == STEPS / 2 && !put(FIX, "1")) say("FAIL could not turn the fix on");
        if (step == STEPS) { put(FIX, "0"); all = timers(name, now); listed = page = 0; }
    } else {
        k = snprintf(t, sizeof t, "list:%d,n:%u ", ++page, window);
        int from = k;
        for (; listed < all; listed++) {
            if (now[listed] == was[listed]) continue;
            char one[48];
            int l = snprintf(one, sizeof one, "%s%s:%u", k > from ? "," : "", name[listed], now[listed] - was[listed]);
            if (k - from + l > 64) break;
            k += snprintf(t + k, sizeof t - (size_t)k, "%s", one);
        }
        if (k == from) {   /* all told: start again */
            k += snprintf(t + k, sizeof t - (size_t)k, "end");
            step = 0;
            timers(name, was);
            interrupts(1, (char[8]){ 0 }, 8);
            slurp("/sys/class/net/eth0/statistics/tx_packets", b, sizeof b);
            sent = strtoull(b, NULL, 10);
            put(HELD, "0");
        }
    }
    if (write(numbers[1], t, (size_t)k) < 0 && errno != EAGAIN) say("could not pass the figures on");
    if (access(FIX, F_OK)) say("FAIL no switch for the clean-ups");
}

static bool give(int fd, int as)   /* dup2 onto itself would leave close-on-exec set */
{
    return fd == as ? !fcntl(fd, F_SETFD, 0) : dup2(fd, as) >= 0;
}

static pid_t start_receiver(int *alive)
{
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK)) return -1;
    pid_t pid = fork();
    if (!pid) {
        if (!give(numbers[0], RX_NUMBERS_FD) || !give(p[1], RX_ALIVE_FD)) _exit(126);
        execl("/receiver", "receiver", (char *)NULL);
        _exit(127);
    }
    close(p[1]);
    if (pid < 0) { close(p[0]); return -1; }
    *alive = p[0];
    return pid;
}

/* Has the USB chip stopped for good? Its own hub (1-1) is gone, and USB_GONE_S have passed since the receiver last reported with the
 * hub there. The receiver goes quiet at once when the DAC goes, the hub only 5 s later, when Linux gives up on the chip. */
static bool usb_gone(bool hub, bool report, double t)
{
    static bool was;   /* never on a computer without one */
    static double fine;
    if (hub && (report || !was)) { was = true; fine = t; }
    return was && !hub && t - fine >= USB_GONE_S;
}

int main(void)
{
    if (getpid() != 1) { fprintf(stderr, "starter: only runs as the first program\n"); return 2; }
    bool ok = !mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
    ok &= !mount("sys", "/sys", "sysfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
    ok &= !mount("dev", "/dev", "devtmpfs", MS_NOSUID | MS_NOEXEC, NULL);
    say("Lyte OS starting");
    if (!ok) say("FAIL system folders");

    int dog = open("/dev/watchdog", O_WRONLY | O_CLOEXEC), limit = WATCHDOG_S;
    if (dog < 0 || ioctl(dog, WDIOC_SETTIMEOUT, &limit)) { say("FAIL watchdog"); ok = false; }
    else say("ok watchdog, %d s", limit);

    static const char *const leds[] = { "/sys/class/leds/ACT/brightness", "/sys/class/leds/led0/brightness" };
    for (int tries = 0; tries < 50 && !led; tries++) {   /* it hangs off a chip that may come up a little later */
        for (size_t i = 0; i < 2 && !led; i++) if (!access(leds[i], W_OK)) led = leds[i];
        if (!led) nap_ms(20);
    }
    say(led ? "ok green light" : "FAIL green light");
    light(false);

    char b[64] = "";
    slurp("/sys/devices/system/cpu/online", b, sizeof b);
    b[strcspn(b, "\n")] = 0;
    char line[4096] = "";
    bool one = false;
    slurp("/proc/cmdline", line, sizeof line);
    if (strstr(line, "lyte.test=usb") || strstr(line, "lyte.fast=1")) {   /* fast mode and the USB test card: a second core for sound alone */
        if (strcmp(b, "0-1")) { say("FAIL two cores: cores %s are on", b); ok = false; }
        else say("ok two cores");
    } else if (one = true, strcmp(b, "0")) { say("FAIL one core: cores %s are on; is maxcpus=1 in lyte.txt?", b); ok = false; }
    else say("ok one core");

    if (wait_for("/sys/class/net/eth0") && network_up()) say("ok network port");
    else { say("FAIL network port"); ok = false; }
    if (wait_for("/sys/bus/usb/devices/usb1")) say("ok USB chip");
    else { say("FAIL USB chip"); ok = false; }
    give_usb();
    if (strstr(line, "lyte.test=quiet") && !go(0)) say("FAIL test: could not change the settings");

    if (strstr(line, "lyte.test=ethernet")) step = STEPS, put(FIX, "0");   /* begins with a list, of the start */
    if (pipe2(numbers, O_CLOEXEC | O_NONBLOCK)) { say("FAIL pipe"); ok = false; }
    pid_t rx = -1;
    int alive = -1;
    bool seen = false, good = false, on = false;   /* good: the receiver has the DAC playing */
    double heard = 0, retry = 0, fed = -1, count_from = 0, ready = 0;   /* ready: when the DAC first played */
    bool log = true;
    for (;;) {
        double t = now_s();
        if (!good) give_usb();   /* the DAC may have just come up: don't keep it waiting */
        if (t - fed >= 0.9) {   /* once a second, also while the light blinks faster */
            fed = t;
            if (dog >= 0 && write(dog, "", 1) != 1) say("could not feed the watchdog");
            give_usb();
            bool hub = !access("/sys/bus/usb/devices/1-1", F_OK);
            if (usb_gone(hub, false, t)) {   /* nothing on USB can come back until the Pi starts again */
                say("USB chip stopped: starting again");
                reboot(RB_AUTOBOOT);
            }
            int st;
            for (pid_t p; (p = waitpid(-1, &st, WNOHANG)) > 0;)
                if (p == rx) {
                    if (WIFSIGNALED(st)) say("receiver stopped: signal %d", WTERMSIG(st));
                    else say("receiver stopped: exit %d", WEXITSTATUS(st));
                    close(alive);
                    rx = -1;
                    good = false;
                    retry = t + 0.9;
                }
            if (rx < 0 && t >= retry) {
                if ((rx = start_receiver(&alive)) < 0) { say("could not start the receiver"); retry = t + 0.9; }
                else say("receiver started");
                heard = t;
            } else if (rx > 0) {
                char beat[64];
                ssize_t n = read(alive, beat, sizeof beat);
                if (n > 0) {
                    bool g = beat[n - 1] == 'd';
                    heard = t;
                    usb_gone(hub, true, t);
                    if (!seen || g != good) {
                        say("%s, programs running: %d", !ok ? "NOT READY, see FAIL above" : g ? "READY" : "NOT READY, no working DAC", programs());
                        interrupts(1, (char[8]){ 0 }, 8);   /* count from here */
                        count_from = t;
                        log = true;
                        if (ok && g && !ready) ready = t;
                    }
                    seen = true;
                    good = g;
                    if (ok && good) light(true);
                } else if (t - heard > HANG_S) {
                    say("receiver hangs: stopping it");
                    kill(rx, SIGKILL);
                    heard = t;
                }
            }
            if (step >= 0) {
                if (count_from > 0 && t - count_from >= (step < STEPS ? COUNT_S : LIST_S)) {
                    ethernet(t - count_from);
                    count_from = t;
                }
            } else if (count_from > 0 && t - count_from >= COUNT_S) {
                report(t - count_from, ready, rx, log);
                log = false;   /* to serial once, or its own interrupts would count */
                if (way >= 0 && window % WINDOWS == 0) {
                    do way = (way + 1) % WAYS; while (one && strcmp(ways[way].usb, "10"));   /* on one core it sleeps until a report: 10 ms at most */
                    if (!go(way)) say("could not change to usb %s, net %s", ways[way].usb, ways[way].net);
                    if (!good) say("test: usb %s, net %s", ways[way].usb, ways[way].net);
                }
                count_from = t;
            }
        }
        if (!(ok && good)) light(on = !on);
        nap_ms(ok && good ? 1000 : 125);
    }
}
