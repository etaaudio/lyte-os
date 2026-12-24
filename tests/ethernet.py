#!/usr/bin/env python3
"""Reads the Ethernet test card in the real Pi, through ETA on this Mac, for 3 minutes at most, while music plays. Changes nothing on the Mac or the Pi.
ethernet.py <names.txt of that card> <out.json>. No arguments: checks its own reading. SPDX-License-Identifier: MIT"""
import json, re, socket, statistics, sys, time
def ask(cmd):
    s = socket.socket(socket.AF_UNIX); s.settimeout(5); s.connect("/var/run/eta/etad.sock"); s.sendall((cmd + "\n").encode())
    b = b""
    while not b.endswith(b"\n") and (c := s.recv(65536)): b += c
    return json.loads(b)
def take(text, rows, timers):   # one line of figures; True: something new
    if r := re.search(r"interrupts/s:(\d+),fix:(\d),sent:(\d+),held:(\d+),n:(\d+) ?(\S*)", text):
        if int(r[5]) in [x["n"] for x in rows]: return False
        by = {k: int(v) for k, v in re.findall(r"([\w.]+):(\d+)", r[6])}
        rows.append(dict(zip(("total", "fix", "sent", "held", "n"), map(int, r.groups()[:5])), by=by)); return True
    if r := re.search(r"list:(\d+),n:(\d+) (\S+)", text):
        for a, w, n in re.findall(r"([0-9a-f]{1,8})/([^:,]*):(\d+)", r[3]): timers.setdefault(r[2], {})[a + "/" + w] = int(n)
    return False
def good(rows): return [r for r in rows if r["n"] % 3 != 1]   # the first window after a switch is left out
def show(rows, timers, names):
    for fix in (0, 1):
        g = [r for r in good(rows) if r["fix"] == fix]
        if not g: print(f"fix {'on' if fix else 'off'}: no windows"); continue
        m = lambda f: statistics.mean(f(r) for r in g)
        eth = m(lambda r: sum(v for k, v in r["by"].items() if "eth0" in k)); tick = m(lambda r: r["by"].get("arch_timer", 0))
        print(f"fix {'on ' if fix else 'off'}: {m(lambda r: r['total']):5.1f} a second; Ethernet {eth:.1f}, timer {tick:.1f}; sent {m(lambda r: r['sent']):.0f}, waiting at most {max(r['held'] for r in g)}; {len(g)} windows")
    base = next((a for a, n in names if n == "_text"), 0); at = {a - base: n for a, n in names}
    for k, t in timers.items():
        print(f"timers on core 0, a second (minute up to window {k}):")
        for x, n in sorted(t.items(), key=lambda x: -x[1]): a, w = x.split("/", 1); print(f"  {n / 60:6.2f} {at.get(int(a, 16), a)} {w}")
def main():
    names = [(int(a, 16), n) for a, k, n in map(str.split, open(sys.argv[1])) if k in "tT"]
    rows, timers, v = [], {}, ask("status")
    if v["state"] != "STREAMING": sys.exit(f"no music is playing: {v['state']}")
    if (v["buffer_ms"], v.get("cycle_us")) != (20, 500): print("NOT the safe preset:", v["buffer_ms"], v.get("cycle_us"))
    first, end = v.get("rx") or {}, time.time() + 178
    while time.time() < end:
        v = ask("status")
        if v["state"] != "STREAMING": print("the music stopped:", v["state"])
        if take(" ".join(o["id"] for o in v.get("rx_outputs") or []), rows, timers): print(rows[-1], flush=True)
        time.sleep(.7)
    last = v.get("rx") or {}
    lost = {k: last.get(k, 0) - first.get(k, 0) for k in ("gaps", "late", "underruns")}
    json.dump(dict(rows=rows, timers=timers, lost=lost), open(sys.argv[2], "w"), indent=1)
    show(rows, timers, names); print("missing, late, ran dry:", *lost.values())
def check():
    rows, t = [], {}
    for n in range(1, 7): assert take(f"interrupts/s:{42 if n < 4 else 20},fix:{int(n > 3)},sent:20,held:3,n:{n} eth0:22,arch_timer:20,core1:0", rows, t)
    assert not take("interrupts/s:42,fix:0,sent:20,held:3,n:1 eth0:22", rows, t) and len(good(rows)) == 4
    take("list:1,n:6 1a2b/work:60,ff/:1200", rows, t); assert t == {"6": {"1a2b/work": 60, "ff/": 1200}}
    show(rows, t, [(0, "_text"), (0xff, "tick")]); print("ok reading the Ethernet test card")
main() if len(sys.argv) > 2 else check()
