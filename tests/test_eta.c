/* rx/eta.c as a PC and a DAC see it, in pretend time. SPDX-License-Identifier: MIT */
#include "../rx/eta.c"
#include <stdio.h>
#include <stdlib.h>
#undef NDEBUG
#include <assert.h>

static uint8_t got[64][1500];   /* what it sent */
static size_t got_n[64];
static rx_addr got_to[64];
static int ng, outputs;
static bool output_ok = true, takeover;
void rx_send(const rx_addr *to, const uint8_t *b, size_t n)
{
    if (ng == 64) ng = 0;
    assert(n <= 1452 && eta_validate(b, n, 0) == (int)n);
    memcpy(got[ng], b, n); got_n[ng] = n; got_to[ng++] = *to;
}
bool rx_output(eta_format f, uint32_t rate) { (void)f; (void)rate; outputs++; return output_ok; }

static const rx_addr pc = { { 0xfe, 0x80, [15] = 1 }, 2, 5000 }, other = { { 0xfe, 0x80, [15] = 2 }, 2, 5000 };
static uint8_t m[ETA_MAX_PACKET];
static const uint8_t *last(uint8_t type, uint8_t tag)   /* the newest message sent, if it is of this type: one of its fields */
{
    static eta_tlv_index t;
    if (!ng || got[ng - 1][3] != type) return NULL;
    assert(!eta_tlv_index_build(got[ng - 1], got_n[ng - 1], &t));
    return t.v[tag];
}
#define PUT(tag, p, n) eta_ctrl_add_tlv(m, sizeof m, (tag), (p), (n))
static void post(const rx_addr *a, uint64_t now) { rx_packet(m, (size_t)eta_ctrl_finish(m), a, now); }
static void hello(const rx_addr *a, uint8_t who, uint8_t computer, uint64_t now)
{
    uint8_t v = 1, id[16] = { who }, host[16] = { computer };
    eta_ctrl_begin(m, sizeof m, ETA_T_HELLO, 7);
    PUT(ETA_TAG_VERSIONS, &v, 1); PUT(ETA_TAG_DEVICE_ID, id, 16); PUT(ETA_TAG_HOST_ID, host, 16);
    PUT(0x77, "new", 3);   /* an unknown field */
    post(a, now);
}
static void open_as(const rx_addr *a, uint16_t gen, uint8_t f, uint32_t rate, uint8_t ppc, uint16_t cycle, uint64_t now)
{
    uint8_t g[2], ra[4], mp[2], cy[2];
    eta_put16(g, gen); eta_put32(ra, rate); eta_put16(mp, 1452); eta_put16(cy, cycle);
    eta_ctrl_begin(m, sizeof m, ETA_T_OPEN, 7);
    PUT(ETA_TAG_GENERATION, g, 2); PUT(ETA_TAG_FORMAT, &f, 1); PUT(ETA_TAG_RATE, ra, 4); PUT(ETA_TAG_MAX_PACKET, mp, 2);
    PUT(ETA_TAG_PACKETS_PER_CYCLE, &ppc, 1); PUT(ETA_TAG_CYCLE_US, cy, 2);
    if (takeover) PUT(ETA_TAG_TAKEOVER, NULL, 0);
    post(a, now);
}
static void close_as(uint16_t gen, uint64_t now)
{
    uint8_t g[2];
    eta_put16(g, gen);
    eta_ctrl_begin(m, sizeof m, ETA_T_CLOSE, 7);
    PUT(ETA_TAG_GENERATION, g, 2);
    post(&pc, now);
}
/* Frame p of the pretend music is p + 1, so silence (0) stands out. 16 bit stereo: one 32-bit word. */
static void sound(const rx_addr *a, uint16_t gen, uint64_t pos, uint16_t n, uint64_t now)
{
    eta_audio_hdr h = { gen, n, 0, 0, pos };
    eta_audio_hdr_write(m, &h);
    for (uint32_t i = 0; i < n; i++) eta_put32(m + 24 + 4 * i, (uint32_t)(pos + i + 1));
    rx_packet(m, 24u + 4u * n, a, now);
}
static const rx_format fm[] = { { ETA_FMT_S16_LE, 48000 }, { ETA_FMT_S32_LE, 44100 } };
static uint16_t code(void) { const uint8_t *v = last(ETA_T_ERROR, ETA_TAG_ERROR_CODE); return v ? eta_get16(v) : 0; }
static void fresh(unsigned buffer)
{
    static const uint8_t id[16] = { 9 };
    rx_init("Desk", buffer, id, 1, 1452);
    rx_dac("Eitr", fm, 2);
    ng = 0;
}

