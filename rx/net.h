/* The network cable: ETA over UDP (SPEC 2.5). SPDX-License-Identifier: MIT */
#ifndef LYTE_NET_H
#define LYTE_NET_H
#include "eta.h"

bool net_open(uint32_t *max_packet);   /* needs full rights: before they are dropped */
bool net_next(uint8_t *b, size_t cap, size_t *n, rx_addr *from);   /* one waiting packet; also looks in the network chip */
void net_wait(int ms);                 /* for a packet, or this long: only while there is no DAC to wake us */
bool net_cable(void);
#endif
