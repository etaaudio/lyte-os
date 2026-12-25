/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "eta.h"
#ifndef RX_LABEL
#define RX_LABEL "interrupts/s by source"
#endif
#include "../eta-protocol/common/eta_timeline.h"
#include "../eta-protocol/common/eta_sync.c"   /* here, so that no program which builds this file has to list it */
#include <stdio.h>
#include <string.h>

#define MS 1000000ull
enum { RING_MS = 600, LOST_MS = 50, PEERS = 8, C_GAPS = 0, C_LATE, C_FAR, C_DRY, C_WRONG = 5 };

typedef struct {   /* a paired sender */
    rx_addr at;
    bool has_id, erred;
    uint8_t id[ETA_DEVID_LEN];
    uint64_t heard, last_error;
} peer;

static struct {
    char name[33], dac[64], numbers[65], from[65];
    unsigned buffer_us, nf;
    unsigned block_most, block_least, block_us, block_usual;   /* USB blocks: the smallest there can be, 0 = they are fixed; the one asked for, 0 = automatic; what automatic is, 0 = by the buffer */
    bool fast;
    uint8_t id[ETA_DEVID_LEN];
    uint16_t epoch;
    uint32_t max_packet;
    rx_format f[RX_FORMATS];
    peer p[PEERS];
    int np;
    peer stranger;          /* only for how often it is answered */
    uint64_t next_status;
    /* the stream */
    bool open;              /* taking sound: STREAMING */
    int owner;              /* whose, while open */
    bool on, started;       /* some of it is still to play; its place in the DAC's queue is set */
    uint16_t gen;
    eta_format fmt;
    uint32_t rate, bpf, lead;   /* lead: silent frames still to come before position 0 */
    uint64_t last_audio;
    uint32_t c[6];
    unsigned dry0;
    bool dry_set, in_gap;
    uint32_t trim;          /* fast mode, after running dry: for so many frames, skip what is too much */
    uint32_t hush;          /* silent frames in this gap so far */
    uint64_t behind;        /* since when every packet has come too late; 0: they don't */
    int64_t goal;           /* filling a gap: up to this much queued */
    /* received sound by position: base is the next to queue, hi just past the newest */
    uint64_t base, hi;
    uint32_t cap;
    /* a group (SPEC 10.3), fast mode only: the sleeping one doesn't know when a packet came */
    eta_sync sync;
    uint64_t dac_end;       /* when the DAC's queue runs out */
    uint64_t skip;          /* frames to leave out, as they come */
    uint32_t cycle_us;
    bool follow;            /* hold the leader's lag */
    int32_t target;         /* that lag, ns */
    uint64_t sync_at;       /* the last SYNC */
    uint64_t far;           /* since when every lag is far from the estimate; 0: it isn't */
} r;
static uint8_t ring[(size_t)RX_MAX_RATE / 1000 * RING_MS * 8], have[RX_MAX_RATE / 1000 * RING_MS], out[1500];

static bool same_ip(const rx_addr *a, const rx_addr *b) { return !memcmp(a->ip, b->ip, 16) && a->scope == b->scope; }
static bool same(const rx_addr *a, const rx_addr *b) { return same_ip(a, b) && a->port == b->port; }

/* Whose message this is, or NULL. Two senders on one computer differ only in port; a computer's only sender may change its. */
static peer *peer_at(const rx_addr *from)
{
    peer *one = NULL;
    int n = 0;
    for (int i = 0; i < r.np; i++) {
        if (same(from, &r.p[i].at)) return &r.p[i];
        if (same_ip(from, &r.p[i].at)) { one = &r.p[i]; n++; }
    }
    return n == 1 ? one : NULL;
}
static int64_t in_frames(int64_t ns) { return ns * r.rate / 1000000000; }

void rx_init(const char *name, unsigned buffer_ms, const uint8_t id[ETA_DEVID_LEN], uint16_t epoch, uint32_t max_packet)
{
    memset(&r, 0, sizeof r);
    strncpy(r.name, name, sizeof r.name - 1);
    r.buffer_us = buffer_ms * 1000;
    memcpy(r.id, id, ETA_DEVID_LEN);
    r.epoch = epoch;
    r.max_packet = max_packet < ETA_MAX_PACKET ? max_packet : ETA_MAX_PACKET;
}

