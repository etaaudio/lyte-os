/* The HAT: the calls of usb.h that differ for it, each doing the same. SPDX-License-Identifier: MIT */
#ifndef LYTE_HAT_H
#define LYTE_HAT_H
#include "usb.h"
bool hat_fast(void);
bool hat_settle(void);
bool hat_open(void);
unsigned hat_formats(usb_format *f, unsigned max);
const char *hat_name(void);
void hat_close(void);
const char *hat_why(void);
bool hat_start(uint8_t bytes, uint32_t rate);
uint8_t *hat_piece(uint32_t *frames);
bool hat_send(void);
void hat_wait(uint64_t until);
bool hat_collect(void);
int64_t hat_left_ns(void);
const usb_stats *hat_count(void);
#endif
