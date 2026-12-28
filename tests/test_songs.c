/* Songs sent ahead (SPEC 10.4): a sender, a network that loses and turns packets around, rx/eta.c and a DAC, in pretend time.
 * Every frame the DAC gets is compared. SPDX-License-Identifier: MIT */
#include "../rx/eta.c"
#include <stdio.h>
#include <stdlib.h>
#undef NDEBUG
#include <assert.h>

enum { RATE = 48000, PER = 178, Q = 4096 };
static const rx_addr pc = { { 0xfe, 0x80, [15] = 1 }, 2, 5000 }, other = { { 0xfe, 0x80, [15] = 2 }, 2, 5000 };
static uint64_t now, free_now = 1ull << 30;
static uint64_t room(void) { return free_now; }
static uint64_t back_n;
static void back(uint8_t *at, size_t n) { memset(at, 0xee, n); back_n += n; }

/* the network, both ways: 5 ms each */
static struct pkt { uint64_t at; bool up; rx_addr a; size_t n; uint8_t b[1500]; } *net;
static int loss;
static bool down;
static uint32_t dice = 1;
static uint32_t roll(uint32_t n) { dice = dice * 1103515245 + 12345; return (dice >> 16) % n; }
static void put(bool up, const rx_addr *a, const uint8_t *b, size_t n)
{
    if (down || (loss && roll(1000) < (uint32_t)loss)) return;
    for (int i = 0; i < Q; i++) if (!net[i].n) {
        net[i] = (struct pkt){ .at = now + (5 + (loss ? roll(4) : 0)) * MS, .up = up, .a = *a, .n = n };
        memcpy(net[i].b, b, n);
        return;
    }
    assert(!"room on the network");
}
void rx_send(const rx_addr *to, const uint8_t *b, size_t n) { assert(n <= 1452); put(false, to, b, n); }
static int outputs;
bool rx_output(eta_format f, uint32_t rate) { (void)f; (void)rate; outputs++; return true; }

