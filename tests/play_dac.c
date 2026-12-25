/* A pretend DAC in real time, in place of rx/usb.c: checks each frame it is given against ETA's test signal.
 * One line of results whenever a stream ends. SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "../rx/usb.h"
#include "eta_testsignal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static const uint32_t rates[] = { 44100, 48000, 96000, 384000 };
static uint8_t buf[8192];
static uint32_t rate, frames;
static uint8_t bytes;
static double part;
static unsigned count, wakes, dry0;
static uint64_t latest;   /* the most this computer woke the receiver too late */
static uint64_t began, tick, first, last;   /* first, last: the test signal */
static usb_stats n;
static eta_ts ts;
static eta_ts_sync_state st;
static bool locked, sounding, fast;
static uint64_t piece = USB_PIECE_NS;   /* fast mode: 0.125 ms */
static double part_of = 1000;           /* pieces a second */
/* In a group (tests/play_group.sh, which sets DAC_PPM): its clock runs that much fast, frames left out or played twice are followed
 * and counted, and it says when it plays which frame. */
static double ppm = 100;
static bool group;
static uint64_t slips, jumps, tell;
static uint64_t at, wrong, checked, silent, quiet, woke0;

uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000 + (uint64_t)t.tv_nsec;
}
bool usb_open(void)
{
    const char *e = getenv("DAC_PPM");
    if (e) { group = true; ppm = atof(e); }
    return true;
}
bool usb_fast(void) { piece = 125000; part_of = 8000; return fast = true; }
void usb_block(unsigned us) { piece = us * 1000ull; part_of = 1e6 / us; }
bool usb_settle(void) { return true; }
const char *usb_name(void) { return "Pretend DAC"; }
const char *usb_why(void) { return ""; }
void usb_close(void) {}
const usb_stats *usb_count(void) { return &n; }
unsigned usb_formats(usb_format *f, unsigned max)
{
    unsigned k = 0;
    for (uint8_t b = 2; b <= 4; b++) for (int i = 0; i < 4 && k < max; i++) f[k++] = (usb_format){ b, rates[i] };
    return k;
}
static void result(void)
{
    if (checked && group) printf("GROUP %llu slips, %llu jumps\n", (unsigned long long)slips, (unsigned long long)jumps);
    if (checked) printf("PLAYED %u Hz %u bit: %llu frames, %llu wrong, %llu silent inside, dry %u, %.0f wake-ups a second, woken up to %.1f ms late\n", rate, bytes * 8,
        (unsigned long long)checked, (unsigned long long)wrong, (unsigned long long)silent, n.dry - dry0, (wakes - woke0) * 1e9 / (double)(last - first), (double)latest / 1e6);
    latest = 0;
    checked = wrong = silent = quiet = first = 0;
    locked = false;
    memset(&st, 0, sizeof st);
}
bool usb_start(uint8_t b, uint32_t r)
{
    result();
    n = (usb_stats){ 0 };
    bytes = b; rate = r; count = 0; part = 0; sounding = false;
    tick = now_ns() + 10000000;
    return true;
}
uint8_t *usb_piece(uint32_t *k)
{
    if (count == (fast ? 32000000 / piece : USB_PIECES)) return NULL;
    *k = frames = (uint32_t)(rate * (1 + ppm * 1e-6) / part_of + part);   /* its clock runs 100 ppm fast */
    return memset(buf, 0, (size_t)frames * bytes * 2);
}
static bool fits(uint64_t to, eta_format f, uint32_t from)   /* the rest of this piece is the signal from frame `to` on */
{
    return !eta_ts_check(&ts, f, ts.start + to, buf + from * bytes * 2u, frames - from, NULL);
}
static void check(void)
{
    static const eta_format f[] = { [2] = ETA_FMT_S16_LE, [3] = ETA_FMT_S24_3LE, [4] = ETA_FMT_S32_LE };
    uint32_t bpf = bytes * 2u, from = 0;
    if (!locked) {
        int64_t o = eta_ts_sync(&st, f[bytes], buf, frames, &ts);
        if (o < 0) return;
        locked = true;
        at = 0;
        first = now_ns();
        woke0 = wakes;
        dry0 = n.dry;
        latest = 0;
        from = (uint32_t)o;
        if (from >= frames) { at = (uint64_t)0 - (from - frames); return; }   /* the rest of the preamble comes first */
    }
    for (uint32_t i = from; i < frames; i++, at++) {
        static const uint8_t none[8];
        if ((int64_t)at < 0) continue;
        if (!memcmp(buf + i * bpf, none, bpf)) { quiet++; continue; }
        if (quiet >= rate / 125 && !group) { result(); check(); return; }   /* 8 ms of silence or more: a stream of its own, with its own line */
        if (group && !fits(at, f[bytes], i)) {
            for (int64_t by = 1; by < rate / 5; by++) {
                if (fits(at + (uint64_t)by, f[bytes], i)) at += (uint64_t)by; else if (fits(at - (uint64_t)by, f[bytes], i)) at -= (uint64_t)by; else continue;
                if (by == 1) slips++; else jumps++;
                break;
            }
        }
        if (group && now_ns() > tell) {   /* this frame will play when what is queued before it has */
            tell = now_ns() + 50000000;
            printf("AT %llu %llu\n", (unsigned long long)(began + (count - 1) * piece + i * 1000000000ull / rate), (unsigned long long)at);
        }
        wrong += eta_ts_check(&ts, f[bytes], ts.start + at, buf + i * bpf, 1, NULL);
        checked++;
        silent += quiet;   /* silence counts once sound follows it */
        quiet = 0;
        last = now_ns();
    }
}
bool usb_send(void)
{
    if (usb_left_ns() <= 0) { began = now_ns() - count * piece; n.dry += sounding; }
    part += rate * (1 + ppm * 1e-6) / part_of - frames;
    count++;
    sounding = true;
    check();
    if (checked && now_ns() - last > 200000000) result();
    return true;
}
int64_t usb_left_ns(void) { return count ? (int64_t)(began + count * piece) - (int64_t)now_ns() : 0; }
bool usb_collect(void)
{
    wakes++;
    while (count && began + piece <= now_ns()) { began += piece; count--; n.frames += (uint64_t)(rate / part_of); n.feedback++; }
    return true;
}
void usb_wait(uint64_t until)
{
    if (fast) return;
    uint64_t t = now_ns();
    while (tick <= t) tick += 10000000;
    if (until > tick) until = tick;
    if (until > t) clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &(struct timespec){ (time_t)(until / 1000000000), (long)(until % 1000000000) }, NULL);
    t = now_ns();
    if (t > until && t - until > latest) latest = t - until;
}
