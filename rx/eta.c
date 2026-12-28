/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "eta.h"
#ifndef RX_LABEL
#define RX_LABEL "interrupts/s by source"
#endif
#include "../eta-protocol/common/eta_ahead.h"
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
    rx_format no[RX_FORMATS], refused;   /* what the DAC refuses although it lists it; what it refused last */
    unsigned nno, times;    /* how many; how often in a row */
    uint64_t gone;          /* since when there is no DAC */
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

/* A song sent ahead (SPEC 10.4): `song` says what is stored, `mem` holds it by position, in a ring of `cap` frames. */
#define KEEP_FREE (100ull << 20)   /* for the system */
static eta_ahead song;
static struct {
    uint8_t *mem;           /* NULL: this program can't */
    uint64_t size, used;    /* bytes: of addresses; written so far, from the start */
    uint64_t (*room)(void);
    void (*back)(uint8_t *at, size_t n);
    bool on, playing, tight;   /* this stream is one; its sound goes to the DAC, else it waits for more; memory is short */
    uint64_t cap;
    uint16_t epoch;         /* its sender's */
    uint64_t now, waits;    /* the time; since when it waits */
    uint64_t sound, quiet;  /* frames queued since the last silence, and that silence: what the DAC plays now follows from them */
    bool ending, dop;       /* the end is being played; it is DSD inside PCM */
    uint32_t fade;          /* frames of the end still to come */
    uint64_t over;          /* when the DAC has played the end; 0: not known yet */
    bool told;              /* it ended at song.base: STATUS says so until the next one */
    uint16_t gen;
    uint8_t next[256];      /* an OPEN that waits for the end */
    size_t next_n;
    rx_addr next_from;
} sg;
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

void rx_songs(uint8_t *mem, uint64_t size, uint64_t (*room)(void), void (*back)(uint8_t *at, size_t n))
{
    sg.mem = mem; sg.size = size; sg.room = room; sg.back = back;
}

static uint64_t songs_room(void)   /* bytes: what is free and what we hold, less what the system keeps */
{
    uint64_t n = sg.mem ? sg.room() + sg.used : 0;
    n = n > KEEP_FREE ? n - KEEP_FREE : 0;
    return n < sg.size ? n : sg.size;
}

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
    if (sg.mem) { uint8_t b[8]; eta_put64(b, songs_room()); ADD(ETA_TAG_AHEAD_BYTES, b, 8); }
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

/* What the DAC plays now. While music plays, its queue ends with `sound` frames of it, after `quiet` silent ones; while it waits, with the silence. */
static uint64_t song_at(int64_t left_ns)
{
    uint64_t left = left_ns > 0 ? (uint64_t)in_frames(left_ns) : 0, at = song.base;
    if (sg.playing) {
        if (left <= sg.sound) return at - left;
        left -= sg.sound;
        at -= sg.sound;
    }
    left = left > sg.quiet ? left - sg.quiet : 0;
    return at > left ? at - left : 0;
}

static void send_status(int64_t left_ns)
{
    int64_t left = r.started ? in_frames(left_ns) : 0, played = sg.on ? (int64_t)song_at(left_ns) : (int64_t)r.base - r.lead - left;
    uint8_t st = state(), run = r.open && r.started && played >= 0, b[24];
    begin(ETA_T_STATUS);
    ADD(ETA_TAG_STATE, &st, 1);
    ADD(ETA_TAG_OUTPUT_RUNNING, &run, 1);
    if (r.open) {
        add16(ETA_TAG_GENERATION, r.gen);
        eta_put64(b, played > 0 ? (uint64_t)played : 0);
        ADD(ETA_TAG_PLAYED_POS, b, 8);
        add32(ETA_TAG_OUTPUT_DELAY, (uint32_t)left);
        add32(ETA_TAG_RING_LEVEL, (uint32_t)(sg.on ? song.hi - song.base : r.hi - r.base));
        for (int i = 0; i < 6; i++) eta_put32(b + 4 * i, r.c[i]);
        ADD(ETA_TAG_COUNTERS, b, 24);
        if (r.started && r.sync.have) {
            eta_put32(b, (uint32_t)eta_sync_lag_ns(&r.sync, 0));
            eta_put32(b + 4, r.sync.slips);
            ADD(ETA_TAG_SYNC_LAG, b, 8);
        }
        if (sg.on) { eta_put64(b, eta_ahead_arrived_to(&song)); ADD(ETA_TAG_ARRIVED_TO, b, 8); }
    } else if (sg.told) {   /* where to go on */
        add16(ETA_TAG_GENERATION, sg.gen);
        eta_put64(b, song.base);
        ADD(ETA_TAG_PLAYED_POS, b, 8);
    }
    for (int i = 0; i < r.np; i++) done(&r.p[i].at);
    if (!sg.on || !r.open || !song.n) return;
    begin(ETA_T_NACK);
    add16(ETA_TAG_GENERATION, r.gen);
    if (!eta_ahead_nack(&song, out, sizeof out)) done(&r.p[r.owner].at);
}

