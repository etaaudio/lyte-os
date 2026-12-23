/* The network chip's interrupts stay off: the starter lets them wait (napi_defer_hard_irqs), and every read here
 * empties the chip itself (busy polling). The kernel explains it in
 * Documentation/networking/napi.rst.
 * SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "net.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef RX_IF
#define RX_IF "eth0"
#endif
enum { PORT = 47111, HEADERS = 48, SO_BUSY_POLL_ = 46, SO_PREFER_BUSY_POLL_ = 69, SO_BUSY_POLL_BUDGET_ = 70 };

static int fd = -1, cable = -1;

bool net_open(uint32_t *max_packet)
{
    int on = 1, us = 50, budget = 64, room = 1 << 20;
    struct ifreq r = { .ifr_name = RX_IF };
    struct sockaddr_in6 me = { .sin6_family = AF_INET6, .sin6_port = htons(PORT), .sin6_addr = IN6ADDR_ANY_INIT };
    struct ipv6_mreq all = { .ipv6mr_multiaddr.s6_addr = { 0xff, 0x02, [15] = 1 } };
    const struct { const char *what; int level, name; const void *v; socklen_t n; } opt[] = {
        { "adapter", SOL_SOCKET, SO_BINDTODEVICE, RX_IF, sizeof RX_IF - 1 },
        { "IPv6 only", IPPROTO_IPV6, IPV6_V6ONLY, &on, sizeof on },
        { "no splitting", IPPROTO_IPV6, IPV6_DONTFRAG, &on, sizeof on },
        { "receive room", SOL_SOCKET, SO_RCVBUFFORCE, &room, sizeof room },
        { "chip reading", SOL_SOCKET, SO_BUSY_POLL_, &us, sizeof us },
        { "interrupts off", SOL_SOCKET, SO_PREFER_BUSY_POLL_, &on, sizeof on },
        { "chip reading size", SOL_SOCKET, SO_BUSY_POLL_BUDGET_, &budget, sizeof budget },
        { "HELLO's group", IPPROTO_IPV6, IPV6_JOIN_GROUP, &all, sizeof all },
    };
    const char *bad = NULL;
    if ((cable = open("/sys/class/net/" RX_IF "/carrier", O_RDONLY | O_CLOEXEC)) < 0) bad = "cable check";
    else if ((fd = socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)) < 0) bad = "socket";
    else if (ioctl(fd, SIOCGIFINDEX, &r)) bad = "adapter number";   /* if_nametoindex needs Unix sockets, which this kernel lacks */
    else all.ipv6mr_interface = (unsigned)r.ifr_ifindex;
    if (!bad && ioctl(fd, SIOCGIFMTU, &r)) bad = "packet size";
    for (size_t i = 0; !bad && i < sizeof opt / sizeof *opt; i++)
        if (setsockopt(fd, opt[i].level, opt[i].name, opt[i].v, opt[i].n)) bad = opt[i].what;
    if (!bad && bind(fd, (struct sockaddr *)&me, sizeof me)) bad = "port";
    if (bad) { printf("receiver: FAIL network open: %s: %m\n", bad); return false; }
    *max_packet = (uint32_t)r.ifr_mtu - HEADERS;
    printf("receiver: ok network open\n");
    return true;
}

bool net_next(uint8_t *b, size_t cap, size_t *n, rx_addr *from)
{
    for (;;) {
        struct sockaddr_in6 a;
        socklen_t l = sizeof a;
        ssize_t k = recvfrom(fd, b, cap, 0, (struct sockaddr *)&a, &l);
        if (k < 0) return false;
        if (!IN6_IS_ADDR_LINKLOCAL(&a.sin6_addr)) continue;
        *n = (size_t)k;
        memcpy(from->ip, &a.sin6_addr, 16);
        from->scope = a.sin6_scope_id;
        from->port = ntohs(a.sin6_port);
        return true;
    }
}

void rx_send(const rx_addr *to, const uint8_t *b, size_t n)
{
    struct sockaddr_in6 a = { .sin6_family = AF_INET6, .sin6_port = htons(to->port), .sin6_scope_id = to->scope };
    memcpy(&a.sin6_addr, to->ip, 16);
    if (sendto(fd, b, n, 0, (struct sockaddr *)&a, sizeof a) < 0) return;   /* like a packet lost on the wire: the sender asks again */
}

void net_wait(int ms)
{
    struct pollfd p = { fd, POLLIN, 0 };
    poll(&p, 1, ms);
}

bool net_cable(void)
{
    char c = '0';
    return pread(cable, &c, 1, 0) == 1 && c == '1';
}
