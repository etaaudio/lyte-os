/* The pretend Pi: the card's own starter and receiver, plus this listener at the other end of Linux's loopback card. */
#include "hat.c"
#include "quiet.h"
uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
#include <sched.h>
#include <stdlib.h>
static uint64_t want, wrong, inside, quiet; static int fbytes; static uint32_t frate;
static void result(const char *why) { if (want) printf("HEARD %d bit %u Hz: %llu frames, %llu wrong, %llu silent inside (%s)\n", fbytes * 8, frate, (unsigned long long)want, (unsigned long long)wrong, (unsigned long long)inside, why); want = wrong = inside = quiet = 0; }
int main(void)
{
    if (fork()) { execl("/starter", "starter", NULL); for (;;) pause(); }
    sleep(1);
    int c = open("/dev/console", O_RDWR); dup2(c, 1); dup2(c, 2); setvbuf(stdout, NULL, _IOLBF, 0);
    cpu_set_t z; CPU_ZERO(&z); CPU_SET(0, &z); sched_setaffinity(0, sizeof z, &z);
    for (;;) {
        char b[512] = ""; int f = open("/proc/asound/card0/pcm0p/sub0/hw_params", O_RDONLY);
        if (f >= 0) { if (read(f, b, 511) < 0) b[0] = 0; close(f); }
        char *r = strstr(b, "rate: ");
        if (!r) { usleep(2000); continue; }
        fbytes = strstr(b, "S24_LE") ? 3 : 2; frate = (uint32_t)atoi(r + 6);
        h.fd = open("/dev/snd/pcmC0D1c", O_RDWR | O_NONBLOCK);
        struct snd_pcm_sw_params s = { .period_step = 1, .avail_min = 1, .start_threshold = 1, .stop_threshold = LONG_MAX };
        int e = ask(SNDRV_PCM_IOCTL_HW_PARAMS, (uint8_t)fbytes, frate) || ioctl(h.fd, SNDRV_PCM_IOCTL_SW_PARAMS, &s) || ioctl(h.fd, SNDRV_PCM_IOCTL_PREPARE);
        size_t n = (size_t)RING * (fbytes == 3 ? 8 : 4);
        uint8_t *in = e ? MAP_FAILED : mmap(NULL, n, PROT_READ, MAP_SHARED, h.fd, SNDRV_PCM_MMAP_OFFSET_DATA);
        if (in == MAP_FAILED || ioctl(h.fd, SNDRV_PCM_IOCTL_START)) { if (in != MAP_FAILED) munmap(in, n); close(h.fd); usleep(2000); continue; }
        printf("LISTENING %d bit %u Hz\n", fbytes * 8, frate);
        for (uint64_t got = 0;;) {
            struct snd_pcm_sync_ptr q = { .flags = 7 };
            if (ioctl(h.fd, SNDRV_PCM_IOCTL_SYNC_PTR, &q) || q.s.status.state != SNDRV_PCM_STATE_RUNNING) break;
            if (q.s.status.hw_ptr - got > RING) { printf("LISTENER fell behind\n"); got = q.s.status.hw_ptr; }
            for (; got < q.s.status.hw_ptr; got++) {
                int32_t v[2]; const uint8_t *p = in + got % RING * (fbytes == 3 ? 8u : 4u);
                if (fbytes == 3) memcpy(v, p, 8); else { int16_t a[2]; memcpy(a, p, 4); v[0] = a[0]; v[1] = a[1]; }
                if (!v[0] && !v[1]) { if (want && ++quiet > frate / 10) result("end"); continue; }
                inside += quiet; quiet = 0;
                wrong += v[0] != tone((uint32_t)want, 0, fbytes) || v[1] != tone((uint32_t)want, 1, fbytes);
                want++;
            }
            usleep(5000);
        }
        result("format changed");
        munmap(in, n); close(h.fd);
    }
}
