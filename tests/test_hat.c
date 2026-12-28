/* rx/hat.c against a pretend HAT, sample by sample: nothing changed, lost or played twice. SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <sound/asound.h>

enum { FRAMES = 65536 };
static uint64_t T = 1000000000, began;         /* the pretend time; when it started */
static double ppm;
static bool there = true, clock_runs = true, running;
static unsigned rate, wide;                    /* wide: 24 bits in 4 bytes */
static _Alignas(8) uint8_t ring[FRAMES * 8];
static uint64_t pos, cleared, sound, silent;            /* frames read; of them sound and silence */
static int32_t expect;                         /* the next sample that must come */

/* What is sent: 1, 2, 3... on the left, the same negative on the right, never 0 within a test. */
static int32_t left_of(uint64_t i) { return (int32_t)(i % (wide ? 8000000 : 32000)) + 1; }
static uint64_t next_out, next_in;

static void clear(void)   /* as Linux does with silence_size at its most: what has just played */
{
    for (; cleared < pos; cleared++) memset(ring + cleared % FRAMES * (wide ? 8 : 4), 0, wide ? 8 : 4);
}

static void run_to(uint64_t t)
{
    if (t > T) T = t;
    if (!running || !clock_runs) return;
    uint64_t to = (uint64_t)((double)(T - began) * rate * (1 + ppm * 1e-6) / 1e9);
    for (; pos < to; pos++) {
        if (pos % (FRAMES / 2) == 0) clear();   /* its interrupt */
        const uint8_t *p = ring + pos % FRAMES * (wide ? 8 : 4);
        int32_t l, r;
        if (wide) { memcpy(&l, p, 4); memcpy(&r, p + 4, 4); }
        else { int16_t a[2]; memcpy(a, p, 4); l = a[0]; r = a[1]; }
        if (!l && !r) { silent++; continue; }
        expect = left_of(next_out++);
        if (l != expect || r != -expect) { printf("frame %llu: %d %d, not %d\n", (unsigned long long)pos, l, r, expect); assert(0); }
        sound++;
    }
}

static int f_open(const char *p, int flags) { (void)flags; assert(!strcmp(p, "/dev/snd/pcmC0D0p")); if (there) return 77; errno = ENOENT; return -1; }
static int f_close(int fd) { assert(fd == 77); running = false; return 0; }
static void *f_mmap(void *a, size_t n, int pr, int fl, int fd, off_t o) { (void)a; (void)pr; (void)fl; assert(fd == 77 && !o && n == FRAMES * (wide ? 8u : 4u)); return ring; }
static int f_munmap(void *a, size_t n) { (void)n; assert(a == ring); return 0; }
static int f_clock(clockid_t c, struct timespec *t) { (void)c; run_to(T + 300); *t = (struct timespec){ (time_t)(T / 1000000000), (long)(T % 1000000000) }; return 0; }

