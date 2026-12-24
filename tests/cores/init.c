/* First program of the core test: as init/starter.c, whose functions it uses, but it takes any number of cores and counts interrupts by core
 * and source. From the start line: c_sound=N keeps a sleeping receiver on core N, c_other=N this program, c_net=N the network's interrupts;
 * c_awake=1 keeps core 0 from ever sleeping. SPDX-License-Identifier: MIT */
#define main starter_main
#include "../../init/starter.c"
#undef main
#include <sched.h>

enum { CLOCK, BETWEEN, USB, NET, OTHER, KINDS, CORES = 8 };

static void pin(int core)   /* -1: any */
{
    cpu_set_t s;
    CPU_ZERO(&s);
    if (core >= 0) CPU_SET(core, &s); else for (int i = 0; i < CORES; i++) CPU_SET(i, &s);
    if (sched_setaffinity(0, sizeof s, &s)) say("FAIL not on core %d", core);
}
static int number(const char *name) { const char *v = getenv(name); return v ? atoi(v) : -1; }

/* The cores come from the list itself: sysconf() leaves out a core that is kept for sound, which once hid 250 interrupts a second. */
static void count(void)
{
    static char b[32768];
    unsigned long long n[KINDS][CORES] = { 0 };
    int cores = 0;
    char *save, *line, t[1024];
    if (!slurp("/proc/interrupts", b, sizeof b)) return;
    line = strtok_r(b, "\n", &save);
    for (char *p = line; p && (p = strstr(p, "CPU")); p += 3) cores++;
    while ((line = strtok_r(NULL, "\n", &save))) {
        char *p = strchr(line, ':'), *e;
        if (!p || strstr(line, "Err:")) continue;
        int k = strstr(line, "arch_timer") ? CLOCK : strstr(line, "IPI") ? BETWEEN : strstr(line, "xhci") ? USB : strstr(line, "virtio") ? NET : OTHER;
        p++;
        for (int c = 0; c < cores && c < CORES; c++, p = e) { unsigned long long v = strtoull(p, &e, 10); if (e == p) break; n[k][c] += v; }
    }
    size_t at = (size_t)snprintf(t, sizeof t, "COUNT %.3f %d", now_s(), cores);
    for (int k = 0; k < KINDS; k++) for (int c = 0; c < cores && c < CORES; c++) at += (size_t)snprintf(t + at, sizeof t - at, " %llu", n[k][c]);
    puts(t);
}

static void network_core(int core)
{
    char path[64], v[12];
    glob_t g;
    snprintf(v, sizeof v, "%x", 1u << core);
    if (glob("/proc/irq/*/virtio*", GLOB_ONLYDIR, NULL, &g)) { say("FAIL no network interrupts"); return; }
    for (size_t i = 0; i < g.gl_pathc; i++) {
        snprintf(path, sizeof path, "/proc/irq/%d/smp_affinity", atoi(g.gl_pathv[i] + 10));
        say("%s %s to core %d", put(path, v) ? "ok" : "FAIL", g.gl_pathv[i], core);
    }
    globfree(&g);
}

int main(void)
{
    mount("proc", "/proc", "proc", 0, NULL); mount("sys", "/sys", "sysfs", 0, NULL); mount("dev", "/dev", "devtmpfs", 0, NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);
    bool fast = false;
    char line[4096] = "";
    slurp("/proc/cmdline", line, sizeof line);
    say("%s", line);
    fast = strstr(line, "lyte.fast=1");
    int sound = number("c_sound"), other = number("c_other"), net = number("c_net");
    if (!wait_for("/sys/class/net/eth0") || !network_up()) say("FAIL network port");
    if (!wait_for("/sys/bus/usb/devices/usb1")) say("FAIL USB chip");
    if (!fast && !put("/sys/module/xhci_hcd/parameters/lyte_report", "10")) say("FAIL reports");   /* what a sleeping receiver was made for */
    if (net >= 0) network_core(net);
    if (number("c_awake") == 1 && !fork()) {
        pin(0);
        if (sched_setscheduler(0, SCHED_IDLE, &(struct sched_param){ 0 })) say("FAIL idle priority");
        for (volatile unsigned i = 0;; i++) {}
    }
    if (pipe2(numbers, O_CLOEXEC | O_NONBLOCK)) say("FAIL pipe");
    if (sound >= 0 && !fast) pin(sound);   /* it stays where it is started; a busy one goes to core 1 by itself */
    int alive = -1, st;
    pid_t rx = start_receiver(&alive);
    if (other >= 0) pin(other); else if (sound >= 0) pin(0);
    double last = 0;
    for (;;) {   /* once a second, as the starter: hear the receiver, hand over a DAC, look at the hub */
        char beat[64];
        double t = now_s();
        while (read(alive, beat, sizeof beat) > 0) {}
        give_usb();
        access("/sys/bus/usb/devices/1-1", F_OK);
        if (waitpid(rx, &st, WNOHANG) == rx) { say("RECEIVER ENDED %d", WIFEXITED(st) ? WEXITSTATUS(st) : -WTERMSIG(st)); for (;;) pause(); }
        if (t - last >= 9.95) {
            count(); last = t;
            static int lazy;   /* c_lazy=1: the clean-ups (RCU) saved up, and at once, by turns */
            if (number("c_lazy") == 1) { lazy = !lazy; if (!put("/sys/module/rcutree/parameters/enable_rcu_lazy", lazy ? "1" : "0")) say("FAIL clean-ups"); say("saved up: %d", lazy); }
        }
        nap_ms(1000);
    }
}