void rx_fast(unsigned buffer_us) { r.fast = true; r.buffer_us = buffer_us; }

void rx_blocks(unsigned least_us) { r.block_least = least_us; }
void rx_usual_block(unsigned us) { r.block_usual = us; }
void rx_most_block(unsigned us) { r.block_most = us; }

unsigned rx_block(void)
{
    unsigned us = r.block_us && r.block_us * 2 <= r.buffer_us ? r.block_us : r.block_usual ? r.block_usual : r.buffer_us < RX_BUFFER_MIN * 1000 ? 125 : 2000;
    return us < r.block_least ? r.block_least : us;
}

/* ---- sending ---- */
#define ADD(tag, p, n) eta_ctrl_add_tlv(out, sizeof out, (tag), (p), (uint8_t)(n))
static void add16(uint8_t tag, uint16_t v) { uint8_t b[2]; eta_put16(b, v); ADD(tag, b, 2); }
static void add32(uint8_t tag, uint32_t v) { uint8_t b[4]; eta_put32(b, v); ADD(tag, b, 4); }
static void begin(uint8_t type) { eta_ctrl_begin(out, sizeof out, type, r.epoch); }
static void done(const rx_addr *to) { rx_send(to, out, (size_t)eta_ctrl_finish(out)); }
static uint8_t state(void) { return !r.np ? ETA_ST_UNPAIRED : !r.nf ? ETA_ST_NO_DAC : r.open ? ETA_ST_STREAMING : ETA_ST_IDLE; }

static size_t add_output(uint8_t *o, size_t n, uint8_t flags, const char *id, const char *name)
{
    size_t k = strlen(id), l = strnlen(name, 40);
    o[n++] = flags;
    o[n++] = (uint8_t)k;
    memcpy(o + n, id, k); n += k;
    o[n++] = (uint8_t)l;
    memcpy(o + n, name, l);
    return n + l;
}

static void send_caps(const peer *to)
{
    uint8_t v = ETA_VERSION, st = state(), fm[RX_FORMATS * 5];
    for (unsigned i = 0; i < r.nf; i++) { fm[5 * i] = r.f[i].format; eta_put32(fm + 5 * i + 1, r.f[i].rate); }
    begin(ETA_T_CAPS);
    ADD(ETA_TAG_VERSIONS, &v, 1);
    ADD(ETA_TAG_NAME, r.name, strlen(r.name));
    ADD(ETA_TAG_FORMATS, fm, r.nf * 5);
    add16(ETA_TAG_MAX_PACKET, (uint16_t)r.max_packet);
    ADD(ETA_TAG_STATE, &st, 1);
    if (r.dac[0]) ADD(ETA_TAG_DAC_NAME, r.dac, strlen(r.dac));
    ADD(ETA_TAG_DEVICE_ID, r.id, ETA_DEVID_LEN);
    add16(ETA_TAG_BUFFER_MS, (uint16_t)(r.buffer_us < RX_BUFFER_MIN * 1000 ? RX_BUFFER_MIN : r.buffer_us / 1000));
    if (r.fast) {
        uint8_t us[8];
        eta_put32(us, r.buffer_us);
        eta_put32(us + 4, RX_FAST_MIN);
        ADD(ETA_TAG_BUFFER_US, us, 8);
    }
    if (r.block_least) {
        uint8_t us[8];
        eta_put32(us, rx_block());
        eta_put32(us + 4, r.block_us);
        ADD(ETA_TAG_BLOCK_US, us, 8);
        if (r.block_most) add32(ETA_TAG_BLOCK_MAX_US, r.block_most);
    }
    if (r.numbers[0]) {   /* ETA's list of DACs: ours alone, with the Pi's figures where its address would be */
        uint8_t o[256];
        size_t n = add_output(o, 0, r.nf ? 3 : 0, r.numbers, r.dac);   /* 3: in use, and the leader */
        if (r.from[0]) n = add_output(o, n, 0, r.from, RX_LABEL);
        ADD(ETA_TAG_OUTPUTS, o, n);
    }
    done(&to->at);
}