/* ---- the stream ---- */
static void stop(void)   /* at once */
{
    if (sg.on) { sg.told = true; sg.gen = r.gen; }
    r.open = r.on = r.started = sg.on = sg.ending = false;
    sg.next_n = 0;
}

static bool song_dop(void);
static int64_t last_ns(void), quiet_ns(void);

static void end_stream(void)
{
    if (!sg.on) { stop(); return; }
    r.open = false;
    if (sg.ending) return;   /* a song's end is played first: take_song(), then songs_tick() */
    sg.ending = true;
    sg.fade = sg.playing ? r.rate / 200 : 0;
    sg.dop = sg.fade && song_dop();
    sg.over = sg.fade ? 0 : sg.now;
}

static bool among(const rx_format *f, unsigned n, uint8_t format, uint32_t rate)
{
    for (unsigned i = 0; i < n; i++) if (f[i].format == format && f[i].rate == rate) return true;
    return false;
}

void rx_dac(const char *name, const rx_format *f, unsigned n)
{
    if (!n && r.nf) r.gone = sg.now;
    if (n && sg.now - r.gone > 2000 * MS) r.nno = r.times = 0;   /* unplugged, not only started again: it may take everything now */
    r.nf = 0;
    for (unsigned i = 0; i < n && r.nf < RX_FORMATS; i++) if (!among(r.no, r.nno, f[i].format, f[i].rate)) r.f[r.nf++] = f[i];
    if (!n) stop();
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
    if (sg.on) return;   /* what is stored plays on, and its sender may come back */
    end_stream();
    r.np = 0;
}

/* DSD inside PCM: its top bytes alternate, and a slip of one frame would break that. */
static bool dop_at(const uint8_t *in, uint64_t cap, uint64_t base)
{
    if (r.bpf < 6 || base < 2) return false;
    for (uint32_t ch = 1; ch <= 2; ch++) {
        uint8_t x = in[(base - 2) % cap * r.bpf + r.bpf / 2 * ch - 1], y = in[(base - 1) % cap * r.bpf + r.bpf / 2 * ch - 1];
        if (!((x == 0x05 && y == 0xfa) || (x == 0xfa && y == 0x05))) return false;
    }
    return true;
}
static bool dop(void) { return dop_at(ring, r.cap, r.base); }
static bool song_dop(void) { return dop_at(sg.mem, sg.cap, song.base); }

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

/* ---- a song sent ahead ---- */
static void copy_song(uint8_t *to, const uint8_t *from, uint64_t pos, uint64_t n)   /* one of them NULL: that side is the store */
{
    while (n) {
        uint64_t i = pos % sg.cap, k = sg.cap - i < n ? sg.cap - i : n;
        if (to) { memcpy(to, sg.mem + i * r.bpf, k * r.bpf); to += k * r.bpf; }
        else {
            memcpy(sg.mem + i * r.bpf, from, k * r.bpf);
            from += k * r.bpf;
            if ((i + k) * r.bpf > sg.used) sg.used = (i + k) * r.bpf;
        }
        pos += k;
        n -= k;
    }
}

