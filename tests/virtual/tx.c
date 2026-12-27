/* The pretend PC: makes near-silent WAV files and plays them with ETA's own sender. */
#define _GNU_SOURCE
#include "quiet.h"
#include <fcntl.h>
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
static void le(FILE *f, uint32_t v, int n) { while (n--) { fputc((int)(v & 255), f); v >>= 8; } }
int main(void)
{
    mount("proc", "/proc", "proc", 0, NULL); mount("sys", "/sys", "sysfs", 0, NULL); mount("dev", "/dev", "devtmpfs", 0, NULL);
    int c = open("/dev/console", O_RDWR); dup2(c, 0); dup2(c, 1); dup2(c, 2); setvbuf(stdout, NULL, _IOLBF, 0);
    for (int i = 0; i < 2; i++) { struct ifreq r = { .ifr_name = "eth0" }; if (!i) strcpy(r.ifr_name, "lo"); int s = socket(AF_INET6, SOCK_DGRAM, 0); ioctl(s, SIOCGIFFLAGS, &r); r.ifr_flags |= IFF_UP; if (ioctl(s, SIOCSIFFLAGS, &r)) printf("up: %m\n"); close(s); }
    static const uint32_t rates[] = { 44100, 48000, 88200, 96000, 176400, 192000 };
    const char *cy = getenv("cycle"), *se = getenv("secs"); if (!cy) cy = "500"; if (!se) se = "4";
    sleep(8);
    for (int k = 0; k < 13; k++) {   /* 24 and 16 bit in turn, so that every step changes something; the last like the first */
        int bytes = k % 2 ? 2 : 3; uint32_t rate = rates[k / 2 % 6], n = rate * (uint32_t)atoi(se);
        FILE *f = fopen("/a.wav", "w"); static char big[1 << 20]; setvbuf(f, big, _IOFBF, sizeof big);
        fputs("RIFF", f); le(f, 36 + n * 2 * (uint32_t)bytes, 4); fputs("WAVEfmt ", f); le(f, 16, 4); le(f, 1, 2); le(f, 2, 2); le(f, rate, 4); le(f, rate * 2 * (uint32_t)bytes, 4); le(f, 2 * (uint32_t)bytes, 2); le(f, 8 * (uint32_t)bytes, 2); fputs("data", f); le(f, n * 2 * (uint32_t)bytes, 4);
        for (uint32_t i = 0; i < n; i++) for (int ch = 0; ch < 2; ch++) le(f, (uint32_t)tone(i, ch, bytes), bytes);
        fclose(f);
        printf("SENDING %d bit %u Hz: %u frames\n", bytes * 8, rate, n);
        char cmd[16]; snprintf(cmd, sizeof cmd, "%d", atoi(se) + 1);
        pid_t p = fork();
        if (!p) { int o = open("/log", O_WRONLY | O_CREAT | O_TRUNC, 0644); dup2(o, 1); dup2(o, 2); execl("/eta-send", "eta-send", "--iface", "eth0", "--udp", "--device-id-file", "/id", "--file", "/a.wav", "--cycle", cy, "--seconds", cmd, NULL); _exit(9); }
        int st; waitpid(p, &st, 0);
        static char l[65536]; int o = open("/log", O_RDONLY); ssize_t m = read(o, l, sizeof l - 1); close(o); l[m > 0 ? m : 0] = 0;
        char *t = l + strlen(l); for (int q = 0; q < 3 && t > l; t--) if (t[-1] == '\n' && ++q == 3) break;
        printf("  ended %d: %s\n", WEXITSTATUS(st), t);
        sleep(1);
    }
    printf("ALL SENT\n"); sleep(1); reboot(RB_POWER_OFF); for (;;) pause();
}
