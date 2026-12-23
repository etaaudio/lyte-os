#!/usr/bin/env python3
"""Fast mode, step 1: how long this Mac's longest pause between packets is, round by round.

Needs a receiver that times packets (ODE; Lyte OS doesn't) and music playing over the cable. The receiver keeps only the
longest pause since the stream began, so each round starts a new stream by changing the send cycle. It is put back at the end.
Pauses while a stream starts count too. Usage: timing.py [rounds] [seconds a round]
"""
import json, subprocess, sys, time

SIZES = [5, 3, 2, 1.5, 1, .75, .5, .4]


def eta(*a):
    return subprocess.run(["eta", *a], capture_output=True, text=True, check=True).stdout


def main(rounds=12, seconds=20):
    s = json.loads(eta("status"))
    path = [p["binding"] for p in s["paths"] if p["current"]]
    if s["state"] != "STREAMING":
        sys.exit("Play some music first.")
    if path != ["udp"]:
        sys.exit(f"This path is {path}, not UDP, which Lyte OS uses. The result would not count.")
    print(f"{s['receiver']}, {s['interface']}, {s['rate']} Hz")
    before, longest = s["cycle_setting_us"], []
    try:
        for n in range(rounds):
            eta("cycle", "500")
            time.sleep(min(2, seconds))
            eta("cycle", "250")
            time.sleep(seconds)
            s = json.loads(eta("status"))
            p999, top = s["rx"]["arrival_us"][2:]
            if s["state"] != "STREAMING" or s["cycle_us"] != 250:
                print(f"round {n + 1}: not playing at 0.25 ms, not counted")
            elif not top:
                sys.exit("This receiver doesn't time packets. Use the ODE card.")
            else:
                longest.append(top / 1000)
                print(f"round {n + 1}: longest pause {top / 1000:.2f} ms, 1 in 1000 over {p999 / 1000:.2f} ms, "
                      f"gaps {s['rx']['gaps']}, late {s['rx']['late']}", flush=True)
    finally:
        eta("cycle", str(before))
    print(f"{len(longest)} of {rounds} rounds counted, {seconds} s each")
    for size in SIZES:
        print(f"{size:>5} ms: a longer pause in {sum(x >= size for x in longest)} rounds")


if __name__ == "__main__":
    main(*map(int, sys.argv[1:]))
