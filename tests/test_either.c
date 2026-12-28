/* rx/either.h: which DAC plays, a USB one or the HAT. SPDX-License-Identifier: MIT */
#undef NDEBUG
#include "../rx/hat.h"
#include <assert.h>
#include <string.h>

static uint64_t T = 1;
static bool usb_there, hat_there;
static usb_stats counts[2];
uint64_t now_ns(void) { return T; }
#define FAKE(d, there, n) \
    bool d##_open(void) { return there; } \
    const char *d##_why(void) { return "no " #d; } \
    const char *d##_name(void) { return #d; } \
    bool d##_fast(void) { return true; } \
    bool d##_settle(void) { return there; } \
    unsigned d##_formats(usb_format *f, unsigned max) { (void)f; (void)max; return n; } \
    void d##_close(void) {} \
    bool d##_start(uint8_t bytes, uint32_t rate) { (void)bytes; (void)rate; return there; } \
    uint8_t *d##_piece(uint32_t *frames) { *frames = n; return NULL; } \
    bool d##_send(void) { return there; } \
    void d##_wait(uint64_t until) { (void)until; } \
    bool d##_collect(void) { return there; } \
    int64_t d##_left_ns(void) { return n; } \
    const usb_stats *d##_count(void) { return &counts[n]; }
FAKE(usb, usb_there, 0)
FAKE(hat, hat_there, 1)
#include "../rx/either.h"

static bool all_are(int n)   /* every call goes to the same one */
{
    uint32_t k = 9;
    usb_piece(&k);
    usb_wait(0);
    return usb_formats(NULL, 0) == (unsigned)n && k == (uint32_t)n && usb_left_ns() == n && usb_count() == &counts[n] && !strcmp(usb_name(), n ? "hat" : "usb");
}

int main(void)
{
    assert(usb_fast());
    hat_there = true;
    assert(!usb_open() && !strcmp(usb_why(), "no usb"));   /* a USB DAC gets its time first */
    T += USB_FIRST_NS - 1;
    assert(!usb_open());
    T++;
    assert(usb_open() && all_are(1) && usb_start(3, 44100) && usb_settle() && usb_collect());
    usb_close();   /* it never played: a USB DAC may still come */
    usb_there = true;
    assert(usb_open() && all_are(0));
    usb_there = hat_there = false;
    assert(!usb_open() && !strcmp(usb_why(), "no usb, no hat"));
    usb_there = hat_there = true;
    assert(usb_open() && usb_send());
    usb_there = false;
    assert(!usb_collect());
    usb_close();
    assert(!usb_open() && all_are(0) && !strcmp(usb_why(), "no usb"));   /* pulled out: the HAT doesn't take over */
    chosen = false;
    assert(usb_open() && all_are(1) && usb_send());
    usb_there = true;
    hat_there = false;
    assert(!usb_open() && all_are(1) && !strcmp(usb_why(), "no hat"));   /* nor the other way round */
    puts("ok USB DAC or HAT: the USB one first, and no change once it has played");
    return 0;
}