/* The PC sends 1 ms of sound a ms, stops for `pause` ms at `at`, then catches up. The Pi wakes every 10 ms, plus when
 * the queue is nearly out. lose: 1 in this many packets never arrives. Returns gaps; checks every frame played. */
static struct { uint32_t gaps, late; double level; unsigned wakes; uint64_t heard, silent; } res;
static void play(unsigned buffer, int at, int pause, int lose, int phase_us)
{
    fresh(buffer);
    hello(&pc, 1, 1, 0);
    open_as(&pc, 5, ETA_FMT_S16_LE, 48000, 1, 1000, 0);
    assert(last(ETA_T_OPEN_OK, ETA_TAG_GENERATION));
    memset(&res, 0, sizeof res);
    double t = 0, end_ms = 600, queued_to = (double)quiet_ns() / 1e6, levels = 0;   /* ms; queued_to: when the DAC would run out */
    double usb = phase_us / 1000.0;
    uint64_t sent = 0, next = 0;
    int nl = 0, k = 0;
    double pc_t = 3.3;
    bool begun = false;
    srand(3);
    while (t < end_ms) {
        double wake = queued_to - 3.0;
        if (usb < wake) { wake = usb; usb += 10; }
        t = wake > t ? wake : t;
        t += .15;   /* it always wakes a little late */
        res.wakes++;
        uint64_t now = (uint64_t)(t * 1e6);
        for (; pc_t <= t - .2; pc_t += 1) {
            if (pc_t >= at && pc_t < at + pause) continue;
            uint64_t due = (uint64_t)(pc_t - 3.3 + 1.0001) * 48;   /* all it owes, in packets of up to 4 ms */
            while (sent < due) {
                uint16_t n = due - sent > 192 ? 192 : (uint16_t)(due - sent);
                if (!lose || k++ % lose != lose - 1) sound(&pc, 5, sent, n, now);
                sent += n;
            }
        }
        uint8_t o[48 * 4];
        for (int i = 0; i < 32; i++) {
            memset(o, 0, sizeof o);
            if (queued_to - t > 31 || !rx_take(o, 48, (int64_t)((queued_to - t) * 1e6))) break;
            for (int j = 0; j < 48; j++) {
                uint32_t v = eta_get32(o + 4 * j);
                if (v) { assert(v == next + 1); begun = true; res.heard++; }   /* in its place, once, unchanged */
                else if (begun) res.silent++;
                if (begun) next++;
            }
            if (begun && queued_to < t) assert(!"ran dry");
            queued_to += 1;
        }
        assert(queued_to > t);
        int was = ng;
        rx_tick(now, (int64_t)((queued_to - t) * 1e6), 0);
        if (ng != was && t > buffer + 30 && (t < at || !pause)) {
            const uint8_t *p = last(ETA_T_STATUS, ETA_TAG_PLAYED_POS);
            assert(p && *last(ETA_T_STATUS, ETA_TAG_OUTPUT_RUNNING) == 1);
            levels += ((double)sent - (double)eta_get64(p)) / 48;
            nl++;
        }
    }
    res.gaps = r.c[C_GAPS]; res.late = r.c[C_LATE]; res.level = nl ? levels / nl : 0;
}

/* Fast mode: the PC sends every `cycle` us, each packet up to `late` us late (never out of order); the Pi looks every 20 us and adds
 * pieces of 0.125 ms. After `at` ms the PC says nothing for `pause` ms, then goes on where the time is. */
