/* Direct output to a HAT on the Pi's I2S pins, with the same calls as usb.c: the Pi2AES card has this file instead of that one.
 * Linux's driver sets up the HAT and its clocks. Then one ring of memory goes to the sound port over and over, by itself, and
 * this writes a little ahead of it: no sound library, no thread, no waiting. It stands alone, so that others can use it.
 * docs/designs/hat-card.md. SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "usb.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <sound/asound.h>

/* The ring interrupts twice a round: every 0.74 s at 44.1 kHz. That is not a delay: only MOST_NS of it is ever filled. */
enum { RING = 65536, CLOSE = 8, MOST_NS = 32000000 };   /* frames; CLOSE: too near to what is being read to write there */

static struct {
    int fd;
    uint8_t *mem;                 /* the ring */
    size_t mem_n;
    unsigned in, out;             /* bytes a frame: from the receiver, and in the ring, where 24 bits take 4 */
    uint32_t rate, phase, next;   /* phase: what is left over, in 1/8000 frame */
    uint64_t hw, sent, at;        /* frames read by the sound port, and handed over, since the start; at: when hw was looked up */
    uint32_t frames;              /* in the piece being filled */
    bool dead, ran, fast;
    usb_format f[12];
    unsigned nf;
    usb_stats n;
    char why[96];
    uint8_t piece[(192000 / 8000 + 1) * 8];
} h = { .fd = -1 };

uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
const usb_stats *usb_count(void) { return &h.n; }
const char *usb_name(void) { return "Pi2AES"; }
const char *usb_why(void) { return h.why; }
bool usb_fast(void) { return h.fast = true; }
unsigned usb_formats(usb_format *f, unsigned max)
{
    unsigned n = h.nf < max ? h.nf : max;
    memcpy(f, h.f, n * sizeof *f);
    return n;
}

static bool lost(const char *step)
{
    snprintf(h.why, sizeof h.why, "HAT lost: %s (%d)", step, errno);
    if (h.mem) munmap(h.mem, h.mem_n);
    if (h.fd >= 0) close(h.fd);
    h.mem = NULL;
    h.fd = -1;
    return false;
}
void usb_close(void) { if (h.fd >= 0) lost("it stopped"); }