static void send_error(peer *p, uint16_t code, const char *text, uint64_t now)   /* at most one a second to each */
{
    if (p->erred && now - p->last_error < 1000 * MS && code != ETA_ERR_TAKEN_OVER) return;
    p->erred = true;
    p->last_error = now;
    uint8_t v = ETA_VERSION;
    begin(ETA_T_ERROR);
    add16(ETA_TAG_ERROR_CODE, code);
    if (code == ETA_ERR_UNSUPPORTED_VERSION) ADD(ETA_TAG_VERSIONS, &v, 1);
    ADD(ETA_TAG_ERROR_TEXT, text, strlen(text));
    done(&p->at);
}

static void send_status(int64_t left_ns)
{
    int64_t left = r.started ? in_frames(left_ns) : 0, played = (int64_t)r.base - r.lead - left;
    uint8_t st = state(), run = r.open && r.started && played >= 0, b[24];
    begin(ETA_T_STATUS);
    ADD(ETA_TAG_STATE, &st, 1);
    ADD(ETA_TAG_OUTPUT_RUNNING, &run, 1);
    if (r.open) {
        add16(ETA_TAG_GENERATION, r.gen);
        eta_put64(b, played > 0 ? (uint64_t)played : 0);
        ADD(ETA_TAG_PLAYED_POS, b, 8);
        add32(ETA_TAG_OUTPUT_DELAY, (uint32_t)left);
        add32(ETA_TAG_RING_LEVEL, (uint32_t)(r.hi - r.base));
        for (int i = 0; i < 6; i++) eta_put32(b + 4 * i, r.c[i]);
        ADD(ETA_TAG_COUNTERS, b, 24);
        if (r.started && r.sync.have) {
            eta_put32(b, (uint32_t)eta_sync_lag_ns(&r.sync, 0));
            eta_put32(b + 4, r.sync.slips);
            ADD(ETA_TAG_SYNC_LAG, b, 8);
        }
    }
    for (int i = 0; i < r.np; i++) done(&r.p[i].at);
}

/* ---- the stream ---- */
static void end_stream(void) { r.open = r.on = r.started = false; }

void rx_dac(const char *name, const rx_format *f, unsigned n)
{
    r.nf = n < RX_FORMATS ? n : RX_FORMATS;
    if (n) memcpy(r.f, f, r.nf * sizeof *f);
    else end_stream();
    strncpy(r.dac, name, sizeof r.dac - 1);
    for (int i = 0; i < r.np; i++) send_caps(&r.p[i]);
}

void rx_numbers(const char *text)
{
    char a[65], b[65];
    size_t n = strcspn(text, " ");
    snprintf(a, sizeof a, "%.*s", (int)n, text);
    snprintf(b, sizeof b, "%s", text[n] ? text + n + 1 : "");
    if (!strcmp(a, r.numbers) && !strcmp(b, r.from)) return;
    memcpy(r.numbers, a, sizeof a);
    memcpy(r.from, b, sizeof b);
    for (int i = 0; i < r.np; i++) send_caps(&r.p[i]);
}

void rx_cable_out(void)
{
    end_stream();
    r.np = 0;
}

/* DSD inside PCM: its top bytes alternate, and a slip of one frame would break that. */
static bool dop(void)
{
    if (r.bpf < 6 || r.base < 2) return false;
    for (uint32_t ch = 1; ch <= 2; ch++) {
        uint8_t a = ring[(r.base - 2) % r.cap * r.bpf + r.bpf / 2 * ch - 1], b = ring[(r.base - 1) % r.cap * r.bpf + r.bpf / 2 * ch - 1];
        if (!((a == 0x05 && b == 0xfa) || (a == 0xfa && b == 0x05))) return false;
    }
    return true;
}

/* A cycle's first packet: how long after it came will the DAC play it? A follower keeps that equal to the leader's, a frame at a time;
 * far off, with one jump. What the DAC has already isn't touched: all of this is about what comes behind it. */