static void fast(unsigned buffer_us, uint16_t cycle, unsigned late, int at, int pause)
{
    fresh(20);
    rx_fast(buffer_us);
    hello(&pc, 1, 1, 0);
    const uint8_t *v = last(ETA_T_CAPS, ETA_TAG_BUFFER_US);
    assert(v && eta_get32(v) == buffer_us && eta_get32(v + 4) == 500 && eta_get16(last(ETA_T_CAPS, ETA_TAG_BUFFER_MS)) == (buffer_us < 10000 ? 10 : buffer_us / 1000));
    open_as(&pc, 5, ETA_FMT_S16_LE, 48000, 1, cycle, 0);
    assert(last(ETA_T_OPEN_OK, ETA_TAG_GENERATION));
    memset(&res, 0, sizeof res);
    double to = 2000, due = 3000, arrives = due, levels = 0;   /* us; to: when the DAC would run out */
    uint64_t sent = 0, next = 0, pos = 0;
    int nl = 0;
    bool begun = false;
    uint16_t n = (uint16_t)(cycle * 48 / 1000);
    srand(5);
    for (double t = 0; t < 1.5e6; t += 20) {
        for (; arrives <= t; due += cycle, pos += n) {
            if (!(due >= at * 1e3 && due < (at + pause) * 1e3)) { sound(&pc, 5, pos, n, (uint64_t)(t * 1e3)); sent = pos + n; }
            arrives = due + cycle + (late ? rand() % late : 0);
        }
        uint8_t o[6 * 4];
        for (int i = 0; i < 100; i++) {
            memset(o, 0, sizeof o);
            if (!rx_take(o, 6, (int64_t)((to > t ? to - t : 0) * 1e3))) break;
            for (int j = 0; j < 6; j++) {
                uint32_t x = eta_get32(o + 4 * j);
                if (x) { assert(x == next + 1); begun = true; res.heard++; } else if (begun) res.silent++;
                if (begun) next++;
            }
            if (to < t) { assert(!begun || pause); to = t; }
            to += 125;
        }
        int was = ng;
        rx_tick((uint64_t)(t * 1e3), (int64_t)((to > t ? to - t : 0) * 1e3), 0);
        if (ng != was && t > 2e5) { levels += ((double)sent - (double)eta_get64(last(ETA_T_STATUS, ETA_TAG_PLAYED_POS))) / 48; nl++; }
    }
    res.gaps = r.c[C_GAPS]; res.late = r.c[C_LATE]; res.level = levels / nl;
}

#define BLOCK(us, now) do { uint8_t v_[4]; eta_put32(v_, us); eta_ctrl_begin(m, sizeof m, ETA_T_SET, 7); PUT(ETA_TAG_BLOCK_US, v_, 4); post(&pc, now); } while (0)
/* USB blocks of `us`: 0.5 ms sends, looked at every 0.1 ms, the PC silent for `pause` ms once; the gaps heard */
static unsigned blocks(unsigned buffer, unsigned us, int pause)
{
    static uint8_t o[480 * 4];
    fresh(buffer); rx_fast(buffer * 1000); rx_blocks(125); rx_most_block(10000);
    hello(&pc, 1, 1, 0);
    BLOCK(us, 1); assert(rx_block() == us);
    open_as(&pc, 5, ETA_FMT_S16_LE, 48000, 1, 500, 0);
    uint32_t n = us * 48 / 1000, most = us >= 2000 ? 32000 / us : 16000 / us;
    uint64_t dry = 0, sent = 0;   /* dry: when the DAC runs out, ns */
    for (uint64_t now = MS; now < 2000 * MS; now += MS / 10) {
        uint64_t t = now / (MS / 10);
        if (t % 5 == 0 && !(t >= 10000 && t < 10000 + (uint64_t)pause * 10))
            for (; sent < (t - 5) / 5 * 24; sent += 24) sound(&pc, 5, sent, 24, now);
        for (;;) {
            uint64_t left = dry > now ? dry - now : 0;
            if (left > (uint64_t)(most - 1) * us * 1000 || !rx_take(o, n, (int64_t)left)) break;
            dry = (left ? dry : now) + (uint64_t)us * 1000;
        }
        rx_tick(now, dry > now ? (int64_t)(dry - now) : 0, 0);
    }
    return r.c[C_GAPS];
}

