/* The card's DAC, for main.c alone: a USB DAC, or the HAT if there is none USB_FIRST_NS after the start. What has played once
 * stays until the next start: pulling out the USB DAC must not send the music, at its volume, to other speakers.
 * SPDX-License-Identifier: MIT */
#ifndef LYTE_EITHER_H
#define LYTE_EITHER_H
#include "hat.h"
#include <stdio.h>

#define USB_FIRST_NS 5000000000ull   /* a USB DAC that gets its power with the Pi needs a moment */

static bool on_hat, chosen;   /* the one in use, or tried last; chosen: it has played */

static bool either_open(void)
{
    static uint64_t hat_from;
    if (!hat_from) hat_from = now_ns() + USB_FIRST_NS;
    if (chosen) return on_hat ? hat_open() : usb_open();
    on_hat = false;
    return usb_open() || (now_ns() >= hat_from && (on_hat = true, hat_open()));
}
static const char *either_why(void)
{
    static char b[96];   /* ETA's list of DACs shows the first 40 letters: the usual text must fit */
    if (chosen || !on_hat) return on_hat ? hat_why() : usb_why();
    snprintf(b, sizeof b, "%s, %s", usb_why(), hat_why());
    return b;
}
static bool either_send(void) { return chosen = true, on_hat ? hat_send() : usb_send(); }
static bool either_fast(void) { return usb_fast() && hat_fast(); }

#define usb_open either_open
#define usb_why either_why
#define usb_send either_send
#define usb_fast either_fast
#define usb_settle() (on_hat ? hat_settle() : usb_settle())
#define usb_formats(f, max) (on_hat ? hat_formats(f, max) : usb_formats(f, max))
#define usb_name() (on_hat ? hat_name() : usb_name())
#define usb_close() (on_hat ? hat_close() : usb_close())
#define usb_start(bytes, rate) (on_hat ? hat_start(bytes, rate) : usb_start(bytes, rate))
#define usb_piece(frames) (on_hat ? hat_piece(frames) : usb_piece(frames))
#define usb_wait(until) (on_hat ? hat_wait(until) : usb_wait(until))
#define usb_collect() (on_hat ? hat_collect() : usb_collect())
#define usb_left_ns() (on_hat ? hat_left_ns() : usb_left_ns())
#define usb_count() (on_hat ? hat_count() : usb_count())
/* usb_block stays the USB DAC's own: the HAT has no packets. */
#endif
