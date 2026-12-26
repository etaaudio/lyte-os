"""Makes the test's copy of rx/usb.c: qemu_dac.py <rx/usb.c> <out>. QEMU's DAC is USB Audio 1: 48 kHz, 16 bit, a packet a millisecond (not each
0.125), and it never says how fast it wants its sound. Everything else stays as on the card. Stops if usb.c has changed. SPDX-License-Identifier: MIT"""
import sys
t = open(sys.argv[1]).read()
def put(old, new):
    global t
    if t.count(old) != 1: sys.exit(f"{t.count(old)} times in usb.c, not once: {old}")
    t = t.replace(old, new)
put('    if (ioctl(u.fd, USBDEVFS_GET_SPEED) != HIGH_SPEED) return give_up("no DAC: the USB device is not high speed");\n', '    (void)find_alts; (void)HIGH_SPEED;\n')
put('    if (!find_alts(b, (size_t)n)) return give_up("no DAC: the USB device is not a suitable DAC");\n',
    '    u.alt[0] = (usb_alt){ .alt = 1, .ep_out = 1, .subslot = 2, .bits = 16, .ch = 2, .out_max = 192, .out_shift = 3 };\n    u.ac_if = 0; u.as_if = 1;\n')
put('    uint8_t r[4] = { 0 };\n    return control(0xa1, 1, 0x0100, (uint16_t)(u.clock << 8 | u.ac_if), r, 4) == 4 ? get32(r) : 0;', '    return 48000;')
put('    if (clock_rate() == rate) return true;\n', '    if (1) return clock_rate() == rate;\n')
put('    uint64_t most = ((uint64_t)(nominal_fb(rate) + nominal_fb(rate) / 8) << a->out_shift) + 0xffff;\n    return (most >> 16) * a->subslot * 2 <= a->out_max;',
    '    (void)a;\n    return rate == 48000;')
put('    for (int i = 0; F.on && i < 3; i++) if (u.alt[i].alt && u.alt[i].out_shift) return give_up("DAC found: not fast enough for fast mode");\n', '')
put('    for (int i = FB_AT; i < N_ALL && !u.dead; i++) submit_fb(&u.x[i]);\n', '    (void)submit_fb;\n')
put('        u.n.frames += x->frames;\n', '        u.n.frames += x->frames;\n        u.n.feedback++;\n')
put('        F.sent += F.per;\n', '        F.sent += 8;   /* a piece lasts 1 ms */\n')
put('    F.done += n * F.per;\n', '    F.done += 8 * n;\n')
put('int64_t late = F.per > 1 ? 2 * F.per + 8 : 2;', 'int64_t late = 9;')   # pieces end 8 microframes apart
put('F.next_per = us / 125;', '(void)us;')   # one packet a piece, already 1 ms
put('    for (int i = 0; i < 3 && !u.clock; i++) if (u.alt[i].alt) u.clock = find_clock(b, (size_t)n, u.alt[i].term);\n', '    (void)find_clock;\n    u.clock = 1;\n')   # USB Audio 1 has no clock to ask
open(sys.argv[2], "w").write(t)
