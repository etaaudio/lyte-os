/* ETA receiver rules: messages in, sound out. No Linux or USB calls. docs/receiver-rules.md says which rules.
 * SPDX-License-Identifier: MIT */
#ifndef LYTE_ETA_H
#define LYTE_ETA_H
#include "../eta-protocol/common/eta_proto.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RX_MAX_RATE  768000
#define RX_FORMATS   48
#define RX_BUFFER_MIN 10        /* ms, as ETA allows */
#define RX_BUFFER_MAX 500
#define RX_FAST_MIN  500       /* us, the smallest in fast mode: what lasted 10 minutes on the real Pi */
#define RX_LAST_NS   3000000    /* less than this queued: add what there is now, missing or not */
#define RX_QUIET_NS  14000000   /* silence kept queued: lasts past the next 10 ms wake-up */

typedef struct { uint8_t ip[16]; uint32_t scope; uint16_t port; } rx_addr;
typedef struct { uint8_t format; uint32_t rate; } rx_format;

/* The program supplies these two. */
void rx_send(const rx_addr *to, const uint8_t *b, size_t n);
bool rx_output(eta_format f, uint32_t rate);   /* the DAC now runs in this format; false: it is gone */

void rx_init(const char *name, unsigned buffer_ms, const uint8_t id[ETA_DEVID_LEN], uint16_t epoch, uint32_t max_packet);
void rx_fast(unsigned buffer_us);   /* after rx_init: fast mode, with a core that never sleeps: small buffers may be asked for */
void rx_blocks(unsigned least_us);   /* this program can change its USB blocks, down to this, whenever rx_block() says so; 0: it can't */
void rx_most_block(unsigned us);     /* the largest it takes; without it: 2000 */
void rx_usual_block(unsigned us);    /* what automatic means in this program; without it: 125 under 10 ms of buffer, else 2000 */
/* After rx_init, for a program that can store songs (SPEC 10.4). mem: size bytes of addresses, which take memory only when written; room:
 * how many bytes the system has free now, called ten times a second; back: gives back the memory behind n bytes, which then read as anything. */
void rx_songs(uint8_t *mem, uint64_t size, uint64_t (*room)(void), void (*back)(uint8_t *at, size_t n));
unsigned rx_block(void);             /* how long a USB block should be now, us: what a sender asked for, else the usual */
void rx_dac(const char *name, const rx_format *f, unsigned n);   /* the DAC is there; n = 0: it is not */
void rx_numbers(const char *text);   /* the Pi's own figures, shown beside the DAC's name: up to 64 letters,
                                        * no spaces; after a space, a second line: where the interrupts come from */
void rx_cable_out(void);
void rx_packet(const uint8_t *b, size_t n, const rx_addr *from, uint64_t now);
/* The next n frames for the DAC, which has left_ns queued. out holds silence already. False: nothing to add yet. */
bool rx_take(uint8_t *out, uint32_t n, int64_t left_ns);
void rx_tick(uint64_t now, int64_t left_ns, unsigned dry);   /* after every wake-up; dry: times the DAC ran out */
#endif
