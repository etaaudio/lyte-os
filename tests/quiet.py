#!/usr/bin/env python3
"""Judges the ways the test card goes through by itself (init/starter.c, `ways`), on the real Pi, through ETA on this Mac.
Play something first, and leave ETA's settings alone. Puts them back, also when stopped. docs/designs/quiet-test.md has the rules.
quiet.py <out.csv> [rounds, 2] [buffer/cycle, ...]. No arguments: checks its own judging. SPDX-License-Identifier: MIT"""
import csv, json, os, re, signal, socket, statistics, sys, time
WAYS, WINDOW = 6, 11   # the card's; seconds, a little over the card's own
SETS = [(20, 500), (10, 500), (5, 250), (2, 250), (1, 250)]
KEYS = "total usb eth timer core1 rests memory gaps dry late load".split()

def ask(cmd):
    s = socket.socket(socket.AF_UNIX); s.settimeout(5); s.connect("/var/run/eta/etad.sock"); s.sendall((cmd + "\n").encode())
    b = b""
    while not b.endswith(b"\n") and (c := s.recv(65536)): b += c
    return json.loads(b)

def put(b, c):   # a send is refused while the buffer is under two of them
    for cmd in ([f"rx buffer {b:g}", f"cycle {c}"] if ask("status")["buffer_ms"] * 1000 < 2 * c else [f"cycle {c}", f"rx buffer {b:g}"]):
        r = ask(cmd)
        if not r.get("ok"): sys.exit(f"{cmd}: {r}")
        time.sleep(.5)

def look():
    v = ask("status"); r = v.get("rx") or {}
    t = " ".join(o["id"] for o in v.get("rx_outputs") or [])
    n = {k: float(x) for k, x in re.findall(r"([\w/]+):([\d.]+)", t)}
    m = re.search(r"test:([\d/]+),n:(\d+)", t)
    return v, (m[1], int(m[2])) if m else None, n, [r.get(k, 0) for k in ("gaps", "underruns", "late")]

def judge(rows):
    """rows: dicts with way, set and KEYS. Lines to print. The first way is today's card."""
    out, ways, sets = [], list(dict.fromkeys(r["way"] for r in rows)), list(dict.fromkeys(r["set"] for r in rows))
    base = "10/50"
    pick = lambda w, s=None: [r for r in rows if r["way"] == w and s in (None, r["set"])]
    med = lambda w, k: statistics.median(r[k] for r in pick(w))
    bad = lambda rs: sum(r["gaps"] + r["dry"] for r in rs) / len(rs)
    late = lambda rs: sum(r["late"] > 0 for r in rs) / len(rs)
    if base not in ways: return ["no windows of the first way, " + base]
    for w in sorted(ways, key=lambda w: med(w, "total")):
        out.append(f"{w:>7}: {med(w, 'total'):.0f} a second (USB {med(w, 'usb'):.0f}, Ethernet {med(w, 'eth'):.0f}, timer {med(w, 'timer'):.0f}), sound core {med(w, 'core1'):.0f}, {med(w, 'memory'):.1f} MB")
        why, unsure, few = [], [], ""
        for s in sets:
            a, b = pick(w, s), pick(base, s)
            quiet_a, quiet_b = [r for r in a if not r["late"]], [r for r in b if not r["late"]]
            shown = f"{bad(a):.1f}" if a else "-"
            out.append(f"         {s:>7}: {shown} missing or dry a window, {len(a)} windows, {len(a) - len(quiet_a)} with late packets")
            if len(quiet_a) < 3 or len(quiet_b) < 3: unsure.append(s)
            elif bad(quiet_a) > bad(quiet_b) * 1.5 + (0 if float(s.split("/")[0]) >= 10 else 5): why.append(f"more missing at {s}")
            if a and b and late(a) > late(b) + .34: why.append(f"more late packets at {s}")   # the card could cause those too
        if w != base:
            a, b = [r["total"] for r in pick(w)], [r["total"] for r in pick(base)]
            fewer = statistics.mean(b) - statistics.mean(a)
            chance = 2 * sum(statistics.variance(x) / len(x) if len(x) > 1 else 0 for x in (a, b)) ** .5   # how far apart two equal ways can easily land
            if fewer < 1: why.append("not at least 1 interrupt fewer")
            elif fewer < chance: few = f"{fewer:.1f} fewer could be chance ({chance:.1f})"
            if med(w, "core1") > med(base, "core1") + 5: why.append("more interrupts on the sound core")
            out.append("         " + ("NO: " + "; ".join(why) if why else "UNSURE, too few quiet windows at " + ", ".join(unsure) if unsure else "UNSURE, " + few if few else "YES, better"))
    return out

