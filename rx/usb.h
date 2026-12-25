/* The USB DAC: taken once, never stopped. SPDX-License-Identifier: MIT */
#ifndef LYTE_USB_H
#define LYTE_USB_H
#include <stdbool.h>
#include <stdint.h>

#define USB_PIECE_NS 1000000ull   /* one piece of sound: 1 ms */
#define USB_PIECES   32           /* the most that can be queued */

typedef struct {
    uint64_t frames;     /* played */
    unsigned bad, dry;   /* packets that failed; times the queue ran out */
    unsigned feedback;   /* valid feedback transfers */
} usb_stats;

uint64_t now_ns(void);
bool usb_fast(void);                 /* before usb_open: pieces of 0.125 ms unless usb_block says so, never waits; false: this kernel can't say what is playing */
void usb_block(unsigned us);         /* fast mode: pieces of this from the next usb_start on, 125 to 2000 us */
bool usb_settle(void);               /* fast mode, after usb_start: until it knows what is playing, over silence; false: the DAC is gone */
typedef struct { uint8_t bytes; uint32_t rate; } usb_format;   /* bytes a sample: 2, 3 or 4 */

bool usb_open(void);                 /* takes the first suitable DAC; false: none */
unsigned usb_formats(usb_format *f, unsigned max);
const char *usb_name(void);
void usb_close(void);                /* it failed: let go of it, and remember why */
const char *usb_why(void);           /* why there is no DAC: the PC shows it */
bool usb_start(uint8_t bytes, uint32_t rate);   /* also to change format; nothing is queued yet; false: the DAC is let go */
uint8_t *usb_piece(uint32_t *frames);   /* room for the next 1 ms, filled with silence; NULL: the queue is full or the DAC gone */
bool usb_send(void);                 /* queues that piece */
void usb_wait(uint64_t until);       /* for the USB interrupt, or until then */
bool usb_collect(void);              /* takes back what has played; false: the DAC is gone */
int64_t usb_left_ns(void);           /* how long what is queued will last */
const usb_stats *usb_count(void);
#endif