int main(void)
{
    /* pairing */
    fresh(20);
    rx_tick(1, 0, 0);
    assert(!ng);   /* silent until a sender calls */
    open_as(&pc, 1, ETA_FMT_S16_LE, 48000, 1, 500, 0);
    assert(!ng);
    hello(&pc, 1, 1, 0);
    assert(*last(ETA_T_CAPS, ETA_TAG_STATE) == ETA_ST_IDLE && !memcmp(last(ETA_T_CAPS, ETA_TAG_NAME), "Desk", 4) && eta_get16(last(ETA_T_CAPS, ETA_TAG_BUFFER_MS)) == 20);
    open_as(&other, 1, ETA_FMT_S16_LE, 48000, 1, 500, 0);
    assert(code() == ETA_ERR_NOT_PAIRED && !memcmp(&got_to[ng - 1], &other, sizeof other));
    int k = ng;
    open_as(&other, 1, ETA_FMT_S16_LE, 48000, 1, 500, 500 * MS);
    assert(ng == k);   /* one error a second */
    rx_cable_out();
    rx_tick(1000 * MS, 0, 0);
    assert(ng == k);

    /* two senders on one computer (only the port differs) and one on another: all stay, the newest music wins */
    rx_addr pc2 = pc;
    pc2.port = 6000;
    fresh(20);
    hello(&pc, 1, 1, 0); hello(&pc2, 2, 1, 0); hello(&other, 3, 2, 0);
    assert(r.np == 3 && ng == 3);
    rx_tick(MS, 0, 0);
    assert(ng == 6);   /* STATUS to each */
    open_as(&pc, 1, ETA_FMT_S16_LE, 48000, 1, 500, 0);
    open_as(&pc2, 9, ETA_FMT_S16_LE, 48000, 1, 500, 0);
    assert(code() == ETA_ERR_BUSY && got_to[ng - 1].port == 6000 && r.gen == 1);
    sound(&pc2, 1, 0, 48, 0);
    assert(!r.hi);
    hello(&pc2, 2, 1, 0);
    close_as(9, 0);
    assert(r.open);   /* neither disturbs the one playing */
    takeover = true;
    open_as(&pc2, 9, ETA_FMT_S32_LE, 48000, 1, 500, 2000 * MS);
    assert(code() == ETA_ERR_UNSUPPORTED_FORMAT && r.gen == 1);   /* nor does one that could not play */
    k = ng;
    open_as(&pc2, 9, ETA_FMT_S16_LE, 48000, 1, 500, 2000 * MS);
    takeover = false;
    assert(ng == k + 2 && got[k][3] == ETA_T_ERROR && got_to[k].port == 5000 && got[k + 1][3] == ETA_T_OPEN_OK && got_to[k + 1].port == 6000);
    sound(&pc, 1, 0, 48, 2000 * MS);
    assert(!r.hi && r.gen == 9);
    sound(&pc2, 9, 0, 48, 2000 * MS);
    assert(r.hi == 48);
    for (uint8_t who = 10; who < 30; who++) {   /* more than fit: the one playing always stays */
        rx_addr a = other;
        a.port = who;
        hello(&a, who, who, 3000 * MS + who);
        assert(r.np <= 8 && r.open && r.p[r.owner].at.port == 6000);
    }
    rx_cable_out();
    assert(!r.np && !r.open);
    fresh(20);
    hello(&pc, 1, 1, 0);
    assert(last(ETA_T_CAPS, ETA_TAG_NAME));

    /* opening */
    open_as(&pc, 1, ETA_FMT_S32_LE, 48000, 1, 500, 0);
    assert(code() == ETA_ERR_UNSUPPORTED_FORMAT);
    open_as(&pc, 1, ETA_FMT_S16_LE, 48000, 2, 500, 2000 * MS);
    assert(code() == ETA_ERR_BAD_PACKET_SIZE);
    outputs = 0;
    open_as(&pc, 1, ETA_FMT_S16_LE, 48000, 1, 500, 3000 * MS);
    open_as(&pc, 1, ETA_FMT_S16_LE, 48000, 1, 500, 3000 * MS);
    assert(last(ETA_T_OPEN_OK, ETA_TAG_GENERATION) && outputs == 1 && r.open);
    sound(&pc, 1, 0, 48, 3000 * MS);
    sound(&other, 1, 48, 48, 3000 * MS);   /* a stranger */
    sound(&pc, 9, 48, 48, 3000 * MS);      /* another stream */
    assert(r.hi == 48 && r.c[C_WRONG] == 1);
    sound(&pc, 1, 48000, 48, 3000 * MS);
    sound(&pc, 1, UINT64_MAX - 10, 48, 3000 * MS);
    assert(r.hi == 48 && r.c[C_FAR] == 2);
    close_as(2, 3000 * MS);
    assert(r.open);
    hello(&other, 1, 1, 3000 * MS);   /* the PC changed its network port */
    assert(!r.open && last(ETA_T_CAPS, ETA_TAG_NAME) && same(&r.p[0].at, &other));
    hello(&pc, 1, 1, 3000 * MS);
    open_as(&pc, 3, ETA_FMT_S16_LE, 48000, 1, 500, 4000 * MS);
    rx_tick(5900 * MS, 0, 0);
    assert(r.open);
    rx_tick(6010 * MS, 0, 0);
    assert(!r.open && *last(ETA_T_STATUS, ETA_TAG_STATE) == ETA_ST_IDLE);
    open_as(&pc, 4, ETA_FMT_S16_LE, 48000, 1, 500, 7000 * MS);
    rx_dac("", NULL, 0);
    assert(!r.open && *last(ETA_T_CAPS, ETA_TAG_STATE) == ETA_ST_NO_DAC);
    open_as(&pc, 5, ETA_FMT_S16_LE, 48000, 1, 500, 9000 * MS);
    assert(code() == ETA_ERR_NO_DAC);
    rx_dac("Eitr", fm, 2);
    output_ok = false;
    open_as(&pc, 6, ETA_FMT_S16_LE, 48000, 1, 500, 9000 * MS);
    output_ok = true;
    assert(!r.open && *last(ETA_T_CAPS, ETA_TAG_STATE) == ETA_ST_NO_DAC);

    /* fast mode */
    static const struct { unsigned us; uint16_t cycle; unsigned late; } sizes[] = { { 500, 125, 50 }, { 750, 125, 300 }, { 750, 250, 100 }, { 1000, 250, 400 }, { 3000, 500, 2000 }, { 20000, 500, 5000 } };
    for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        fast(sizes[i].us, sizes[i].cycle, sizes[i].late, 0, 0);
        printf("fast mode, %g ms: %u gaps, level %.2f ms\n", sizes[i].us / 1e3, res.gaps, res.level);
        assert(!res.gaps && !res.silent && res.heard > 60000 && res.level < sizes[i].us / 1e3 + .05 && res.level > (sizes[i].us - sizes[i].cycle - sizes[i].late) / 1e3 - .05);
        fast(sizes[i].us, sizes[i].cycle, 0, 500, 200);   /* a pause of the PC: silence, then in its place again */
        assert(res.gaps == 1 && res.silent > 8000 && res.silent < 9700 && res.heard > 50000);
    }
    fast(1000, 250, 900, 0, 0);   /* a little later than the buffer: gaps, but most is heard and nothing is wrong */
    printf("fast mode, up to 0.9 ms late: %u gaps, %u late, %llu heard, %llu silent\n", res.gaps, res.late, (unsigned long long)res.heard, (unsigned long long)res.silent);
    assert(res.gaps && res.heard > 30000);
    /* the DAC ran dry for 5 ms while the PC went on: the delay comes back to the buffer, and what follows is in its place */
    fresh(20); rx_fast(1000); hello(&pc, 1, 1, 0);
    open_as(&pc, 5, ETA_FMT_S16_LE, 48000, 1, 250, 0);
    uint8_t q[24]; uint64_t p5 = 0; int64_t left = 0; uint32_t v5 = 0;
    for (int step = 0; step < 4000; step++) {   /* 0.125 ms each */
        if (step % 2 == 0) { sound(&pc, 5, p5, 12, 0); p5 += 12; }
        if (step >= 2000 && step < 2040) { left = 0; continue; }
        left = left > 125000 ? left - 125000 : 0;
        while (memset(q, 0, 24), rx_take(q, 6, left)) { left += 125000; for (int j = 0; j < 6; j++) { uint32_t x = eta_get32(q + 4 * j); assert(!x || x > v5); if (x) v5 = x; } }
        rx_tick(0, left, step >= 2040);
        int64_t level = left * 48 / 1000000 + (int64_t)(r.hi - r.base);
        if (step > 100 && (step < 2000 || step > 2100)) assert(level >= 30 && level <= 48 + 12);
    }
    assert(r.c[C_GAPS] == 1 && !r.trim);
    /* 30 ms of sound come at once, late, and then on time again: the stream goes on. The PC stands still for 30 ms and goes on where it
     * was, so all of it is late from then on: the stream ends within 60 ms, and the PC starts a new one */
    for (int f = 0; f < 2; f++) {
        fresh(20); if (f) rx_fast(5000);
        hello(&pc, 1, 1, 0);
        open_as(&pc, 5, ETA_FMT_S16_LE, 48000, 1, 500, 0);
        p5 = 0; left = 0;
        int ended = 0;
        for (int step = 0; step < 16000 && !ended; step++) {   /* 0.125 ms each */
            uint64_t now = (uint64_t)step * 125000 + 1;
            bool held = step >= 4000 && step < 4240, still = step >= 12000 && step < 12240;
            if (step % 4 == 0 && !still && !held) for (int again = step == 4240 ? 61 : 1; again--; p5 += 24) sound(&pc, 5, p5, 24, now);
            left = left > 125000 ? left - 125000 : 0;
            for (int k = 0; k < 400 && left < 31000000 && rx_take(q, 6, left); k++) left += 125000;
            rx_tick(now, left, 0);
            if (!r.open) ended = step;
        }
        printf("%s, the PC 30 ms behind for good: a new stream %.1f ms after it went on\n", f ? "fast mode" : "smooth mode", (ended - 12240) / 8.);
        assert(ended >= 12240 && ended < 12240 + 60 * 8 && *last(ETA_T_STATUS, ETA_TAG_STATE) != ETA_ST_NO_DAC);
    }
    open_as(&pc, 6, ETA_FMT_S16_LE, 48000, 1, 125, 9000 * MS);
    { uint8_t us[4]; eta_put32(us, 750); eta_ctrl_begin(m, sizeof m, ETA_T_SET, 7); PUT(ETA_TAG_BUFFER_US, us, 4); post(&pc, 9000 * MS); }
    assert(r.buffer_us == 750 && !r.open && eta_get32(last(ETA_T_CAPS, ETA_TAG_BUFFER_US)) == 750);
    { uint8_t us[4]; eta_put32(us, 350); eta_ctrl_begin(m, sizeof m, ETA_T_SET, 7); PUT(ETA_TAG_BUFFER_US, us, 4); post(&pc, 12000 * MS); }
    assert(r.buffer_us == 750 && code() == ETA_ERR_BAD_SETTING);
    fresh(20);   /* and none of it in normal mode */
    hello(&pc, 1, 1, 0);
    assert(!last(ETA_T_CAPS, ETA_TAG_BUFFER_US));
    open_as(&pc, 1, ETA_FMT_S16_LE, 48000, 1, 125, 0);
    assert(code() == ETA_ERR_BAD_PACKET_SIZE);

    /* USB blocks: only where the program can change them; automatic, asked for, refused, and automatic again */
