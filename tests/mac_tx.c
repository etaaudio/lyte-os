/* ETA's real Mac sender, all but its start-up as root, on the loopback interface with a raw side that hears nothing.
 * mac_tx <folder> <wait s> <16|24|32> <rate> <play s> <stay s>. For mac.sh. SPDX-License-Identifier: MIT */
#include "etad.h"
#include <assert.h>
#include <fcntl.h>
#include <mach/mach_time.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

int iface_scan(iface_info *o, int max) { (void)max; o[0] = (iface_info){ "lo0", "loopback", false, true, 1500 }; return 1; }

int bpf_set_peer(bpf_if *t, const uint8_t mac[6]) { (void)t; (void)mac; return 0; }

int main(int argc, char **argv)
{
    assert(argc == 7);
    static bpf_if t = { .name = "lo0", .label = "loopback", .mtu = 1500, .rcap = 4096, .ufd = -1 };
    int p[2], one = 1;
    assert(!socketpair(AF_UNIX, SOCK_DGRAM, 0, p) && !fcntl(p[0], F_SETFL, O_NONBLOCK));
    t.fd = p[0];
    t.rbuf = malloc(t.rcap);
    udp_open(&t);
    assert(t.ufd >= 0 && !setsockopt(t.ufd, IPPROTO_IPV6, IPV6_MULTICAST_LOOP, &one, sizeof one));
    W.shm_size = sizeof(eta_shm);
    W.shm = mmap(NULL, W.shm_size, PROT_READ | PROT_WRITE, MAP_ANON | MAP_SHARED, -1, 0);
    assert(W.shm != MAP_FAILED);
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    W.shm->magic = ETA_SHM_MAGIC;
    W.shm->layout_version = ETA_SHM_LAYOUT_VERSION;
    W.shm->ring_bytes = ETA_SHM_RING_BYTES;
    W.shm->timebase = (eta_timebase){ tb.numer, tb.denom };
    etad_cfg cfg = { argv[1], "auto" };
    control_start(&cfg, &t, 1);
    sender_start();
    sleep((unsigned)atoi(argv[2]));
    static play_req q;
    int bits = atoi(argv[3]);
    q.phys = bits == 16 ? ETA_SHM_PHYS_S16 : bits == 24 ? ETA_SHM_PHYS_S24_3 : ETA_SHM_PHYS_S32;
    q.rate = (uint32_t)atoi(argv[4]);
    q.seed = 7;
    q.seconds = atof(argv[5]);
    const char *err = NULL;
    if (play_start(&q, &err)) { fprintf(stderr, "play: %s\n", err); return 1; }
    sleep((unsigned)atoi(argv[6]));
    char *j = control_status_json();
    printf("%s", j);
    fflush(stdout);
    free(j);
    control_stop_and_exit();
}