/* the sender */
static eta_ahead_tx tx;
static uint16_t gen, epoch = 7;
static uint8_t m[1500], st_state;
static uint64_t st_pos, granted, sent;
static bool st_gen, opened, taken, sending = true, plain;
static uint16_t other_told;   /* the last ERROR to the other sender */
static uint32_t seq;
static bool dsd;
static uint32_t word(uint64_t p, int ch)   /* the song: never silence */
{
    if (dsd) return (p & 1 ? 0xfa000000u : 0x05000000u) | ((uint32_t)(p * 7 + (uint64_t)ch) & 0x3fff) << 8;   /* never 0x6969, the silence */
    return 0x40000000u | ((uint32_t)p * 2 + (uint32_t)ch);
}
#define PUT(tag, p, n) eta_ctrl_add_tlv(m, sizeof m, (tag), (p), (n))
static void post(const rx_addr *a) { size_t n = (size_t)eta_ctrl_finish(m); put(true, a, m, n); }
static void hello(const rx_addr *a, uint8_t who)
{
    uint8_t v = 1, id[16] = { who };
    eta_ctrl_begin(m, sizeof m, ETA_T_HELLO, epoch);
    PUT(ETA_TAG_VERSIONS, &v, 1); PUT(ETA_TAG_DEVICE_ID, id, 16);
    post(a);
}
static void ask_open(const rx_addr *a, bool take)
{
    uint8_t g[2], ra[4], mp[2], cy[2], f = ETA_FMT_S32_LE, ppc = (uint8_t)eta_packets_per_cycle(RATE, 8, 1452 - 24, 4000), ah[4];
    eta_put16(g, gen); eta_put32(ra, RATE); eta_put16(mp, 1452); eta_put16(cy, 4000); eta_put32(ah, 1u << 30);
    eta_ctrl_begin(m, sizeof m, ETA_T_OPEN, epoch);
    PUT(ETA_TAG_GENERATION, g, 2); PUT(ETA_TAG_FORMAT, &f, 1); PUT(ETA_TAG_RATE, ra, 4); PUT(ETA_TAG_MAX_PACKET, mp, 2);
    PUT(ETA_TAG_PACKETS_PER_CYCLE, &ppc, 1); PUT(ETA_TAG_CYCLE_US, cy, 2);
    if (!plain) PUT(ETA_TAG_AHEAD_FRAMES, ah, 4);
    if (take) PUT(ETA_TAG_TAKEOVER, NULL, 0);
    post(a);
}
static void ask_close(void)
{
    uint8_t g[2];
    eta_put16(g, gen);
    eta_ctrl_begin(m, sizeof m, ETA_T_CLOSE, epoch);
    PUT(ETA_TAG_GENERATION, g, 2);
    post(&pc);
}
static void from_receiver(const uint8_t *b, size_t n)
{
    eta_tlv_index t;
    assert(!eta_tlv_index_build(b, n, &t));
    bool ours = t.v[ETA_TAG_GENERATION] && eta_get16(t.v[ETA_TAG_GENERATION]) == gen;
    if (b[3] == ETA_T_OPEN_OK && ours && !opened) {
        opened = true;
        granted = t.v[ETA_TAG_AHEAD_FRAMES] ? eta_get32(t.v[ETA_TAG_AHEAD_FRAMES]) : 0;
        uint64_t end = tx.end;
        eta_ahead_tx_reset(&tx, granted, 8 << 20, now);
        tx.end = end;
    }
    if (b[3] == ETA_T_ERROR && eta_get16(t.v[ETA_TAG_ERROR_CODE]) == ETA_ERR_TAKEN_OVER) taken = true;
    if (b[3] == ETA_T_STATUS) {
        st_state = *t.v[ETA_TAG_STATE];
        st_gen = ours;
        if (ours) st_pos = eta_get64(t.v[ETA_TAG_PLAYED_POS]);
        if (ours && t.v[ETA_TAG_ARRIVED_TO]) eta_ahead_tx_status(&tx, st_pos, eta_get64(t.v[ETA_TAG_ARRIVED_TO]), now);
    }
    if (b[3] == ETA_T_NACK && ours) {
        uint8_t v[1200];
        int k = eta_tlv_join(b, n, ETA_TAG_MISSING, v, sizeof v);
        assert(k > 0 && k % 12 == 0);
        eta_ahead_tx_nack(&tx, v, k, now);
    }
}
static void audio(uint64_t pos, uint32_t n)
{
    eta_audio_hdr h = { gen, (uint16_t)n, seq++, 0, pos };
    eta_audio_hdr_write(m, &h);
    for (uint32_t i = 0; i < n; i++) for (int ch = 0; ch < 2; ch++) eta_put32(m + 24 + 8 * i + 4 * ch, word(pos + i, ch));
    put(true, &pc, m, 24 + 8 * n);
    sent += n;
}

/* the DAC: 2 ms pieces, up to 32 ms of them */
static double queue;          /* frames */
static uint64_t next_frame, heard, silent, wrong, jumped, faded, noise, holes;
static unsigned dry;
static bool quiet_now = true;
static uint32_t loud;
static void listen(const uint8_t *o, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++, o += 8) {
        uint32_t l = eta_get32(o), rr = eta_get32(o + 4);
        if (dsd && (l >> 8 & 0xffff) == 0x6969) { faded++; noise += (l >> 24 != 0x05 && l >> 24 != 0xfa) || l >> 24 == loud; loud = l >> 24; continue; }
        if (!l && !rr) { silent++; if (!quiet_now) holes++; quiet_now = true; continue; }
        quiet_now = false;
        loud = l >> 24;
        if (l == word(next_frame, 0) && rr == word(next_frame, 1)) { next_frame++; heard++; continue; }
        uint64_t p = (l - 0x40000000u) / 2;
        if (!dsd && l >= 0x40000000u && l == word(p, 0) && rr == word(p, 1)) { jumped++; next_frame = p + 1; heard++; continue; }
        if (!dsd && l < 0x40000000u) { faded++; next_frame++; continue; }
        wrong++;
    }
}