#define SAYS(used, asked) assert(rx_block() == used && eta_get32(last(ETA_T_CAPS, ETA_TAG_BLOCK_US)) == used && eta_get32(last(ETA_T_CAPS, ETA_TAG_BLOCK_US) + 4) == asked)
    fresh(20);
    hello(&pc, 1, 1, 0);
    assert(!last(ETA_T_CAPS, ETA_TAG_BLOCK_US));
    ng = 0; BLOCK(500, 1); assert(!ng && !r.block_us);
    rx_blocks(125);
    hello(&pc, 1, 1, 0);
    SAYS(2000, 0);
    open_as(&pc, 1, ETA_FMT_S16_LE, 48000, 1, 500, 0);
    BLOCK(2000, 1); SAYS(2000, 2000); assert(r.open);    /* the same size: the music plays on */
    BLOCK(125, 2); SAYS(125, 125); assert(!r.open);
    BLOCK(375, 2000 * MS); assert(code() == ETA_ERR_BAD_SETTING && rx_block() == 125);
    BLOCK(2000, 4000 * MS); SAYS(2000, 2000);
    rx_fast(20000);
    { uint8_t us[4]; eta_put32(us, 3000); eta_ctrl_begin(m, sizeof m, ETA_T_SET, 7); PUT(ETA_TAG_BUFFER_US, us, 4); post(&pc, 5000 * MS); }
    SAYS(125, 0);   /* 2 ms no longer fits */
    BLOCK(2000, 7000 * MS); assert(code() == ETA_ERR_BAD_SETTING);
    BLOCK(1000, 8000 * MS); SAYS(1000, 1000);
    BLOCK(0, 9000 * MS); SAYS(125, 0);
    fresh(20); rx_fast(20000); rx_blocks(125);
    assert(rx_block() == 2000);   /* by the buffer, unless the program has its own usual one */
    rx_usual_block(125); assert(rx_block() == 125);
    BLOCK(1000, 1); hello(&pc, 1, 1, 0); BLOCK(1000, 2000 * MS); SAYS(1000, 1000);
    BLOCK(5000, 4000 * MS); assert(code() == ETA_ERR_BAD_SETTING && !last(ETA_T_CAPS, ETA_TAG_BLOCK_MAX_US));   /* 5 ms: only where the program takes it */
    rx_most_block(5000); hello(&pc, 1, 1, 0); assert(eta_get32(last(ETA_T_CAPS, ETA_TAG_BLOCK_MAX_US)) == 5000);
    BLOCK(5000, 6000 * MS); SAYS(5000, 5000);
    rx_most_block(10000); BLOCK(10000, 7000 * MS); SAYS(10000, 10000);
    rx_most_block(0); BLOCK(1000, 8000 * MS); SAYS(1000, 1000);
    rx_blocks(1000);   /* a DAC of USB 1: a packet every ms */
    BLOCK(500, 11000 * MS); assert(code() == ETA_ERR_BAD_SETTING && rx_block() == 1000);

    for (unsigned k = 0; k < 5; k++) {
        static const unsigned c[][2] = { { 20, 2000 }, { 20, 5000 }, { 20, 10000 }, { 10, 5000 }, { 50, 10000 } };
        assert(!blocks(c[k][0], c[k][1], 0));
        int most = 0;
        while (most < 60 && !blocks(c[k][0], c[k][1], most + 1)) most++;
        printf("%u ms buffer, USB blocks of %u ms: no gaps, the PC may pause for %d ms\n", c[k][0], c[k][1] / 1000, most);
        assert(most >= (int)(c[k][0] - c[k][1] / 1000) - 3);
    }

    /* the Pi's figures: beside the DAC's name, sent once each, and no trouble for music that is playing */
    fresh(20);
    hello(&pc, 1, 1, 0);
    assert(!last(ETA_T_CAPS, ETA_TAG_OUTPUTS));
    rx_dac("Eitr", fm, 2);
    open_as(&pc, 7, ETA_FMT_S16_LE, 48000, 1, 500, 0);
    int sent = ng;
    rx_numbers("interrupts/s:118");
    assert(ng == sent + 1 && r.open && *last(ETA_T_CAPS, ETA_TAG_STATE) == ETA_ST_STREAMING);
    assert(!memcmp(last(ETA_T_CAPS, ETA_TAG_OUTPUTS), "\3\20interrupts/s:118\4Eitr", 23));
    rx_numbers("interrupts/s:118");
    assert(ng == sent + 1);
    rx_numbers("a:1 usb:100,timer:9");   /* a second line */
    assert(!memcmp(last(ETA_T_CAPS, ETA_TAG_OUTPUTS), "\3\3a:1\4Eitr\0\17usb:100,timer:9\26interrupts/s by source", 50));
    char far[140];
    memset(far, 'x', 139); far[139] = 0; far[69] = ' ';
    rx_dac(far, fm, 2);
    rx_numbers(far);   /* too long: cut to what ETA takes */
    assert(last(ETA_T_CAPS, ETA_TAG_OUTPUTS)[1] == 64 && last(ETA_T_CAPS, ETA_TAG_OUTPUTS)[66] == 40);
    rx_dac("Eitr", fm, 2);

    /* closing: all that arrived is played, then silence, and no gap */
    fresh(20);
    hello(&pc, 1, 1, 0);
    open_as(&pc, 5, ETA_FMT_S16_LE, 48000, 1, 500, 0);
    sound(&pc, 5, 0, 100, 0);
    close_as(5, 0);
    uint8_t o[192];
    uint32_t heard = 0;
    for (int i = 0; i < 40; i++) {
        memset(o, 0, sizeof o);
        if (!rx_take(o, 48, i < 30 ? 4 * (int64_t)MS : 14 * (int64_t)MS)) continue;
        for (int j = 0; j < 48; j++) if (eta_get32(o + 4 * j)) assert(eta_get32(o + 4 * j) == ++heard);
    }
    assert(heard == 100 && !r.on && !r.c[C_GAPS]);

    /* playing */
    for (int phase = 100; phase < 10000; phase += 1300) {
        play(20, 0, 0, 0, phase);
        assert(!res.gaps && !res.silent && res.level > 19 && res.level < 21.5 && res.wakes < 65);
        play(20, 200, 15, 0, phase);
        assert(!res.gaps && !res.silent && !res.late);
        play(20, 200, 25, 0, phase);
        assert(res.gaps == 1 && res.silent < 48 * 18);
        play(20, 0, 0, 50, phase);
        assert(res.gaps >= 10 && res.gaps <= 12 && res.silent == res.gaps * 48);   /* only what was lost is silent */
        play(100, 200, 90, 0, phase);
        assert(!res.gaps && res.level < 105);
        play(500, 0, 0, 0, phase);
        assert(!res.gaps);
    }
    int longest = 0;
    for (int p = 1; p < 30; p++) {
        bool fine = true;
        for (int at = 200; at < 210; at++) for (int phase = 100; phase < 10000; phase += 700) { play(20, at, p, 0, phase); fine &= !res.gaps; }
        if (!fine) break;
        longest = p;
    }
    printf("20 ms buffer: the PC may pause for %d ms without a gap\n", longest);
    for (unsigned ms = 10; ms <= 20; ms += 5) {   /* smaller ones: no gap when the PC is on time, but more wake-ups and less to spare */
        double level = 0; unsigned wakes = 0; int spare = 0;
        for (int phase = 100; phase < 10000; phase += 700) {
            play(ms, 0, 0, 0, phase);
            assert(!res.gaps && !res.silent && res.level > ms - 1.5 && res.level < ms + 2);
            level = res.level > level ? res.level : level;
            wakes = res.wakes > wakes ? res.wakes : wakes;
        }
        for (bool fine = true; fine; spare += fine)
            for (int at = 200; at < 210; at++) for (int phase = 100; phase < 10000; phase += 700) { play(ms, at, spare + 1, 0, phase); fine &= !res.gaps; }
        printf("%u ms buffer: level up to %.1f ms, up to %.0f wake-ups a second, the PC may pause for %d ms\n", ms, level, wakes / .6, spare);
    }

    /* the buffer changed from eta-tui */
    fresh(20);
    hello(&pc, 1, 1, 0);
    open_as(&pc, 8, ETA_FMT_S16_LE, 48000, 1, 500, 0);
    for (int i = 0; i < 4; i++) {
        static const uint16_t ask[] = { 9, 501, 20, 10 };
        uint8_t ms[2];
        eta_put16(ms, ask[i]);
        eta_ctrl_begin(m, sizeof m, ETA_T_SET, 7);
        PUT(ETA_TAG_BUFFER_MS, ms, 2);
        post(&pc, (uint64_t)(i + 1) * 2000 * MS);
        if (i < 2) assert(code() == ETA_ERR_BAD_SETTING && r.buffer_us == 20000 && r.open);
        else assert(eta_get16(last(ETA_T_CAPS, ETA_TAG_BUFFER_MS)) == ask[i] && r.buffer_us == ask[i] * 1000u && r.open == (i == 2));
    }
    assert(longest >= 15);

    /* damaged packets of every kind, in every state */
    srand(1);
    for (int i = 0; i < 400000; i++) {
        uint64_t now = (uint64_t)i * MS / 4;
        switch (rand() % 8) {
        case 0: hello(&pc, 1, 1, now); break;
        case 1: open_as(&pc, (uint16_t)(rand() % 4), ETA_FMT_S16_LE, 48000, 1, 500, now); break;
        case 2: close_as((uint16_t)(rand() % 4), now); break;
        case 3: rx_dac("Eitr", fm, 2); break;
        default: sound(&pc, r.gen, r.base + (uint64_t)(rand() % 2000) - (r.base > 500 ? 500 : 0), (uint16_t)(rand() % 300), now);
        }
        size_t n = (size_t)(rand() % 700);   /* the last message again, with bytes changed and cut short */
        for (int j = rand() % 5; j--;) m[rand() % 60] = (uint8_t)rand();
        m[0] = 0x57; m[1] = 0x46; m[2] = 1;
        uint8_t *c = malloc(n ? n : 1);
        memcpy(c, m, n);
        rx_packet(c, n, &pc, now);
        free(c);
        r.bpf = r.bpf ? r.bpf : 4;
        uint8_t *big = calloc(48, 8);
        rx_take(big, 48, (int64_t)(rand() % 20) * (int64_t)MS);
        free(big);
        rx_tick(now, 0, 0);
    }
    puts("ok ETA rules");
}
