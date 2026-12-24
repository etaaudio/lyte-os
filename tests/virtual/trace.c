/* As irq/count.c, but one 10 s window of Linux's own trace: which timers and interrupts go off, by name and core. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <unistd.h>
#define T "/sys/kernel/tracing/"
static void put(const char *p, const char *v) { int f = open(p, O_WRONLY); if (f < 0 || write(f, v, strlen(v)) < 0) printf("%s: %m\n", p); close(f); }
int main(void)
{
    if (fork()) { execl("/starter", "starter", NULL); for (;;) pause(); }
    sleep(1);
    int c = open("/dev/console", O_RDWR); dup2(c, 1); dup2(c, 2); setvbuf(stdout, NULL, _IOLBF, 0);
    cpu_set_t z; CPU_ZERO(&z); CPU_SET(0, &z); sched_setaffinity(0, sizeof z, &z);
    if (mount("t", T, "tracefs", 0, NULL)) printf("tracefs: %m\n");
    put(T "buffer_size_kb", "4096");
    sleep(12);
    static const char *e[] = { "timer/hrtimer_expire_entry", "timer/timer_expire_entry", "irq/irq_handler_entry", "sched/sched_wakeup" };
    char p[128];
    for (int i = 0; i < 4; i++) { snprintf(p, sizeof p, T "events/%s/enable", e[i]); put(p, "1"); }
    put(T "trace", "\n"); sleep(10); put(T "tracing_on", "0");
    static struct { char k[120]; int n; } r[300]; int n = 0; static char l[1024];
    FILE *f = fopen(T "trace", "r");
    while (f && fgets(l, sizeof l, f)) {
        char *cpu = strchr(l, '['), *k = NULL, key[120];
        if (l[0] == '#' || !cpu) continue;
        if ((k = strstr(l, "function="))) k[strcspn(k, " \n")] = 0; else if ((k = strstr(l, "name="))) k[strcspn(k, "\n")] = 0; else if ((k = strstr(l, "comm="))) k[strcspn(k, " \n")] = 0; else continue;
        snprintf(key, sizeof key, "core %d %s %s", atoi(cpu + 1), strstr(l, "hrtimer_expire") ? "hrtimer" : strstr(l, "timer_expire") ? "timer" : strstr(l, "irq_handler") ? "irq" : "wakes", k);
        int i = 0; while (i < n && strcmp(r[i].k, key)) i++;
        if (i == n) { if (n == 300) continue; strcpy(r[n++].k, key); }
        r[i].n++;
    }
    for (int i = 0; i < n; i++) printf("TRACE %5.1f a second: %s\n", r[i].n / 10., r[i].k);
    printf("TRACED\n"); for (;;) pause();
}
