#!/usr/bin/env python3
"""Interrupts on the real Pi for every buffer and send cycle, read through ETA on this Mac (docs/interrupts.md).
Play something first, and leave ETA's settings alone meanwhile. Puts the old settings back, also when stopped.
measure.py <out.csv> [buffers ms, ...] [cycles us, ...]. SPDX-License-Identifier: MIT"""
import csv, json, re, signal, socket, sys, time
WAIT = 22   # the Pi counts in windows of 10 s: one to finish, one with only this setting in it, 2 s to spare

def ask(cmd):
    s = socket.socket(socket.AF_UNIX); s.settimeout(5); s.connect("/var/run/eta/etad.sock"); s.sendall((cmd + "\n").encode())
    b = b""
    while not b.endswith(b"\n") and (c := s.recv(65536)): b += c
    return json.loads(b)

def must(cmd):
    r = ask(cmd)
    if not r.get("ok"): sys.exit(f"{cmd}: {r}")

nums = lambda i, d: [float(x) for x in sys.argv[i].split(",")] if len(sys.argv) > i else d
buffers, cycles = nums(2, [10, 12, 13, 14, 16, 20, 30, 50]), nums(3, [250, 500, 1000, 2000, 4000])
old = ask("status")
signal.signal(signal.SIGTERM, lambda *_: sys.exit("stopped"))
f = open(sys.argv[1], "w", newline=""); w = csv.writer(f)
w.writerow("time buffer_ms cycle_us state rate level_ms gaps total arch_timer xhci_hcd eth0 rests stops note".split())
try:
    for b, c in [(b, c) for b in buffers for c in cycles] + [(buffers[-3] if len(buffers) > 2 else buffers[0], cycles[0])]:   # the last repeats one
        must(f"cycle {c:g}"); time.sleep(.5); must(f"rx buffer {b:g}"); time.sleep(WAIT)
        v = ask("status")
        text = " ".join(o["id"] for o in v.get("rx_outputs") or [])
        n = {k: float(x) for k, x in re.findall(r"([\w/]+):([\d.]+)", text)}
        note = "" if (v["buffer_ms"], v["cycle_us"]) == (b, c) and v["state"] == "STREAMING" else f"NOT AS ASKED: {v['buffer_ms']:g} ms, {v['cycle_us']} us, {v['state']}"
        w.writerow([time.strftime("%H:%M:%S"), f"{b:g}", f"{c:g}", v["state"], v.get("rate"), v.get("level_ms"), v.get("gaps")] +
                   [n.get(k, "") for k in ("interrupts/s", "arch_timer", "xhci_hcd", "eth0", "rests", "stops")] + [note]); f.flush()
finally:
    ask(f"cycle {old['cycle_setting_us']}"); time.sleep(.5); ask(f"rx buffer {old['buffer_ms']:g}")