static void on_cycle(uint64_t pos, uint64_t now)
{
    if (!r.fast || !r.started || r.skip || r.dac_end <= now) return;
    double played = (double)r.base - r.lead - (double)(r.dac_end - now) * r.rate / 1e9, by = (double)pos - played - r.sync.lag;
    if (r.sync.have && by * by * 4e6 > (double)r.rate * r.rate) {   /* over 0.5 ms from the estimate: a late packet says nothing about the DAC, unless it stays so */
        if (!r.far) r.far = now;
        if (now - r.far < 200 * MS) return;
        r.sync.have = false;
    }
    r.far = 0;
    eta_sync_sample(&r.sync, pos, played, now);
    if (!r.follow) return;
    r.sync.step = dop() ? 2 : 1;
    double off = r.sync.lag - (double)r.target * r.rate / 1e9;   /* over 0: we play late */
    switch (eta_sync_slip(&r.sync, r.target, 0)) {
    case ETA_SLIP_REALIGN:   /* an even number, for DSD inside PCM */
        if (off > 0) r.skip = (uint64_t)off & ~1ull; else r.lead += (uint32_t)-off & ~1u;
        break;
    case ETA_SLIP_DROP: r.skip = r.sync.step; break;
    case ETA_SLIP_REPEAT:
        if (r.in_gap || r.lead || r.base < r.sync.step) { r.lead += r.sync.step; break; }   /* silence: more of it */
        for (uint32_t k = 0; k < r.sync.step; k++) have[--r.base % r.cap] = 1;   /* still there: the ring is far longer than this */
    }
}

static void on_audio(const uint8_t *b, size_t n, uint64_t now)
{
    eta_audio_hdr h;
    if (!r.open || eta_audio_hdr_read(b, n, &h)) return;
    if (h.generation != r.gen) { r.c[C_WRONG]++; return; }
    if (eta_validate(b, n, (uint16_t)r.bpf) < 0) return;   /* claims more than arrived */
    r.last_audio = now;
    const uint8_t *s = b + ETA_AUDIO_HDR;
    uint64_t pos = h.pos, end = pos + h.frames;
    if (!h.frames) return;
    if (end < pos || end > r.base + r.cap) { r.c[C_FAR]++; return; }
    if (end <= r.base) {
        r.c[C_LATE]++;
        if (!r.behind) r.behind = now;
        if (now - r.behind >= LOST_MS * MS) end_stream();   /* the sender stood still and is behind for good: all of it would be silent. It starts a new stream */
        return;
    }
    r.behind = 0;
    if (h.flags & ETA_F_CYCLE_START) on_cycle(pos, now);
    if (pos < r.base) { s += (r.base - pos) * r.bpf; pos = r.base; }   /* partly late: keep the rest */
    if (end > r.hi) r.hi = end;
    while (pos < end) {
        uint32_t i = (uint32_t)(pos % r.cap), k = r.cap - i < end - pos ? r.cap - i : (uint32_t)(end - pos);
        memcpy(ring + (size_t)i * r.bpf, s, (size_t)k * r.bpf);
        memset(have + i, 1, k);
        s += (size_t)k * r.bpf;
        pos += k;
    }
}

/* Less than this queued: add what there is now, missing or not. */
static int64_t last_ns(void) { return r.fast ? 250000 : RX_LAST_NS; }

/* Silence kept queued. Under 17 ms of buffer it must be less than the buffer, at the price of more wake-ups. Fast mode: with a stream
 * open, room for the first sound to arrive and still start at the buffer level. */
static int64_t quiet_ns(void)
{
    if (r.fast && !r.open) return 2 * (int64_t)MS;
    int64_t most = r.fast ? (r.buffer_us < 750 ? 375 : r.buffer_us / 2) * 1000ll : ((int64_t)r.buffer_us / 1000 - 2) * (int64_t)MS;
    return most < RX_QUIET_NS ? most : RX_QUIET_NS;
}

/* The sound between the PC and the DAC, in frames: the buffer, or what a follower needs to play with its leader. */
static int64_t level(void)
{
    return r.follow ? eta_sync_start_frames(r.rate, r.target, 0) + (int64_t)r.rate * r.cycle_us / 1000000 : (int64_t)r.rate * r.buffer_us / 1000000;
}

/* While the DAC was dry, time went on: all later sound would be that much later. Skip it, as eta-rx does, an even number for DoP. */
static void catch_up(int64_t left_ns)
{
    int64_t want = level(), ahead = (int64_t)(r.hi - r.base), over = in_frames(left_ns) + r.lead + ahead - want;
    if (over <= want / 2 || ahead < 2) return;
    r.c[C_GAPS]++;
    for (uint64_t to = r.base + ((uint64_t)(over < ahead ? over : ahead) & ~1ull); r.base < to; r.base++) have[r.base % r.cap] = 0;
}

