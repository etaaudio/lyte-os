/* PID 1 on QEMU's virt machine: 160 pieces queued, as at 20 ms. How long letting go takes, and pulling the DAC out while it plays. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <time.h>
#include <unistd.h>
enum { N = 160, LEN = 192 };
static struct { struct usbdevfs_urb u; struct usbdevfs_iso_packet_desc d[1]; } x[N]; static char buf[N][LEN]; static int look, flight;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static int nopoll;
static void poll_(void) { if (nopoll) { usleep(500); return; } char b[64]; if (pread(look, b, 63, 0) <= 0) printf("look: %m\n"); }
static int take(void)
{
    char p[64]; int fd = -1;
    unsigned c0 = 0, c1 = 1; struct usbdevfs_setinterface a = { 1, 1 };
    for (int i = 2; i < 30 && fd < 0; i++) {   /* a hub refuses */
        snprintf(p, sizeof p, "/dev/bus/usb/001/%03d", i);
        if ((fd = open(p, O_RDWR)) < 0) continue;
        if (ioctl(fd, USBDEVFS_CLAIMINTERFACE, &c0) || ioctl(fd, USBDEVFS_CLAIMINTERFACE, &c1) || ioctl(fd, USBDEVFS_SETINTERFACE, &a)) { close(fd); fd = -1; }
    }
    if (fd < 0) return fd;
    memset(x, 0, sizeof x); flight = 0;
    return fd;
}
static long play(int fd, double secs)   /* pieces played; stops at the first error */
{
    long done = 0;
    for (double end = now() + secs; now() < end;) {
        struct usbdevfs_urb *u; poll_();
        while (!ioctl(fd, USBDEVFS_REAPURBNDELAY, &u)) { flight--; done++; u->usercontext = NULL; if (u->status || u->iso_frame_desc[0].status) { printf("  bad piece %d %d\n", u->status, u->iso_frame_desc[0].status); return done; } }
        if (errno != EAGAIN) { printf("  collect: %m\n"); return done; }
        for (int i = 0; i < N; i++) if (!x[i].u.usercontext) {
            x[i].u = (struct usbdevfs_urb){ .type = USBDEVFS_URB_TYPE_ISO, .endpoint = 1, .flags = USBDEVFS_URB_ISO_ASAP, .buffer = buf[i], .buffer_length = LEN, .number_of_packets = 1, .usercontext = &x[i] };
            x[i].d[0].length = LEN;
            if (ioctl(fd, USBDEVFS_SUBMITURB, &x[i].u)) { printf("  submit: %m\n"); return done; }
            flight++;
        }
    }
    return done;
}
static void let_go(int fd, const char *w) { int n = flight; double t = now(); close(fd); printf("LET GO %s: %d queued, %.0f ms\n", w, n, (now() - t) * 1e3); }
int main(void)
{
    mount("proc", "/proc", "proc", 0, NULL); mount("sys", "/sys", "sysfs", 0, NULL); mount("dev", "/dev", "devtmpfs", 0, NULL); int c = open("/dev/console", O_RDWR); dup2(c, 1); dup2(c, 2); setvbuf(stdout, NULL, _IOLBF, 0);
    nopoll = !!getenv("nopoll"); sleep(2); cpu_set_t one; CPU_ZERO(&one); CPU_SET(1, &one); sched_setaffinity(0, sizeof one, &one);
    look = open("/sys/module/xhci_hcd/parameters/lyte", O_RDONLY);
    int fd = take(); printf("device %d\n", fd); long n = play(fd, 1); printf("played %ld\n", n); let_go(fd, "plugged in");
    for (int k = 0; k < 3; k++) {
        double t = now(); while ((fd = take()) < 0 && now() < t + 6) { poll_(); usleep(100000); }
        if (fd < 0) { printf("NOT BACK\n"); break; }
        n = play(fd, 1); printf("BACK, played %ld a second\n", n);
        printf("PULL\n"); play(fd, 5); let_go(fd, "pulled out");
        t = now(); while (now() < t + 1.5) { poll_(); usleep(1000); }
        printf("PLUG\n"); sleep(1);
    }
    printf("TEST END\n"); sleep(1); reboot(RB_POWER_OFF); for (;;) pause();
}