static uint64_t rate_x = 4;
static void step(void)   /* 1 ms */
{
    now += MS;
    for (int i = 0; i < Q; i++) if (net[i].n && net[i].at <= now) {
        struct pkt *p = &net[i];
        size_t n = p->n;
        if (p->up) rx_packet(p->b, n, &p->a, now);
        else if (same(&p->a, &pc)) from_receiver(p->b, n);
        else if (p->b[3] == ETA_T_ERROR) {
            eta_tlv_index t;
            assert(!eta_tlv_index_build(p->b, n, &t));
            other_told = eta_get16(t.v[ETA_TAG_ERROR_CODE]);
        }
        p->n = 0;   /* not before: the answer must not take its place */
    }
    double before = queue;
    queue -= RATE / 1000.;
    if (queue < 0) { if (before > 0) dry++; queue = 0; }
    static uint8_t piece[96 * 8];
    while (queue < RATE * .03) {
        memset(piece, 0, sizeof piece);
        if (!rx_take(piece, 96, (int64_t)(queue * 1e9 / RATE))) break;
        listen(piece, 96);
        queue += 96;
    }
    rx_tick(now, (int64_t)(queue * 1e9 / RATE), dry);
    if (opened && sending) {
        uint64_t pos;
        static double due;
        due += (double)rate_x * RATE / 1000;
        while (due >= PER) {
            uint32_t n = eta_ahead_tx_next(&tx, PER, now, &pos);
            if (!n) { due = 0; break; }
            audio(pos, n);
            due -= n;
        }
    }
    if (now % (1000 * MS) == 0) hello(&pc, 1);
}
static void run(double s) { for (uint64_t end = now + (uint64_t)(s * 1e9); now < end;) step(); }
static void hear_from(uint64_t p) { next_frame = p; heard = silent = wrong = jumped = faded = noise = holes = 0; quiet_now = true; }
static void play(double seconds)
{
    gen++;
    opened = false;
    tx.end = (uint64_t)(seconds * RATE);
    sent = 0;
    hear_from(0);
    for (int i = 0; i < 40 && !opened; i++) { ask_open(&pc, false); run(.05); }
    assert(opened);
}
static uint32_t count(int c) { return r.c[c]; }
static void begin_test(int per_thousand)
{
    static const uint8_t id[16] = { 9 };
    static const rx_format f[] = { { ETA_FMT_S32_LE, RATE } };
    static uint8_t *mem;
    if (!mem) mem = calloc(1, 256 << 20);
    if (!net) net = calloc(Q, sizeof *net);
    memset(net, 0, Q * sizeof *net);
    memset(&sg, 0, sizeof sg);
    memset(&tx, 0, sizeof tx);
    rx_init("Desk", 20, id, 1, 1452);
    rx_fast(20000);
    rx_songs(mem, 256 << 20, room, back);
    rx_dac("Eitr", f, 1);
    free_now = 1ull << 30;
    loss = per_thousand; down = taken = dsd = plain = false; sending = true;
    queue = 0; epoch = 7;
    hello(&pc, 1); hello(&pc, 1); hello(&pc, 1);
    run(.3);
}

static void next_song(void)   /* 5 s long, asked for while the end of the last still plays */
{
    play(10);
    run(3);
    ask_close(); run(.001);
    gen++; opened = false; tx.end = 5 * RATE;
    ask_open(&pc, false); run(.005);
    assert(sg.on && sg.ending && !opened);
}

