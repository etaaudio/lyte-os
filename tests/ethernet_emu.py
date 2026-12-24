"""The Ethernet test card on QEMU's Pi 4, which has the Pi's network chip but no USB: ethernet_emu.py <steady|rough> <port>. A pretend sender keeps
asking and hears the reports; rough also floods the card with questions, then says nothing for 6 s, with the fix off and on.
What must hold: answers come back after each, as many in the flood with the fix as without, and sent packets never pile up. SPDX-License-Identifier: MIT"""
import re, socket, struct, subprocess, sys, time
mode, ours = sys.argv[1], int(sys.argv[2])
late = sys.argv[3] if len(sys.argv) > 3 else ''   # tells two at once apart
src = open("tests/hello.py").read()
T = {}
for k, n, v in re.findall(r"ETA_(T|TAG)_(\w+) *= *(0x[0-9A-Fa-f]+|\d+)", open("eta-protocol/common/eta_proto.h").read()): T[(k, n)] = int(v, 0)
mac, ip = bytes.fromhex("020000000002"), bytes.fromhex("fe80" + "00" * 13 + "02")
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(("127.0.0.1", ours)); s.settimeout(.05)
s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4 << 20)
log = f"build/ethernet-{mode}{late}.log"
q = subprocess.Popen(["qemu-system-aarch64", "-M", "raspi4b", "-kernel", "build/sdcard/lyte.img", "-dtb", "build/emulate.dtb", "-append", open("build/sdcard/lyte.txt").read().strip(),
    "-nic", f"socket,udp=127.0.0.1:{ours},localaddr=127.0.0.1:{ours + 1}", "-display", "none", "-monitor", "none", "-serial", f"file:{log}"], stderr=subprocess.DEVNULL)

def send(to_mac, to_ip, proto, body, hops):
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
def ask(): send(bytes.fromhex("333300000001"), bytes.fromhex("ff02" + "00" * 13 + "01"), 17, struct.pack(">HHHH", 5000, 47111, 8 + len(hello), 0) + hello, 1)
def echo(m, a, n): send(m, a, 58, struct.pack(">BBHHH", 128, 0, 0, 7, n & 0xffff) + b"x" * 64, 64)

names = [l.split() for l in open("build/names.txt")]
base = next(int(a, 16) for a, _, n in names if n == "_text"); at = {f"{int(a, 16) - base:x}": n for a, k, n in names if k in "tT"}
rows, answers, echoes, asked, again, last, lists = [], 0, 0, 0, 0, "", {}
pi = None; done = set(); quiet = flood = 0; gaps = []; end = time.time() + 110; after = []
try:
    while time.time() < end and "end" not in lists:
        t = time.time()
        if t > again and t > quiet: again = t + 1; ask()
        if t < flood and pi:
            for _ in range(40): echo(*pi, asked); asked += 1
        for _ in range(200 if t < flood else 1):
            if t < flood: s.setblocking(False)
            else: s.settimeout(.05)
            try: f = s.recv(4096)
            except OSError: break
            if f[12:14] != b"\x86\xdd": continue
            p = f[54:]
            if f[20] == 58 and p[0] == 135 and p[8:24] == ip: send(f[6:12], f[22:38], 58, struct.pack(">BBHI", 136, 0, 0, 0x60000000) + ip + b"\2\1" + mac, 255)
            elif f[20] == 58 and p[0] == 129: echoes += 1; after.append(t)
            elif f[20] == 17 and p[2:4] == struct.pack(">H", 5000):
                if after and t > quiet and t - after[-1] > .4 and rows: gaps.append((len(rows) + 1, round(t - after[-1], 2), time.strftime('%H:%M:%S')))
                answers += 1; after.append(t); pi = pi or (f[6:12], f[22:38])
                m = p[8:]
                if m[3] != T["T", "CAPS"]: continue
                text = re.sub(rb"[^ -~]+", b" ", m).decode()
                if text == last: continue
                last = text
                if r := re.search(r"interrupts/s:(\d+),fix:(\d),sent:(\d+),held:(\d+),n:(\d+)", text):
                    rows.append([int(x) for x in r.groups()]); i = len(rows)
                    e = re.search(r"([\w.]*eth0):(\d+)", text); rows[-1].append(int(e[2]) if e else 0)
                    print(*r.groups(), text.split("interrupts/s")[1].split(" ", 1)[1][:90], time.strftime("%H:%M:%S"), flush=True)
                    if mode == "rough" and i in (1, 4): flood = t + 6; print("  flood", flush=True)
                    if mode == "rough" and i in (2, 5): quiet = t + 6; print("  silence", flush=True)
                elif rows and (r := re.search(r"list:(\d+),n:\d+ *(?:.\s*)?(.*)", text)):
                    for a, w, n in re.findall(r"([0-9a-f]{1,8})/([^:, ]*):(\d+)", r[2]):
                        if a not in at and a[1:] in at: a = a[1:]   # the length before the text can look like a digit
                        lists[a, w] = int(n)
                    if "end" in r[2]: lists["end"] = 1
finally: q.kill()
bad = []
if [r[1] for r in rows] != [0, 0, 0, 1, 1, 1]: bad.append(f"windows {[r[1] for r in rows]}")
if len(lists) < 3: bad.append("no list of timers")
if any(r[3] >= 128 for r in rows): bad.append("sent packets piled up")
if any(r[2] == 0 for r in rows): bad.append("a window with nothing sent")
tick = lambda r: r[0] - r[5]
if mode == "steady" and len(rows) == 6 and (tick(rows[5]) >= tick(rows[2]) or max(r[5] for r in rows) >= 10): bad.append(f"all but Ethernet {tick(rows[2])} to {tick(rows[5])}, Ethernet {[r[5] for r in rows]}")
if mode == "rough" and len(rows) == 6 and (rows[1][2] < 1000 or rows[4][2] < rows[1][2] * .8): bad.append(f"answers a second in the flood: {rows[1][2]}, with the fix {rows[4][2]}")
if mode == "steady" and gaps: bad.append(f"no reports for (window, seconds): {gaps}")
print(f"{mode}: {answers} reports, {echoes} of {asked} questions answered, {len(lists) - ('end' in lists)} timers named; " + ("BAD: " + "; ".join(bad) if bad else "ok"))
for (a, w), n in sorted(((k, v) for k, v in lists.items() if k != "end"), key=lambda x: -x[1]): print(f"  {n:6} {at.get(a, a)} {w}")
sys.exit(bool(bad))
