#!/usr/bin/env python3
"""Asks every Lyte OS on the cable for its lines, without ETA and without changing any pairing.
Run: python3 tests/ask.py [seconds between readings]. SPDX-License-Identifier: MIT"""
import os, re, socket, struct, sys, time
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
T = {a + "_" + b: int(c, 0) for a, b, c in re.findall(r"ETA_(T|TAG)_(\w+) *= *(0x[0-9A-Fa-f]+|\d+)", open(root + "/eta-protocol/common/eta_proto.h").read())}
f = lambda tag, v: bytes([tag, len(v)]) + v
tlv = f(T["TAG_VERSIONS"], b"\1") + f(T["TAG_DEVICE_ID"], b"lyte-os-ask-only")
hello = struct.pack("<2sBBHH", b"WF", 1, T["T_HELLO"], 5, len(tlv)) + tlv

def ask():
    out = {}
    s = socket.socket(socket.AF_INET6, socket.SOCK_DGRAM)
    for i, name in socket.if_nameindex():
        if name.startswith("en"):
            try: s.sendto(hello, ("ff02::1", 47111, 0, i))
            except OSError: pass
    s.settimeout(.3)
    end = time.time() + 1.5
    while time.time() < end:
        try: b, who = s.recvfrom(4096)
        except OSError: continue
        if len(b) < 8 or b[:2] != b"WF" or b[3] != T["T_CAPS"]: continue
        i, tags = 8, {}
        while i + 2 <= len(b): tags[b[i]] = b[i + 2:i + 2 + b[i + 1]]; i += 2 + b[i + 1]
        out[who] = (tags.get(T["TAG_NAME"], b"?").decode(errors="replace"), re.findall(r"[ -~]{4,}", tags.get(T["TAG_OUTPUTS"], b"").decode("latin1")))
    return out.values()

while True:
    for name, lines in ask() or [("nothing answered", [])]: print(time.strftime("%H:%M:%S"), name, *lines, sep="\n  ", flush=True)
    if len(sys.argv) < 2: break
    time.sleep(float(sys.argv[1]))