/* ---- the driver's settings: everything allowed, except what is asked for ---- */
static void one_of(struct snd_pcm_hw_params *p, int what, unsigned v)
{
    struct snd_mask *m = &p->masks[what - SNDRV_PCM_HW_PARAM_FIRST_MASK];
    memset(m, 0, sizeof *m);
    m->bits[v / 32] = 1u << v % 32;
}
static void exactly(struct snd_pcm_hw_params *p, int what, unsigned v)
{
    p->intervals[what - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL] = (struct snd_interval){ .min = v, .max = v, .integer = 1 };
}
static int ask(unsigned long how, uint8_t bytes, uint32_t rate)
{
    struct snd_pcm_hw_params p;
    memset(&p, 0, sizeof p);
    memset(p.masks, 0xff, sizeof p.masks);
    for (size_t i = 0; i < sizeof p.intervals / sizeof *p.intervals; i++) p.intervals[i].max = UINT_MAX;
    p.rmask = p.info = ~0u;
    one_of(&p, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_MMAP_INTERLEAVED);
    one_of(&p, SNDRV_PCM_HW_PARAM_FORMAT, bytes == 2 ? SNDRV_PCM_FORMAT_S16_LE : SNDRV_PCM_FORMAT_S24_LE);
    one_of(&p, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    exactly(&p, SNDRV_PCM_HW_PARAM_CHANNELS, 2);
    exactly(&p, SNDRV_PCM_HW_PARAM_RATE, rate);
    exactly(&p, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, RING / 2);
    exactly(&p, SNDRV_PCM_HW_PARAM_BUFFER_SIZE, RING);
    return ioctl(h.fd, how, &p);
}

bool usb_open(void)
{
    static const uint32_t rates[] = { 44100, 48000, 88200, 96000, 176400, 192000 };
    if ((h.fd = open("/dev/snd/pcmC0D0p", O_RDWR | O_NONBLOCK | O_CLOEXEC)) < 0) {
        snprintf(h.why, sizeof h.why, "no HAT: the Pi2AES was not found");
        return false;
    }
    h.nf = 0;
    for (uint8_t bytes = 2; bytes <= 3; bytes++)
        for (size_t i = 0; i < sizeof rates / sizeof *rates; i++)
            if (!ask(SNDRV_PCM_IOCTL_HW_REFINE, bytes, rates[i])) h.f[h.nf++] = (usb_format){ bytes, rates[i] };
    if (!h.nf) return lost("it accepts no known rate");
    return true;
}

/* Where the sound port is now. */
static void look(void)
{
    struct snd_pcm_sync_ptr s = { .flags = SNDRV_PCM_SYNC_PTR_HWSYNC | SNDRV_PCM_SYNC_PTR_APPL | SNDRV_PCM_SYNC_PTR_AVAIL_MIN };
    if (ioctl(h.fd, SNDRV_PCM_IOCTL_SYNC_PTR, &s) || s.s.status.state != SNDRV_PCM_STATE_RUNNING) { h.dead = true; return; }
    h.at = now_ns();
    if (s.s.status.hw_ptr == h.hw) return;
    h.hw = h.n.frames = s.s.status.hw_ptr;
    h.n.feedback++;   /* the HAT's own clock moves on: what a USB DAC says with its feedback */
}

int64_t usb_left_ns(void)
{
    int64_t left = (int64_t)(h.sent - h.hw) * 1000000000 / (h.rate ? h.rate : 1) - (int64_t)(now_ns() - h.at);
    return left > 0 ? left : 0;
}

bool usb_collect(void)
{
    if (h.fd < 0) return false;
    look();
    return !h.dead;
}

bool usb_start(uint8_t bytes, uint32_t rate)
{
    if (h.mem) {   /* let what is queued play out, then stop */
        for (uint64_t end = now_ns() + 100000000; usb_left_ns() && now_ns() < end && usb_collect();) {}
        ioctl(h.fd, SNDRV_PCM_IOCTL_DROP);
        munmap(h.mem, h.mem_n);
        h.mem = NULL;
        if (ioctl(h.fd, SNDRV_PCM_IOCTL_HW_FREE)) return lost("could not stop it");
    }
    if (bytes < 2 || bytes > 3 || ask(SNDRV_PCM_IOCTL_HW_PARAMS, bytes, rate)) return lost("it refused the rate or sample size");
    /* It never stops by itself. Linux makes silent what has played, whenever we look and twice a round: held up, it plays that, not old sound. */
    struct snd_pcm_sw_params s = { .period_step = 1, .avail_min = 1, .start_threshold = LONG_MAX, .stop_threshold = LONG_MAX, .silence_size = LONG_MAX };
    if (ioctl(h.fd, SNDRV_PCM_IOCTL_SW_PARAMS, &s) || ioctl(h.fd, SNDRV_PCM_IOCTL_PREPARE)) return lost("it refused to get ready");
    h.in = bytes * 2u;
    h.out = bytes == 2 ? 4 : 8;
    h.mem_n = (size_t)RING * h.out;
    h.mem = mmap(NULL, h.mem_n, PROT_READ | PROT_WRITE, MAP_SHARED, h.fd, SNDRV_PCM_MMAP_OFFSET_DATA);
    if (h.mem == MAP_FAILED) { h.mem = NULL; return lost("no sound memory"); }
    h.rate = rate;
    h.hw = h.sent = h.phase = 0;
    h.dead = h.ran = false;
    h.n = (usb_stats){ 0 };
    if (ioctl(h.fd, SNDRV_PCM_IOCTL_START)) return lost("it refused to start");
    h.at = now_ns();
    return true;
}

bool usb_settle(void)   /* until its clock is seen to run, over silence */
{
    for (uint64_t end = now_ns() + 300000000; !h.hw;) {
        if (!usb_collect()) return lost("it stopped at once");
        if (now_ns() > end) return lost("its clock does not run");
    }
    return true;
}

uint8_t *usb_piece(uint32_t *frames)   /* 0.125 ms */
{
    if (h.dead || usb_left_ns() >= MOST_NS) return NULL;
    h.next = h.phase + h.rate;
    *frames = h.frames = h.next / 8000;
    h.next %= 8000;
    return memset(h.piece, 0, sizeof h.piece);
}

bool usb_send(void)
{
    look();
    if (h.dead) return false;
    if (h.sent < h.hw + CLOSE) {   /* it ran dry: go on a little ahead of it */
        h.n.dry += h.ran;
        h.sent = h.hw + h.rate / 8000;
    }
    for (uint32_t k = 0; k < h.frames; k++, h.sent++) {
        const uint8_t *p = h.piece + (size_t)k * h.in;
        uint8_t *o = h.mem + (size_t)(h.sent % RING) * h.out;
        if (h.out == 4) { memcpy(o, p, 4); continue; }
        int32_t v[2];
        for (int c = 0; c < 2; c++, p += 3) v[c] = (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 8;
        memcpy(o, v, 8);
    }
    h.phase = h.next;
    h.ran = true;
    return true;
}

void usb_wait(uint64_t until)
{
    uint64_t now = now_ns();
    if (!h.fast && until > now) nanosleep(&(struct timespec){ 0, until - now < 1000000 ? (long)(until - now) : 1000000 }, NULL);
}
