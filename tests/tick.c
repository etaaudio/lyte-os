/* Counts the timer interrupts on core 1 while one program keeps it busy, as the receiver does in fast mode.
 * Runs as the first program in the emulator: see tick() in build.sh. SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

static long idle;   /* core 0's column of arch_timer */

static long timers(void)   /* core 1's */
{
    char b[512];
    long a = -1, c = -1;
    FILE *f = fopen("/proc/interrupts", "r");
    while (f && fgets(b, sizeof b, f)) {
        char *p = strchr(b, ':');
        if (p && strstr(b, "arch_timer") && sscanf(p + 1, "%ld %ld", &a, &c) == 2) break;
    }
    if (f) fclose(f);
    idle = a;
    return c;
}

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

int main(void)
{
    mount("proc", "/proc", "proc", 0, NULL);
    cpu_set_t s;
    CPU_ZERO(&s);
    CPU_SET(1, &s);
    int bad = sched_setaffinity(0, sizeof s, &s);
    for (double e = now() + 5; now() < e;) syscall(SYS_getppid);   /* let the start-up settle */
    long a = timers(), i = idle;
    double t = now();
    while (now() < t + 10) syscall(SYS_getppid);
    long b = timers();
    double s2 = now() - t;
    printf("tick: %s%.0f timer interrupts a second on the busy core, %.0f on the other\n", bad || a < 0 || b < 0 ? "BROKEN " : "", (double)(b - a) / s2, (double)(idle - i) / s2);
    fflush(stdout);
    for (;;) pause();
}
