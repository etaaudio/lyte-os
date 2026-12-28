"""Calls the emulated Lyte OS over its network port as an ETA sender on a PC would, and waits for its answer and status.
Each UDP packet between here and QEMU is one Ethernet frame. SPDX-License-Identifier: MIT"""
import socket, struct, sys, time
ours, theirs = int(sys.argv[1]), int(sys.argv[2])
mac, ip = bytes.fromhex("020000000002"), bytes.fromhex("fe80" + "00" * 13 + "02")
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("127.0.0.1", ours))
s.settimeout(.2)

def send(to_mac, to_ip, proto, body, hops):   # body has a zero checksum
    pseudo = ip + to_ip + struct.pack(">II", len(body), proto) + body + b"\0" * (len(body) % 2)
    c = sum(struct.unpack(">%dH" % (len(pseudo) // 2), pseudo))
    while c >> 16: c = (c & 0xffff) + (c >> 16)
    at = 6 if proto == 17 else 2
    body = body[:at] + struct.pack(">H", ~c & 0xffff or 0xffff) + body[at + 2:]
    try: s.sendto(to_mac + mac + b"\x86\xdd" + struct.pack(">IHBB", 6 << 28, len(body), proto, hops) + ip + to_ip + body, ("127.0.0.1", theirs))
    except OSError: pass

def field(tag, v): return bytes([tag, len(v)]) + v
def fields(b):
    out, i = {}, 8
    while i + 2 <= len(b): out[b[i]] = b[i + 2:i + 2 + b[i + 1]]; i += 2 + b[i + 1]
    return out

def dacs(b):   # OUTPUTS: flags, then the id and the name of each; the Pi's figures are the first one's id
    out, i = [], 0
    while i < len(b):
        k = i + 2 + b[i + 1]
        end = k + 1 + b[k]
        if end > len(b): raise ValueError(f"the list of DACs ends too early: {b!r}")
        out.append((b[i + 2:k].decode(), b[k + 1:end].decode()))
        i = end
    return out

TAG = {k: int(v, 0) for k, v in (a.split("=") for a in sys.argv[3:])}
tlv = field(TAG["VERSIONS"], b"\1") + field(TAG["DEVICE_ID"], b"\7" * 16)
hello = struct.pack("<2sBBHH", b"WF", 1, TAG["HELLO"], 5, len(tlv)) + tlv
end, again, name, dac, status, listed = time.time() + 28, 0, None, None, [], []
while time.time() < end and (len(status) < 20 or not listed):
    if not name and time.time() > again:
        again = time.time() + 1
        send(bytes.fromhex("333300000001"), bytes.fromhex("ff02" + "00" * 13 + "01"), 17, struct.pack(">HHHH", 5000, 47111, 8 + len(hello), 0) + hello, 1)
    try: f = s.recv(4096)
    except OSError: continue
    if f[12:14] != b"\x86\xdd": continue
    src, dst, p = f[22:38], f[38:54], f[54:]
    if f[20] == 58 and p[0] == 135 and p[8:24] == ip:   # "who has this address?"
        send(f[6:12], src, 58, struct.pack(">BBHI", 136, 0, 0, 0x60000000) + ip + b"\2\1" + mac, 255)
    elif f[20] == 17 and dst == ip and p[2:4] == struct.pack(">H", 5000):
        m = p[8:struct.unpack(">H", p[4:6])[0]]
        if m[3] == TAG["CAPS"]: c = fields(m); name, dac, listed = c[TAG["NAME"]].decode(), c.get(TAG["DAC_NAME"], b"").decode(), dacs(c.get(TAG["OUTPUTS"], b""))
        if m[3] == TAG["STATUS"]: status.append(time.time())
gap = (status[-1] - status[0]) / (len(status) - 1) * 1000 if len(status) > 1 else 0
figures, shown = listed[0] if listed else ("", None)
print(f"answered as {name}, then {len(status)} status messages, {gap:.0f} ms apart; DACs: " + "; ".join(f"{n} ({i})" for i, n in listed))
if shown != dac: print(f"the list cuts the text: '{shown}' instead of '{dac}'")
if not all((i + n).isprintable() for i, n in listed): sys.exit("the list of DACs is not text")
sys.exit(0 if name == "Lyte-OS" and len(status) >= 20 and 90 < gap < 115 and "interrupts/s:" in figures and ",programs:2" in figures and shown == dac else 1)