bool rx_take(uint8_t *o, uint32_t n, int64_t left_ns)
{
    if (!r.on || !r.hi) {   /* no music, or none yet */
        return left_ns < quiet_ns();
    }
    if (!r.started) {   /* silence first, so that it starts with the buffer level between the PC and the DAC */
        int64_t lead = level() - in_frames(left_ns) - (int64_t)r.hi;
        r.lead = lead > 0 ? (uint32_t)lead : 0;
        if (r.follow && lead < 0) r.skip = (uint64_t)-lead & ~1ull;
        r.started = true;
    }
    for (; r.skip && r.base < r.hi; r.skip--, r.base++) { r.in_gap = !have[r.base % r.cap]; have[r.base % r.cap] = 0; }
    if (r.fast && left_ns <= 0 && r.base) r.trim = r.rate / 5;   /* dry right now: before the backlog goes to the DAC */
    if (r.trim) catch_up(left_ns);
    uint32_t quiet = r.lead < n ? r.lead : n, want = n - quiet, run = 0;
    bool last = !r.open && r.hi - r.base <= want;   /* closed, and this is the end of it */
    if (last) want = (uint32_t)(r.hi - r.base);
    for (uint32_t i = (uint32_t)(r.base % r.cap); run < want && have[i]; run++) if (++i == r.cap) i = 0;
    if (run < want) {   /* some is missing: wait for it as long as the queue lasts */
        /* fast mode: as little as possible while packets may only be late, or the next ones would be too late as well */
        bool over = r.in_gap && (!r.fast || r.hush > r.rate / 100);
        if (left_ns <= last_ns()) r.goal = over ? quiet_ns() : last_ns() + (r.fast ? 125000 : 4 * (int64_t)MS);
        if (left_ns >= r.goal) { r.goal = 0; return false; }
    }
    r.lead -= quiet;
    o += (size_t)quiet * r.bpf;
    while (run == want && want && !r.trim) {   /* all there: in one or two pieces */
        uint32_t i = (uint32_t)(r.base % r.cap), k = r.cap - i < want ? r.cap - i : want;
        memcpy(o, ring + (size_t)i * r.bpf, (size_t)k * r.bpf);
        memset(have + i, 0, k);
        r.base += k; o += (size_t)k * r.bpf; run = want -= k;
        r.in_gap = false; r.hush = 0;
    }
    for (uint32_t k = 0; k < want; k++, r.base++, o += r.bpf) {
        uint32_t i = (uint32_t)(r.base % r.cap);
        if (have[i]) memcpy(o, ring + (size_t)i * r.bpf, r.bpf);
        else if (!r.in_gap) r.c[C_GAPS]++;
        if (have[i] && r.trim) r.trim--;
        r.in_gap = !have[i];
        r.hush = have[i] ? 0 : r.hush + 1;
        have[i] = 0;
    }
    if (r.hi < r.base) r.hi = r.base;
    r.dac_end += (uint64_t)n * 1000000000 / r.rate;
    if (last) r.on = r.started = false;
    return true;
}

/* ---- receiving ---- */
static const uint8_t *field(const eta_tlv_index *t, uint8_t tag, uint8_t n) { return t->n[tag] == n ? t->v[tag] : NULL; }

