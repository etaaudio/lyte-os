/* The pretend Pi: the card's own starter and receiver, and a count of every interrupt, 10 s at a time, at two limits for the network chip. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
typedef struct { char n[32]; unsigned long c[2]; } row;
static int rd(row *r)
{
    static char b[32768]; int f = open("/proc/interrupts", O_RDONLY), n = 0; ssize_t k, m = 0; while ((k = read(f, b + m, sizeof b - 1 - (size_t)m)) > 0) m += k; close(f); b[m] = 0;
    char *s, *l = strtok_r(b, "\n", &s);
    while ((l = strtok_r(NULL, "\n", &s)) && n < 60) { char *p = strchr(l, ':'); if (!p || strstr(l, "Err:")) continue; *p++ = 0; l += strspn(l, " "); r[n].c[0] = strtoul(p, &p, 10); r[n].c[1] = strtoul(p, &p, 10); char *w = strrchr(p, ' '); snprintf(r[n].n, 32, "%s", *l >= '0' && *l <= '9' && w ? w + 1 : l); n++; }
    return n;
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
int main(void)
{
    if (fork()) { execl("/starter", "starter", NULL); for (;;) pause(); }
    sleep(1);
    int c = open("/dev/console", O_RDWR); dup2(c, 1); dup2(c, 2); setvbuf(stdout, NULL, _IOLBF, 0);
    cpu_set_t z; CPU_ZERO(&z); CPU_SET(0, &z); sched_setaffinity(0, sizeof z, &z);
    static row a[60], b[60];
    sleep(3);
    for (int w = -1; w < 8; w++) {   /* -1: before the music */
        const char *lim = w < 0 || w % 2 == 0 ? "50000000" : "500000000";
        int f = open("/sys/class/net/eth0/gro_flush_timeout", O_WRONLY); if (write(f, lim, strlen(lim)) < 0) printf("limit: %m\n"); close(f);
        if (!w) sleep(5);
        sleep(1);
        int n = rd(a); double t = now(); sleep(w < 0 ? 4 : 10); rd(b); t = now() - t;
        double sum = 0, one = 0; char s[400] = "";
        for (int i = 0; i < n; i++) { double x = (double)(b[i].c[0] - a[i].c[0]) / t, y = (double)(b[i].c[1] - a[i].c[1]) / t; sum += x + y; one += y; if (x + y >= .05) snprintf(s + strlen(s), sizeof s - strlen(s), " %s:%.1f+%.1f", a[i].n, x, y); }
        printf("COUNT %s limit %s ms: %.1f a second, sound core %.1f |%s\n", w < 0 ? "idle " : "music", lim[1] == '0' && strlen(lim) == 8 ? "50" : "500", sum, one, s);
    }
    printf("COUNTED\n"); for (;;) pause();
}