static void store(const uint8_t *s, uint64_t pos, uint64_t end)
{
    if (end < pos || end > song.base + sg.cap) { r.c[C_FAR]++; return; }
    if (end <= song.base) { r.c[C_LATE]++; return; }
    /* memory is short: nothing new far ahead. Near, always: else it could never go on */
    if (sg.tight && pos > song.base + 10 * (uint64_t)r.rate && (pos >= sg.cap || end * r.bpf > sg.used) && sg.used < sg.cap * r.bpf) return;
    if (eta_ahead_add(&song, pos, end) <= 0) return;
    if (pos < song.base) { s += (song.base - pos) * r.bpf; pos = song.base; }
    copy_song(NULL, s, pos, end - pos);
}

static void fade_out(uint8_t *o, uint32_t n)   /* the next n frames of the end, silence behind it */
{
    uint32_t w = r.bpf / 2, all = r.rate / 200;
    for (; n && sg.fade; n--, sg.fade--, o += r.bpf) {
        if (sg.dop) {   /* scaled, it would be noise */
            uint8_t was = sg.mem[(song.base - 1) % sg.cap * r.bpf + w - 1], mark = (all - sg.fade) % 2 ? was : was ^ 0xff;
            memset(o, 0, r.bpf);
            for (uint32_t ch = 0; ch < 2; ch++) { o[ch * w + w - 1] = mark; o[ch * w + w - 2] = o[ch * w + w - 3] = 0x69; }
            continue;
        }
        if (eta_ahead_arrived_to(&song) <= song.base) { sg.fade = 0; return; }
        copy_song(o, NULL, song.base, 1);
        for (uint32_t ch = 0; ch < 2; ch++) {
            uint8_t *x = o + ch * w;
            int32_t v = 0;
            for (uint32_t i = 0; i < w; i++) v = (int32_t)((uint32_t)v | (uint32_t)x[i] << (8 * (4 - w + i)));
            v = (int32_t)((int64_t)v * sg.fade / all);
            for (uint32_t i = 0; i < w; i++) x[i] = (uint8_t)((uint32_t)v >> (8 * (4 - w + i)));
        }
        eta_ahead_pass(&song, song.base + 1);
        sg.sound++;
    }
}

static bool take_song(uint8_t *o, uint32_t n, int64_t left_ns)
{
    if (sg.ending) {
        if (sg.over) return left_ns < quiet_ns();
        fade_out(o, n);
        if (!sg.fade) sg.over = sg.now + (uint64_t)(left_ns > 0 ? left_ns : 0) + (uint64_t)n * 1000000000 / r.rate;
        return true;
    }
    uint64_t run = eta_ahead_arrived_to(&song) - song.base;
    if (!sg.playing) {
        if (!run || (run < r.rate / 2 && sg.now - r.last_audio < 500 * MS)) {
            if (left_ns >= quiet_ns()) return false;
            sg.quiet += n;
            return true;
        }
        sg.playing = r.started = true;
        sg.sound = 0;
        if (song.base) r.c[C_GAPS]++;   /* it had to wait */
    }
    if (run < n) {   /* wait for the rest as long as the queue lasts */
        if (left_ns <= last_ns()) r.goal = last_ns() + (r.fast ? 125000 : 4 * (int64_t)MS);
        if (left_ns >= r.goal) { r.goal = 0; return false; }
    }
    while (n) {
        run = eta_ahead_arrived_to(&song) - song.base;
        uint64_t hole = !run && song.n ? song.hole[0].to - song.base : 0, k = run ? run : hole;
        if (!run && (!hole || hole > r.rate / 10)) {   /* nothing, or too much is missing: stand still here */
            sg.playing = false;
            sg.waits = sg.now;
            sg.quiet = n;
            break;
        }
        if (k > n) k = n;
        if (run) copy_song(o, NULL, song.base, k);
        else if (!r.in_gap) r.c[C_GAPS]++;
        r.in_gap = !run;
        eta_ahead_pass(&song, song.base + k);
        sg.sound += k;
        o += k * r.bpf;
        n -= (uint32_t)k;
    }
    return true;
}

