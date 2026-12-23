#!/usr/bin/env python3
"""Extra timer wake-ups a second for each buffer and send cycle, from rx/eta.c in pretend time (docs/interrupts.md).
Reuses play() of tests/test_eta.c with a counter and another send cycle. Run: python3 tests/wakes.py. SPDX-License-Identifier: MIT"""
import os, subprocess, tempfile
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
t = open("tests/test_eta.c").read()
t = t[:t.index("int main(void)")]
for a, b in (('"../rx/eta.c"', '"rx/eta.c"'), ("static uint8_t got[64][1500];", "static double cyc, extra; static uint8_t got[64][1500];"),
             ("end_ms = 600", "end_ms = 1100"), ("usb += 10; }", "usb += 10; } else if (t > 100) extra++;"),
             ("memset(&res, 0, sizeof res);", "memset(&res, 0, sizeof res); extra = 0;"),
             ("pc_t += 1)", "pc_t += cyc)"), ("(pc_t - 3.3 + 1.0001) * 48", "(pc_t - 3.3 + cyc + .0001) * 48")):
    assert t.count(a) == 1, f"tests/test_eta.c changed: {a}"
    t = t.replace(a, b)
t += r'''int main(void) {
    static const double c[] = { .25, .5, 1, 2, 4 };
    puts("mean (lowest-highest) over 33 starting moments; ! = gaps\nbuffer ms    0.25 ms sends   0.5   1   2   4");
    for (unsigned b = 10; b <= 30; b += b < 20 ? 1 : 5) {
        printf("%u", b);
        for (int i = 0; i < 5; i++) {
            double sum = 0, lo = 1e9, hi = 0; int n = 0, gaps = 0;
            cyc = c[i];
            for (int p = 100; p < 10000; p += 300, n++) { play(b, 0, 0, 0, p); sum += extra; lo = extra < lo ? extra : lo; hi = extra > hi ? extra : hi; gaps += res.gaps > 0; }
            printf("   %.0f (%.0f-%.0f)%s", sum / n, lo, hi, gaps ? "!" : "");
        }
        puts("");
    }
}'''
with tempfile.TemporaryDirectory() as d:
    open(d + "/w.c", "w").write(t)
    subprocess.run(["cc", "-std=c11", "-O1", "-w", "-I.", d + "/w.c", "eta-protocol/common/eta_proto.c", "eta-protocol/common/eta_timeline.c", "-o", d + "/w"], check=True)
    subprocess.run([d + "/w"], check=True)
