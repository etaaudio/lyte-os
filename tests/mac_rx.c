/* Lyte OS's receiver rules on a Mac, over its loopback interface, with the pretend DAC. For mac.sh.
 * rx/main.c and rx/net.c need Linux; this stands in for both. SPDX-License-Identifier: MIT */
#include <time.h>
#define TIMER_ABSTIME 1
static int clock_nanosleep(clockid_t c, int how, const struct timespec *t, struct timespec *left);
#include "play_dac.c"
#include "../rx/eta.h"
#include <arpa/inet.h>
#include <assert.h>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/socket.h>

static int clock_nanosleep(clockid_t c, int how, const struct timespec *t, struct timespec *left)
{
    (void)how; (void)left;
    struct timespec now;
    clock_gettime(c, &now);
    int64_t d = (t->tv_sec - now.tv_sec) * 1000000000ll + t->tv_nsec - now.tv_nsec;
    return d > 0 ? nanosleep(&(struct timespec){ d / 1000000000, d % 1000000000 }, NULL) : 0;
}

static int s;
void rx_send(const rx_addr *to, const uint8_t *b, size_t k)
{
    struct sockaddr_in6 a = { .sin6_len = sizeof a, .sin6_family = AF_INET6, .sin6_port = to->port, .sin6_scope_id = to->scope };
    memcpy(&a.sin6_addr, to->ip, 16);
    sendto(s, b, k, 0, (struct sockaddr *)&a, sizeof a);
}
bool rx_output(eta_format f, uint32_t r)
{
    uint8_t b = f == ETA_FMT_S16_LE ? 2 : f == ETA_FMT_S24_3LE ? 3 : 4;
    return (b == bytes && r == rate) || usb_start(b, r);
}

static uint64_t songs_free(void) { return 1100ull << 20; }   /* 1 GB for songs, at most */
static void songs_back(uint8_t *at, size_t k) { madvise(at, k, MADV_FREE); }

int main(int argc, char **argv)
{
    static uint8_t b[ETA_MAX_PACKET];
    uint64_t end = now_ns() + (uint64_t)(argc > 1 ? atoi(argv[1]) : 10) * 1000000000;
    setvbuf(stdout, NULL, _IOLBF, 0);
    uint32_t lo = if_nametoindex("lo0");
    s = socket(AF_INET6, SOCK_DGRAM, 0);
    struct sockaddr_in6 a = { .sin6_len = sizeof a, .sin6_family = AF_INET6, .sin6_port = htons(47111) };
    struct ipv6_mreq g = { .ipv6mr_interface = lo };
    inet_pton(AF_INET6, "ff02::1", &g.ipv6mr_multiaddr);
    /* only this Mac itself can reach it */
    if (setsockopt(s, IPPROTO_IPV6, IPV6_BOUND_IF, &lo, sizeof lo) || bind(s, (struct sockaddr *)&a, sizeof a) ||
        setsockopt(s, IPPROTO_IPV6, IPV6_JOIN_GROUP, &g, sizeof g) || fcntl(s, F_SETFL, O_NONBLOCK)) { perror("receiver"); return 1; }
    rx_init("Lyte-OS", 20, (const uint8_t *)"lyte-os-test-id.", 1, 1452);
    void *songs = mmap(NULL, 1 << 30, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (songs != MAP_FAILED) rx_songs(songs, 1 << 30, songs_free, songs_back);
    rx_format f[12];
    usb_format u[12];
    unsigned k = usb_formats(u, 12);
    for (unsigned i = 0; i < k; i++) f[i] = (rx_format){ u[i].bytes == 2 ? ETA_FMT_S16_LE : u[i].bytes == 3 ? ETA_FMT_S24_3LE : ETA_FMT_S32_LE, u[i].rate };
    usb_start(4, 44100);
    rx_dac("Pretend DAC", f, k);
    while (now_ns() < end) {
        usb_collect();
        socklen_t l = sizeof a;
        ssize_t r;
        for (int in = 0; in < 64 && (r = recvfrom(s, b, sizeof b, 0, (struct sockaddr *)&a, &l)) > 0; in++) {
            rx_addr from = { .scope = a.sin6_scope_id, .port = a.sin6_port };
            memcpy(from.ip, &a.sin6_addr, 16);
            rx_packet(b, (size_t)r, &from, now_ns());
            l = sizeof a;
        }
        uint8_t *p;
        uint32_t q;
        while ((p = usb_piece(&q)) && rx_take(p, q, usb_left_ns()) && usb_send()) {}
        rx_tick(now_ns(), usb_left_ns(), usb_count()->dry);
        int64_t spare = usb_left_ns() - RX_LAST_NS;
        usb_wait(now_ns() + (spare < 0 ? 0 : (uint64_t)spare));
    }
    result();
    return 0;
}