static int f_ioctl(int fd, unsigned long what, ...)
{
    va_list a;
    va_start(a, what);
    void *arg = va_arg(a, void *);
    va_end(a);
    assert(fd == 77);
    run_to(T + 1000);
    if (what == SNDRV_PCM_IOCTL_HW_REFINE || what == SNDRV_PCM_IOCTL_HW_PARAMS) {
        struct snd_pcm_hw_params *p = arg;
        const struct snd_interval *i = p->intervals - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL;
        uint32_t f = p->masks[SNDRV_PCM_HW_PARAM_FORMAT - SNDRV_PCM_HW_PARAM_FIRST_MASK].bits[0];
        assert(i[SNDRV_PCM_HW_PARAM_CHANNELS].min == 2 && i[SNDRV_PCM_HW_PARAM_BUFFER_SIZE].min == FRAMES && i[SNDRV_PCM_HW_PARAM_TICK_TIME].max == UINT_MAX);
        assert(f == 1u << SNDRV_PCM_FORMAT_S16_LE || f == 1u << SNDRV_PCM_FORMAT_S24_LE);
        if (i[SNDRV_PCM_HW_PARAM_RATE].max > 192000) { errno = EINVAL; return -1; }
        if (what == SNDRV_PCM_IOCTL_HW_PARAMS) { assert(!running); rate = i[SNDRV_PCM_HW_PARAM_RATE].min; wide = f != 1u << SNDRV_PCM_FORMAT_S16_LE; memset(ring, 0x55, sizeof ring); }
        return 0;
    }
    if (what == SNDRV_PCM_IOCTL_SW_PARAMS) { assert(((struct snd_pcm_sw_params *)arg)->stop_threshold == LONG_MAX && ((struct snd_pcm_sw_params *)arg)->silence_size == LONG_MAX); return 0; }
    if (what == SNDRV_PCM_IOCTL_START) { running = true; began = T; pos = cleared = next_in = next_out = 0; memset(ring, 0, sizeof ring); return 0; }
    if (what == SNDRV_PCM_IOCTL_DROP) { assert(next_out == next_in); running = false; return 0; }   /* all that was sent has played */
    if (what == SNDRV_PCM_IOCTL_SYNC_PTR) {
        struct snd_pcm_sync_ptr *s = arg;
        s->s.status.state = running ? SNDRV_PCM_STATE_RUNNING : SNDRV_PCM_STATE_DISCONNECTED;
        s->s.status.hw_ptr = pos;
        clear();
        return 0;
    }
    assert(what == SNDRV_PCM_IOCTL_PREPARE || what == SNDRV_PCM_IOCTL_HW_FREE);
    return 0;
}
#define open(p, f) f_open(p, f)
#define close f_close
#define mmap f_mmap
#define munmap f_munmap
#define ioctl f_ioctl
#define clock_gettime f_clock
#include "../rx/hat.c"
uint64_t now_ns(void)   /* usb.c has it on the card */
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static void play(double secs, int64_t keep)
{
    uint64_t end = T + (uint64_t)(secs * 1e9);
    uint32_t n;
    uint8_t *p;
    while (T < end) {
        assert(hat_collect());
        while (hat_left_ns() < keep && (p = hat_piece(&n))) {
            for (uint32_t k = 0; k < n; k++)
                for (int c = 0; c < 2; c++, p += wide ? 3 : 2) {
                    int32_t v = left_of(next_in);
                    if (c) { v = -v; next_in++; }
                    memcpy(p, &v, wide ? 3 : 2);   /* little-endian, as on the wire */
                }
            assert(hat_send());
        }
    }
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    there = false;
    assert(!hat_open() && !strcmp(hat_why(), "no Pi2AES"));
    there = true;
    usb_format f[30];
    assert(hat_fast() && hat_open() && hat_formats(f, 30) == 12 && f[0].bytes == 2 && f[11].bytes == 3 && f[11].rate == 192000);
    clock_runs = false;
    assert(hat_start(3, 44100) && !hat_settle() && strstr(hat_why(), "clock"));
    clock_runs = true;
    assert(hat_open());
    for (unsigned i = 0; i < 12; i++) {   /* every size and rate, one after the other without closing */
        ppm = i % 3 * 100. - 100;
        assert(hat_start(f[i].bytes, f[i].rate) && hat_settle());
        sound = silent = 0;
        play(2, 500000);   /* two seconds go round the whole ring, more than five times at 192 kHz */
        assert(!h.n.dry && silent < f[i].rate / 200 && sound > f[i].rate * 1.98);
        uint64_t s = silent;
        run_to(T + 3000000);   /* held up for longer than what is queued: silence, never old sound */
        play(.5, 500000);
        assert(h.n.dry == 1 && silent - s > f[i].rate / 500 && silent - s < f[i].rate / 250);
        s = silent;
        run_to(T + 2000000000);   /* and for longer than the ring */
        play(.5, 20000000);
        assert(h.n.dry == 2 && silent - s > f[i].rate * 1.9);
        uint64_t all = h.n.frames;
        play(1, 20000000);
        assert((double)(h.n.frames - all) > f[i].rate * .999 && (double)(h.n.frames - all) < f[i].rate * 1.001 && h.n.dry == 2);
        assert(hat_left_ns() > 19000000 && hat_left_ns() < 21000000);
    }
    assert(!hat_start(4, 44100) && strstr(hat_why(), "refused"));
    assert(hat_open() && hat_start(2, 44100) && hat_settle());
    running = false;
    assert(!hat_collect());
    hat_close();
    assert(strstr(hat_why(), "stopped") && !hat_collect());
    puts("ok HAT output: every sample, 16 and 24 bit, 44.1 to 192 kHz");
    return 0;
}
