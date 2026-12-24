#!/usr/bin/env python3
"""Missing sound at every small buffer in a minute and a half: goes through the sizes within each way's half minute on the test card
(init/starter.c, `ways`). Interrupts don't change with the size, so quiet.py counts those once. quick.py [turns, 3]. SPDX-License-Identifier: MIT"""
import importlib.util as u, os, signal, sys, time
turns = int(sys.argv[1]) if len(sys.argv) > 1 else 3; sys.argv = ["x"]
s = u.spec_from_file_location("q", os.path.join(os.path.dirname(os.path.abspath(__file__)), "quiet.py")); q = u.module_from_spec(s); s.loader.exec_module(q)
WAYS = ["10/50", "16/50", "0/50", "10/500", "16/500", "0/500"]
SETS = [(10, 500), (5, 250), (2, 250), (1, 250)]
signal.signal(signal.SIGTERM, lambda *_: sys.exit("stopped"))
v = q.ask("status"); old = v["buffer_ms"], v["cycle_setting_us"]; print("on", v["interface"], "- to put back:", *old, flush=True)
try:
    seen, same, end = q.look()[1], 0, time.time() + 75
    while same < 3:   # a way's third report ends it: the next one starts there
        time.sleep(.2); now = q.look()[1]
        if now and now != seen: same, seen = same + 1 if same and now[0] == seen[0] else 1 if now[0] != seen[0] else 0, now
        if time.time() > end: sys.exit("no change of way seen")
    way = WAYS.index(seen[0])
    for t in range(turns):
        way = (way + 1) % 6; began = time.time(); lines = []
        for b, c in SETS:
            q.put(b, c); time.sleep(1)
            v, _, _, a = q.look(); g, t0 = v["generation"], time.time(); time.sleep(4)
            v, _, _, z = q.look()
            lines.append(f"  {b:>2} ms: missing {z[0]-a[0]}, dry {z[1]-a[1]}, late {z[2]-a[2]} of {int((time.time()-t0)*1e6/c)}, level {v['rx'].get('ring_level')}" + (" (new stream)" if v["generation"] != g else ""))
        q.put(20, 500); took = time.time() - began
        time.sleep(max(0, 30.3 - took)); label = q.look()[1]
        print(f"{WAYS[way]} ({'ok' if label and label[0] == WAYS[way] else 'WRONG WAY ' + str(label)}, took {took:.0f} s)", *lines, sep="\n", flush=True)
finally: q.put(*old); v = q.ask("status"); print("settings back:", v["buffer_ms"], v["cycle_setting_us"])