static void on_open(peer *p, const eta_tlv_index *t, uint64_t now)
{
    const uint8_t *g = field(t, ETA_TAG_GENERATION, 2), *f = field(t, ETA_TAG_FORMAT, 1), *ra = field(t, ETA_TAG_RATE, 4),
                  *mp = field(t, ETA_TAG_MAX_PACKET, 2), *pc = field(t, ETA_TAG_PACKETS_PER_CYCLE, 1), *cy = field(t, ETA_TAG_CYCLE_US, 2);
    if (!g || !f || !ra || !mp || !pc || !cy) return;
    uint16_t gen = eta_get16(g);
    int me = (int)(p - r.p);
    if (!r.open || r.owner != me || gen != r.gen) {   /* else a repeat: only answer again */
        if (!r.nf) { send_error(p, ETA_ERR_NO_DAC, "no DAC", now); return; }
        eta_format fmt = (eta_format)*f;
        uint32_t rate = eta_get32(ra), max = eta_get16(mp), bpf = eta_bytes_per_frame(fmt);
        bool listed = false;
        for (unsigned i = 0; i < r.nf; i++) listed |= r.f[i].format == *f && r.f[i].rate == rate;
        if (!listed || !bpf || rate > RX_MAX_RATE) { send_error(p, ETA_ERR_UNSUPPORTED_FORMAT, "format or rate not listed", now); return; }
        if (max > r.max_packet || max <= ETA_AUDIO_HDR + bpf || !eta_cycle_ok(eta_get16(cy)) || (!r.fast && eta_get16(cy) == ETA_CYCLE_MIN_US) ||
            *pc != eta_packets_per_cycle(rate, (uint16_t)bpf, (uint16_t)(max - ETA_AUDIO_HDR), eta_get16(cy))) {
            send_error(p, ETA_ERR_BAD_PACKET_SIZE, "packet size, packets per cycle or cycle", now);
            return;
        }
        if (r.open && r.owner != me) {   /* the newest music wins; a sender that only tries again doesn't */
            if (!t->v[ETA_TAG_TAKEOVER]) { send_error(p, ETA_ERR_BUSY, "playing from another sender", now); return; }
            send_error(&r.p[r.owner], ETA_ERR_TAKEN_OVER, "another sender started playing", now);
        }
        end_stream();
        if (!rx_output(fmt, rate)) { rx_dac("DAC lost while changing format", NULL, 0); return; }
        r.gen = gen;
        r.owner = me;
        r.fmt = fmt;
        r.rate = rate;
        r.bpf = bpf;
        r.cap = rate / 1000 * RING_MS;
        memset(have, 0, r.cap);
        memset(r.c, 0, sizeof r.c);
        r.base = r.hi = 0;
        r.lead = 0;
        r.goal = 0;
        r.behind = 0;
        r.in_gap = r.dry_set = false;
        r.hush = r.trim = 0;
        eta_sync_reset(&r.sync, rate);
        r.skip = 0;
        r.follow = false;
        r.cycle_us = eta_get16(cy);
        r.last_audio = now;
        r.open = r.on = true;
    }
    begin(ETA_T_OPEN_OK);
    add16(ETA_TAG_GENERATION, gen);
    done(&p->at);
}

static void on_hello(const uint8_t *b, size_t n, const eta_tlv_index *t, const rx_addr *from, uint64_t now)
{
    const uint8_t *id = field(t, ETA_TAG_DEVICE_ID, ETA_DEVID_LEN);
    uint8_t v[256];
    int nv = eta_tlv_join(b, n, ETA_TAG_VERSIONS, v, sizeof v);
    if (nv <= 0) return;
    if (!memchr(v, ETA_VERSION, (size_t)nv)) {
        r.stranger.at = *from;
        send_error(&r.stranger, ETA_ERR_UNSUPPORTED_VERSION, "no common version", now);
        return;
    }
    peer *p = NULL;   /* by its ID; else by its address, unless a sender with another ID lives there */
    for (int i = 0; i < r.np && id && !p; i++) if (r.p[i].has_id && !memcmp(id, r.p[i].id, ETA_DEVID_LEN)) p = &r.p[i];
    if (!p && (p = peer_at(from)) && id && p->has_id && !same(from, &p->at)) p = NULL;
    if (!p) {
        if (!r.np) r.next_status = now;
        if (r.np < PEERS) p = &r.p[r.np++];
        else for (int i = 0; i < PEERS; i++)   /* full: the one not heard from longest makes room. If it is still there, it calls again */
            if (!(r.open && r.owner == i) && (!p || r.p[i].heard < p->heard)) p = &r.p[i];
        *p = (peer){ .at = *from };
    }
    bool mine = r.open && r.owner == (int)(p - r.p);
    if (mine && (!same(from, &p->at) || (id && p->has_id && memcmp(id, p->id, ETA_DEVID_LEN)))) end_stream();   /* it moved or started again */
    p->at = *from;
    p->heard = now;
    if ((p->has_id = id)) memcpy(p->id, id, ETA_DEVID_LEN);
    send_caps(p);
}