int main(void)
{
    /* one song, whole */
    begin_test(0);
    play(30);
    run(.05);
    assert(!heard);   /* half a second is stored first */
    run(8.95);
    assert(eta_ahead_arrived_to(&song) == 30 * RATE && tx.arrived == 30 * RATE);   /* all there, at four times its speed */
    uint64_t once = sent;
    run(24);
    assert(heard == 30 * RATE && !wrong && !jumped && holes <= 1 && !count(C_GAPS) && once == 30 * RATE && sent == once);
    assert(st_pos == 30 * RATE && st_state == ETA_ST_IDLE && st_gen);   /* over by itself, and says where */
    run(.5);
    assert(!sg.used && back_n);   /* the memory is free again */
    puts("ok a whole song, bit for bit, then the memory back");

    /* lost and turned around: 5 in 100, both ways */
    begin_test(50);
    play(30);
    run(33);
    assert(heard == 30 * RATE && !wrong && !jumped && !count(C_GAPS));
    printf("ok 5 of 100 lost: every frame heard, %.0f %% sent twice\n", 100. * (double)(sent - 30 * RATE) / (30 * RATE));

    /* the network gone for 10 s in the middle of sending; then for good, once all has arrived */
    begin_test(0);
    play(60);
    run(5); down = true; run(10); down = false; run(12);
    assert(tx.arrived == 60 * RATE);
    down = true; run(35);
    assert(heard == 60 * RATE && !wrong && !jumped && !count(C_GAPS));
    down = false;
    puts("ok 10 s without a network, and the whole rest of a song");

    /* gone for longer than what is stored: the song stands still and goes on where it was */
    begin_test(0);
    play(60);
    run(2); down = true; run(7);
    uint64_t at = next_frame;
    assert(heard > 6 * RATE && heard < 9 * RATE);
    down = false; run(1);
    assert(at == next_frame || !jumped);
    begin_test(0);
    play(20);
    run(1); sending = false; run(4.5); sending = true;   /* 3.5 s of sound missing for 1.5 s */
    run(22);
    assert(heard == 20 * RATE && !wrong && !jumped && count(C_GAPS) <= 1);
    puts("ok it waits where it ran out, and nothing is skipped");

    /* the DAC runs dry with much stored */
    begin_test(0);
    play(30);
    run(5); queue = 0; dry++; run(28);
    assert(heard == 30 * RATE && !wrong && !jumped);
    puts("ok nothing skipped after the DAC ran dry");

    /* pause and go on, at once and gently */
    begin_test(0);
    play(30);
    run(5); at = next_frame; ask_close(); run(.3);
    assert(faded >= RATE / 200 - 1 && faded <= RATE / 200 && next_frame - at < RATE / 10 && !wrong && !jumped);
    assert(st_gen && st_state == ETA_ST_IDLE && st_pos == next_frame);
    uint64_t before = heard;
    run(1);
    assert(heard == before);
    /* a new song straight after the old: it waits for the end, and none of the old one is heard */
    play(10);
    run(3);
    gen++; opened = false; tx.end = 5 * RATE;
    faded = 0;
    ask_open(&pc, false); run(.05);
    assert(faded >= RATE / 200 - 1);
    hear_from(0);
    for (int i = 0; i < 5 && !opened; i++) { ask_open(&pc, false); run(.05); }
    run(8);
    assert(heard == 5 * RATE && !wrong && !jumped && !faded);
    puts("ok pause, and the next song");

    /* the next song waits for the end of the last, and just then another sender asks: it isn't its turn, unless it takes over */
    for (int take = 0; take < 2; take++) {
        begin_test(0);
        hello(&other, 2);
        next_song();
        gen += 100; plain = true; other_told = 0;
        ask_open(&other, take);
        gen -= 100; plain = false;
        run(.05);
        assert(take ? taken && r.open && r.owner == 1 : other_told == ETA_ERR_BUSY && !taken && opened && r.owner == 0);
        hear_from(0);
        run(8);
        assert(take || (heard == 5 * RATE && !wrong && !jumped));
    }
    puts("ok nobody else's turn between two songs");

    /* the DAC is unplugged just then: that song doesn't come back after a later one */
    begin_test(0);
    next_song();
    rx_dac("", NULL, 0);
    rx_dac("Eitr", (rx_format[]){ { ETA_FMT_S32_LE, RATE } }, 1);
    play(10);
    run(3); ask_close(); run(.3);
    assert(!r.open && st_state == ETA_ST_IDLE);
    puts("ok the DAC unplugged between two songs");

    /* DSD inside PCM: never scaled */
    begin_test(0);
    dsd = true;
    play(10);
    run(3); ask_close(); run(.3);
    assert(faded == RATE / 200 && !noise && !wrong);
    puts("ok pause in a DSD song");

    /* another sender takes over; the program starts again; the receiver's cable */
    begin_test(0);
    play(30);
    run(3);
    rx_cable_out(); run(1);
    assert(st_state == ETA_ST_STREAMING && !count(C_GAPS));
    hello(&other, 2); run(.1); gen++; plain = true; ask_open(&other, true); run(.2);
    assert(taken && r.open && r.owner == 1 && !sg.on);
    begin_test(0);
    play(30);
    run(3); epoch++; hello(&pc, 1); run(.2);
    assert(!r.open && faded);
    begin_test(0);
    play(30);
    run(3);
    {   /* a second program on the sender's computer starts: the song isn't its business */
        rx_addr next = pc;
        next.port++;
        epoch++; hello(&next, 3); epoch--; run(1);
        assert(r.open && sg.on && !sg.ending && r.owner == 0 && !faded && !count(C_GAPS));
    }
    puts("ok taken over, started again, no link, a second program on the same computer");

    /* memory: what it grants, a song larger than that, and running short */
    begin_test(0);
    free_now = (100ull << 20) + 10 * 8 * RATE;
    play(40);
    assert(granted == 10 * RATE);
    run(43);
    assert(heard == 40 * RATE && !wrong && !jumped && !count(C_GAPS) && sg.used <= 10 * 8 * RATE);
    begin_test(0);
    play(60);
    run(1); free_now = 50 << 20; run(20);
    uint64_t held = sg.used;
    assert(song.hi - song.base < 11 * RATE);
    free_now = 1 << 30; run(42);
    assert(heard == 60 * RATE && !wrong && !jumped && !count(C_GAPS) && held < 40 * 8 * RATE);
    begin_test(0);
    free_now = 100 << 20;
    play(5);
    assert(!granted && !sg.on);   /* none at all: an ordinary stream */
    puts("ok memory: what it grants, a song larger than that, running short");

    /* anything at all may arrive */
    begin_test(0);
    for (int i = 0; i < 200000; i++) {
        now += roll(20) * MS / 4;
        switch (roll(9)) {
        case 0: hello(&pc, 1); break;
        case 1: gen = (uint16_t)roll(4); ask_open(roll(2) ? &pc : &other, roll(2)); break;
        case 2: gen = (uint16_t)roll(4); ask_close(); break;
        case 3: free_now = roll(3) ? 1ull << 30 : roll(200ull << 20); break;
        default: gen = r.gen; audio(roll(9) ? song.base + roll(4000) : (uint64_t)roll(1u << 31) << roll(33), roll(PER));
        }
        for (uint32_t j = roll(4) ? 0 : roll(5); j--;) m[4 + roll(60)] = (uint8_t)roll(256);
        size_t n = roll(1400);
        uint8_t *c = malloc(n ? n : 1), *o;
        memcpy(c, m, n);
        rx_packet(c, n, &pc, now);
        rx_packet(m, 24 + 8 * PER, &pc, now);
        free(c);
        memset(net, 0, Q * sizeof *net);
        o = calloc(96, 8);
        r.bpf = r.bpf ? r.bpf : 8; r.rate = r.rate ? r.rate : RATE;
        rx_take(o, 96, (int64_t)roll(20) * (int64_t)MS);
        free(o);
        rx_tick(now, 0, 0);
        memset(net, 0, Q * sizeof *net);
        assert(sg.used <= sg.size && (!sg.on || song.hi - song.base <= sg.cap));
    }
    puts("ok songs sent ahead");
}