def check():
    def r(way, total, gaps, late=0, s="20/500", core1=1): return dict(dict.fromkeys(KEYS, 0), way=way, set=s, total=total, gaps=gaps, late=late, core1=core1)
    said = lambda rows, w: (o := judge(rows))[next(i for i, x in enumerate(o) if x.startswith(f"{w:>7}: ")) + 2]
    old = [r("10/50", 140, 0)] * 4
    assert "YES" in said(old + [r("0/500", 30, 0)] * 4, "0/500")
    assert "more missing" in said(old + [r("0/500", 30, 0)] * 3 + [r("0/500", 30, 4)], "0/500")
    assert "YES" in said(old + [r("10/500", 139, 0)] * 4, "10/500")
    assert "not at least" in said(old + [r("10/500", 140, 0)] * 4, "10/500")
    assert "chance" in said(old + [r("10/500", t, 0) for t in (130, 146, 131, 147)], "10/500")
    assert "UNSURE" in said(old + [r("0/500", 30, 0)] * 2 + [r("0/500", 30, 9, late=7)], "0/500")
    assert "more late" in said(old + [r("0/500", 30, 9, late=7)] * 4, "0/500")
    assert "sound core" in said(old + [r("0/500", 30, 0, core1=40)] * 4, "0/500")
    print("ok judging the test card")

def main():
    rounds = int(sys.argv[2]) if len(sys.argv) > 2 else 2
    sets = [(float(a), int(b)) for a, b in (x.split("/") for x in sys.argv[3].split(","))] if len(sys.argv) > 3 else SETS
    v, label, _, _ = look()
    if not label: sys.exit(f"the card in the Pi is {v.get('receiver')}, not the test card (or it has just started: wait 15 seconds)")
    if v["state"] != "STREAMING": sys.exit(f"no music is playing: {v['state']}")
    ways = 2 if v["receiver"] == "Lyte-OneCore" else WAYS
    if ways == 2: sets = [s for s in sets if s[0] >= 10]
    old = v["buffer_ms"], v["cycle_setting_us"]
    print(f"{v['receiver']}: about {rounds * len(sets) * (ways * 3 + 1) * WINDOW / 60:.0f} minutes. Settings to put back: {old[0]:g} ms, {old[1]} us", flush=True)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit("stopped"))
    rows, f = [], open(sys.argv[1], "w", newline=""); w = csv.DictWriter(f, ["time", "way", "set", "n"] + KEYS + ["note"]); w.writeheader()
    try:
        for turn in range(rounds):
            for b, c in sets if turn % 2 == 0 else sets[::-1]:   # there and back, so no size always comes last
                put(b, c); time.sleep(2)
                v, last, _, was = look(); gen, seen, end = v["generation"], 0, time.time() + (ways * 3 + 1) * WINDOW + 30
                skip = True   # the window under way had the old setting in it
                while seen < ways * 3 + 1:
                    if time.time() > end: print("the card stopped reporting", v["state"], flush=True); break
                    time.sleep(.5); v, label, n, now = look()
                    if not label or label == last: continue
                    seen += 1
                    note = "setting" if skip else "change" if label[0] != last[0] else "missed one" if label[1] != last[1] + 1 else "new stream" if v["generation"] != gen else "" if (v["buffer_ms"], v["cycle_us"], v["state"]) == (b, c, "STREAMING") else "not as asked"
                    row = dict(zip(KEYS, [n.get(k, 0) for k in ("interrupts/s", "xhci_hcd", "eth0", "arch_timer", "core1", "rests", "memory")] + [x - y for x, y in zip(now, was)] + [round(os.getloadavg()[0], 1)]),
                               way=label[0], set=f"{b:g}/{c}", n=label[1], time=time.strftime("%H:%M:%S"), note=note)
                    w.writerow(row); f.flush()
                    if not note: rows.append(row)
                    skip, last, was, gen = False, label, now, v["generation"]
                print(f"done: {b:g} ms, {c} us", flush=True)
    finally:
        put(*old); v = ask("status"); print("settings back:", v["buffer_ms"], "ms,", v["cycle_setting_us"], "us")
        if rows: print("\n".join(judge(rows)))

check() if len(sys.argv) < 2 else main()