void rx_packet(const uint8_t *b, size_t n, const rx_addr *from, uint64_t now)
{
    eta_ctrl_hdr h;
    eta_tlv_index t;
    peer *p = peer_at(from);
    bool mine = p && r.open && p == &r.p[r.owner];
    if (n >= 4 && b[3] == ETA_T_AUDIO) {
        if (mine) on_audio(b, n, now);
        return;
    }
    if (eta_ctrl_hdr_read(b, n, &h) || eta_tlv_index_build(b, n, &t) < 0) return;
    if (h.type == ETA_T_HELLO) { on_hello(b, n, &t, from, now); return; }
    if (!p) {
        r.stranger.at = *from;
        if (r.np && (h.type == ETA_T_PROBE || h.type == ETA_T_OPEN)) send_error(&r.stranger, ETA_ERR_NOT_PAIRED, "say HELLO first", now);
        return;
    }
    p->at.port = from->port;
    p->heard = now;
    const uint8_t *v;
    if (h.type == ETA_T_OPEN) on_open(p, &t, now);
    else if (h.type == ETA_T_SYNC) {
        const uint8_t *g = field(&t, ETA_TAG_GENERATION, 2), *lag = field(&t, ETA_TAG_TARGET_LAG, 4);
        int32_t ns = lag ? (int32_t)eta_get32(lag) : -1;
        if (!r.fast || !mine || !g || eta_get16(g) != r.gen || ns <= 0 || ns > (RX_BUFFER_MAX + 50) * (int32_t)MS) return;
        r.follow = true;
        r.target = ns;
        r.sync_at = now;
    } else if (h.type == ETA_T_PROBE && (v = field(&t, ETA_TAG_PROBE_SIZE, 2))) {
        begin(ETA_T_PROBE_OK);
        ADD(ETA_TAG_PROBE_SIZE, v, 2);
        done(&p->at);
    } else if (h.type == ETA_T_CLOSE && (v = field(&t, ETA_TAG_GENERATION, 2)) && mine && eta_get16(v) == r.gen)
        r.open = false;   /* what has arrived plays out */
    else if (h.type == ETA_T_SET && (t.v[ETA_TAG_BUFFER_MS] || (r.fast && t.v[ETA_TAG_BUFFER_US]))) {   /* `b` in eta-tui; kept until the power goes off */
        unsigned us = r.fast && (v = field(&t, ETA_TAG_BUFFER_US, 4)) ? eta_get32(v) : (v = field(&t, ETA_TAG_BUFFER_MS, 2)) ? eta_get16(v) * 1000u : 0;
        if (us < (r.fast ? RX_FAST_MIN : RX_BUFFER_MIN * 1000) || us > RX_BUFFER_MAX * 1000) {
            send_error(p, ETA_ERR_BAD_SETTING, r.fast ? "buffer: 0.5 to 500 ms" : "buffer: 10 to 500 ms", now);
            return;
        }
        if (us != r.buffer_us) end_stream();   /* the sender starts it again, at the new level */
        r.buffer_us = us;
        if (r.block_us * 2 > us) r.block_us = 0;
        for (int i = 0; i < r.np; i++) send_caps(&r.p[i]);
    } else if (h.type == ETA_T_SET && r.block_least && (v = field(&t, ETA_TAG_BLOCK_US, 4))) {   /* `eta rx usb`; kept until the power goes off */
        unsigned us = eta_get32(v), was = rx_block();
        if (us && (!eta_block_ok(us) || us < r.block_least || us > (r.block_most ? r.block_most : 2000) || us * 2 > r.buffer_us)) {
            send_error(p, ETA_ERR_BAD_SETTING, "USB block: not one this receiver and DAC take, or over half the buffer", now);
            return;
        }
        r.block_us = us;
        if (rx_block() != was) end_stream();   /* the program changes the DAC's queue, and the sender starts again */
        for (int i = 0; i < r.np; i++) send_caps(&r.p[i]);
    }
}

void rx_tick(uint64_t now, int64_t left_ns, unsigned dry)
{
    if (!r.dry_set) { r.dry0 = dry; r.dry_set = true; }
    if (r.fast && r.started && dry - r.dry0 != r.c[C_DRY]) { r.trim = r.rate / 5; r.sync.have = false; }
    r.dac_end = now + (uint64_t)left_ns;
    if (r.follow && now - r.sync_at > 2000 * MS) r.follow = false;   /* no leader any more: play on as one */
    r.c[C_DRY] = dry - r.dry0;
    if (r.open && now - r.last_audio > 2000 * MS) end_stream();
    if (r.np && now + 5 * MS >= r.next_status) {   /* at the wake-up nearest to every 100 ms */
        send_status(left_ns);
        r.next_status += 100 * MS;
        if (r.next_status < now) r.next_status = now + 100 * MS;
    }
}