static void songs_tick(uint64_t now)
{
    sg.now = now;
    if (sg.on && sg.ending && sg.over && now >= sg.over) {
        size_t n = sg.next_n;
        stop();
        if (n) rx_packet(sg.next, n, &sg.next_from, now);
    } else if (sg.on && !sg.ending && !sg.playing && now - sg.waits > 2000 * MS && eta_ahead_arrived_to(&song) == song.base) {
        if (song.n) { eta_ahead_pass(&song, song.hole[0].to); sg.waits = now; }   /* nobody fills it: play what is behind it */
        else if (now - r.last_audio > 2000 * MS) end_stream();
    }
    if (!sg.on && sg.used) {   /* a little at a time: the DAC is waiting */
        uint64_t k = sg.used % (4 << 20) ? sg.used % (4 << 20) : 4 << 20;   /* `at` stays on a page's edge */
        sg.used -= k;
        sg.back(sg.mem + sg.used, k);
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
    if (sg.on) { store(s, pos, end); return; }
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
    if (sg.on) return take_song(o, n, left_ns);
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

static bool on_open(peer *p, const eta_tlv_index *t, uint16_t epoch, uint64_t now)   /* false: once more when the song before has ended */
{
    const uint8_t *g = field(t, ETA_TAG_GENERATION, 2), *f = field(t, ETA_TAG_FORMAT, 1), *ra = field(t, ETA_TAG_RATE, 4),
                  *mp = field(t, ETA_TAG_MAX_PACKET, 2), *pc = field(t, ETA_TAG_PACKETS_PER_CYCLE, 1), *cy = field(t, ETA_TAG_CYCLE_US, 2), *ah = field(t, ETA_TAG_AHEAD_FRAMES, 4);
    if (!g || !f || !ra || !mp || !pc || !cy) return true;
    uint16_t gen = eta_get16(g);
    int me = (int)(p - r.p);
    if (!r.open || r.owner != me || gen != r.gen) {   /* else a repeat: only answer again */
        if (!r.nf) { send_error(p, ETA_ERR_NO_DAC, "no DAC", now); return true; }
        eta_format fmt = (eta_format)*f;
        uint32_t rate = eta_get32(ra), max = eta_get16(mp), bpf = eta_bytes_per_frame(fmt);
        bool listed = false;
        for (unsigned i = 0; i < r.nf; i++) listed |= r.f[i].format == *f && r.f[i].rate == rate;
        if (!listed || !bpf || rate > RX_MAX_RATE) { send_error(p, ETA_ERR_UNSUPPORTED_FORMAT, "format or rate not listed", now); return true; }
        if (max > r.max_packet || max <= ETA_AUDIO_HDR + bpf || !eta_cycle_ok(eta_get16(cy)) || (!r.fast && eta_get16(cy) == ETA_CYCLE_MIN_US) ||
            *pc != eta_packets_per_cycle(rate, (uint16_t)bpf, (uint16_t)(max - ETA_AUDIO_HDR), eta_get16(cy))) {
            send_error(p, ETA_ERR_BAD_PACKET_SIZE, "packet size, packets per cycle or cycle", now);
            return true;
        }
        peer *first = r.open ? &r.p[r.owner] : sg.next_n ? peer_at(&sg.next_from) : NULL;   /* who plays, or whose next song waits for the end of the last */
        if (first && first != p) {   /* the newest music wins; a sender that only tries again doesn't */
            if (!t->v[ETA_TAG_TAKEOVER]) { send_error(p, ETA_ERR_BUSY, "playing from another sender", now); return true; }
            send_error(first, ETA_ERR_TAKEN_OVER, "another sender started playing", now);
        }
        end_stream();
        if (sg.on) return false;
        sg.told = false;
        if (!rx_output(fmt, rate)) {
            r.times = among(&r.refused, 1, *f, rate) ? r.times + 1 : 1;
            r.refused = (rx_format){ *f, rate };
            if (r.times == 3 && r.nno < RX_FORMATS) r.no[r.nno++] = r.refused;   /* CAPS lists it no more, so the sender takes another */
            rx_dac("DAC lost while changing format", NULL, 0);
            return true;
        }
        r.times = 0;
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
        uint64_t cap = ah ? songs_room() / bpf & ~1ull : 0;   /* even, for DSD inside PCM */
        if (ah && cap > eta_get32(ah)) cap = eta_get32(ah) & ~1u;
        if (cap >= 2 * (uint64_t)rate) {
            sg.on = true;
            sg.playing = sg.tight = false;
            sg.cap = cap;
            sg.epoch = epoch;
            sg.waits = now;
            sg.quiet = sg.sound = sg.over = 0;
            eta_ahead_reset(&song);
        }
        r.open = r.on = true;
    }
    begin(ETA_T_OPEN_OK);
    add16(ETA_TAG_GENERATION, gen);
    if (sg.on) add32(ETA_TAG_AHEAD_FRAMES, (uint32_t)sg.cap);
    done(&p->at);
    return true;
}

static void on_hello(const uint8_t *b, size_t n, const eta_tlv_index *t, const rx_addr *from, uint16_t epoch, uint64_t now)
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
    if (mine && (!same(from, &p->at) || (sg.on && epoch != sg.epoch) || (id && p->has_id && memcmp(id, p->id, ETA_DEVID_LEN)))) end_stream();   /* it moved or started again */
    p->at = *from;
    p->heard = now;
    if ((p->has_id = id)) memcpy(p->id, id, ETA_DEVID_LEN);
    send_caps(p);
}

void rx_packet(const uint8_t *b, size_t n, const rx_addr *from, uint64_t now)
{
    sg.now = now;
    eta_ctrl_hdr h;
    eta_tlv_index t;
    peer *p = peer_at(from);
    bool mine = p && r.open && p == &r.p[r.owner];
    if (n >= 4 && b[3] == ETA_T_AUDIO) {
        if (mine) on_audio(b, n, now);
        return;
    }
    if (eta_ctrl_hdr_read(b, n, &h) || eta_tlv_index_build(b, n, &t) < 0) return;
    if (h.type == ETA_T_HELLO) { on_hello(b, n, &t, from, h.epoch, now); return; }
    if (sg.on && mine && h.epoch != sg.epoch) end_stream();   /* its program started again and doesn't know this stream */
    if (!p) {
        r.stranger.at = *from;
        if (r.np && (h.type == ETA_T_PROBE || h.type == ETA_T_OPEN)) send_error(&r.stranger, ETA_ERR_NOT_PAIRED, "say HELLO first", now);
        return;
    }
    p->at.port = from->port;
    p->heard = now;
    const uint8_t *v;
    if (h.type == ETA_T_OPEN) {
        if (!on_open(p, &t, h.epoch, now) && n <= sizeof sg.next) { memcpy(sg.next, b, n); sg.next_n = n; sg.next_from = *from; }
    }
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
    } else if (h.type == ETA_T_CLOSE && (v = field(&t, ETA_TAG_GENERATION, 2)) && mine && eta_get16(v) == r.gen) {
        if (sg.on) end_stream();
        else r.open = false;   /* what has arrived plays out */
    } else if (h.type == ETA_T_SET && (t.v[ETA_TAG_BUFFER_MS] || (r.fast && t.v[ETA_TAG_BUFFER_US]))) {   /* `b` in eta-tui; kept until the power goes off */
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
    songs_tick(now);
    if (r.fast && !sg.on && r.started && dry - r.dry0 != r.c[C_DRY]) { r.trim = r.rate / 5; r.sync.have = false; }
    r.dac_end = now + (uint64_t)left_ns;
    if (r.follow && now - r.sync_at > 2000 * MS) r.follow = false;   /* no leader any more: play on as one */
    r.c[C_DRY] = dry - r.dry0;
    if (r.open && !sg.on && now - r.last_audio > 2000 * MS) end_stream();
    if (r.np && now + 5 * MS >= r.next_status) {   /* at the wake-up nearest to every 100 ms */
        if (sg.on) sg.tight = sg.room() < KEEP_FREE;
        send_status(left_ns);
        r.next_status += 100 * MS;
        if (r.next_status < now) r.next_status = now + 100 * MS;
    }
}
