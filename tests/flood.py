"""Floods the emulated Lyte OS with questions over its network port, says nothing for 5 s, and wants its reports back each time. The Pi's network driver
collects sent packets when it sends the next (kernel/0005), so none may get stuck. flood.py <image> <start line> <our port> <log> [version numbers]. MIT"""
import re, socket, struct, subprocess, sys, time
img, line, ours, log = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
T = {(k, n): int(v, 0) for k, n, v in re.findall(r"ETA_(T|TAG)_(\w+) *= *(0x[0-9A-Fa-f]+|\d+)", open("eta-protocol/common/eta_proto.h").read())}
mac, ip = bytes.fromhex("020000000002"), bytes.fromhex("fe80" + "00" * 13 + "02")
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(("127.0.0.1", ours)); s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4 << 20)
q = subprocess.Popen(["qemu-system-aarch64", "-M", "raspi4b", "-kernel", img, "-dtb", "build/emulate.dtb", "-append", line,
    "-nic", f"socket,udp=127.0.0.1:{ours},localaddr=127.0.0.1:{ours + 1}", "-display", "none", "-monitor", "none", "-serial", f"file:{log}"], stderr=subprocess.DEVNULL)
def send(to_mac, to_ip, proto, body, hops):   # body has a zero checksum
    pseudo = ip + to_ip + struct.pack(">II", len(body), proto) + body + b"\0" * (len(body) % 2)
    c = sum(struct.unpack(">%dH" % (len(pseudo) // 2), pseudo))
    while c >> 16: c = (c & 0xffff) + (c >> 16)
    at = 6 if proto == 17 else 2
    body = body[:at] + struct.pack(">H", ~c & 0xffff or 0xffff) + body[at + 2:]
    try: s.sendto(to_mac + mac + b"\x86\xdd" + struct.pack(">IHBB", 6 << 28, len(body), proto, hops) + ip + to_ip + body, ("127.0.0.1", ours + 1))
    except OSError: pass
def field(tag, v): return bytes([tag, len(v)]) + v
tlv = field(T["TAG", "VERSIONS"], b"\1") + field(T["TAG", "DEVICE_ID"], b"\7" * 16)
hello = struct.pack("<2sBBHH", b"WF", 1, T["T", "HELLO"], 5, len(tlv)) + tlv
pi, again = None, 0
def run(seconds, ask=True, flood=False):   # (reports, answers) heard
    global pi, again
    end, heard, n = time.time() + seconds, [0, 0], 0
    while time.time() < end:
        if ask and time.time() > again:
            again = time.time() + 1
            send(bytes.fromhex("333300000001"), bytes.fromhex("ff02" + "00" * 13 + "01"), 17, struct.pack(">HHHH", 5000, 47111, 8 + len(hello), 0) + hello, 1)
        if flood:
            for _ in range(40): n += 1; send(*pi, 58, struct.pack(">BBHHH", 128, 0, 0, 7, n & 0xffff) + b"x" * 64, 64)
        s.settimeout(.001 if flood else .05)
        for _ in range(200 if flood else 1):
            try: f = s.recv(4096)
            except OSError: break
            if f[12:14] != b"\x86\xdd": continue
            p = f[54:]
            if f[20] == 58 and p[0] == 135 and p[8:24] == ip: send(f[6:12], f[22:38], 58, struct.pack(">BBHI", 136, 0, 0, 0x60000000) + ip + b"\2\1" + mac, 255)
            elif f[20] == 58 and p[0] == 129: heard[1] += 1
            elif f[20] == 17 and p[2:4] == struct.pack(">H", 5000): heard[0] += 1; pi = pi or (f[6:12], f[22:38])
    return heard
try:
    for _ in range(25):
        run(1)
        if pi: break
    else: sys.exit("flood: no answer at all")
    before = run(5)[0]; answers = run(8, flood=True)[1]; run(1); after = run(5)[0]; run(5, ask=False); back = run(5)[0]
finally: q.kill()
ok = min(before, after, back) >= 35 and answers > 8 * 300   # 10 reports a second
print(f"{'ok' if ok else 'FAILED'} flood: {before} reports in 5 s before, {answers // 8} answers a second in the flood, {after} after it, {back} after 5 s of silence")
sys.exit(not ok)
