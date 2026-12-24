#!/bin/bash
# One layout: ETA's own Linux sender plays its test signal over a pretend cable to Lyte OS in an emulator, 48 kHz, 20 ms buffer, sends of 0.5 ms.
# 20 s to settle, 40 s counted, as beta-os's kernel/music-test.sh. run.sh "<name>" <cores> "<start line>", as root, in a folder with
# Image, i.cpio, eta-send and heard. SPDX-License-Identifier: MIT
set -u
name=$1 smp=$2 line=$3 top=$PWD guest=fe80::5054:ff:fe12:3456%tap0
export XDG_STATE_HOME=$top/state
ip tuntap add tap0 mode tap || exit 1
sysctl -qw net.ipv6.conf.tap0.disable_ipv6=0 net.ipv6.conf.tap0.accept_dad=0
ip link set tap0 up
: >console.txt
timeout 170 qemu-system-aarch64 -M virt -cpu cortex-a72 -smp "$smp" -m 1024 -display none -monitor none \
    -netdev tap,id=n,ifname=tap0,script=no,downscript=no -device virtio-net-pci,netdev=n,mac=52:54:00:12:34:56,romfile= \
    -audiodev wav,id=a,path=heard.wav,out.frequency=48000,out.channels=2,out.format=s16 \
    -device qemu-xhci -device usb-audio,audiodev=a -serial file:console.txt -kernel Image -initrd i.cpio \
    -append "lyte.name=Lyte-OS lyte.buffer_ms=20 maxcpus=$smp usbcore.autosuspend=-1 console=ttyAMA0,115200 loglevel=4 $line" & vm=$!
trap 'kill $vm 2>/dev/null; pkill -x eta-send; ip link del tap0 2>/dev/null; chmod -R a+rX "$top" 2>/dev/null' EXIT
for _ in $(seq 200); do grep -aqE 'DAC good|RECEIVER ENDED' console.txt && break; kill -0 $vm 2>/dev/null || break; sleep .2; done
if ! grep -aq 'DAC good' console.txt; then
    echo "RESULT $name; NOT RUN: $(grep -aE 'FAIL|RECEIVER ENDED|no DAC|NOT good' console.txt | tail -2 | tr -d '\r' | tr '\n' ' ')"; tail -30 console.txt; exit 1
fi
sleep 2
at=$(stat -c %s heard.wav)
steal() { awk '/^cpu /{print $9}' /proc/stat; }; st=$(steal)
status() { python3 -I -c 'import json, socket, sys
s = socket.socket(socket.AF_UNIX); s.settimeout(5); s.connect(sys.argv[1]); s.sendall(b"status\n"); b = b""
while not b.endswith(b"\n"):
    c = s.recv(65536)
    if not c: break
    b += c
print(json.dumps(json.loads(b).get("rx") or {}))' "$top/ask" 2>/dev/null || echo '{}'; }
chrt -f 40 ./eta-send --iface tap0 --udp --device-id-file "$top/pc" --status-socket "$top/ask" --format S16_LE --rate 48000 --cycle 500 --testsignal 7 --seconds 76 >sender.log 2>&1 & tx=$!
sleep 20; from=$(grep -ac '^COUNT' console.txt); status >s0
sleep 51; status >s1
wait $tx; sleep 1
./heard heard.wav 7 "$at" >heard.log; tail -5 heard.log
grep -a 'level' sender.log | tail -1 | cut -c1-200
echo "this computer: $(nproc) cores, load $(cut -d' ' -f1 /proc/loadavg), $(($(steal) - st)) ticks taken by others"
python3 -I - "$name" "$from" <<'P'
import json, re, sys
name, start = sys.argv[1], int(sys.argv[2])
rows = [l.split()[1:] for l in open("console.txt", errors="replace").read().replace("\r", "").split("\n") if l.startswith("COUNT")]
kinds = ["clock", "between", "USB", "network", "other"]
if len(rows) < start + 5: sys.exit(f"RESULT {name}; FAILED: only {len(rows) - start} counts")
a, b = rows[start], rows[start + 4]
t, n = float(b[0]) - float(a[0]), int(a[1])
v = [[(int(b[2 + k * n + c]) - int(a[2 + k * n + c])) / t for c in range(n)] for k in range(5)]
s = [json.load(open(f)) for f in ("s0", "s1")]
heard = [l for l in open("heard.log") if l.startswith("stream")]
m = re.search(r"from 0, (\d+) frames, 0 wrong, 0 silent inside, 0 jumps", heard[-1]) if len(heard) == 1 else None
r = dict(name=name, seconds=round(t, 1), cores=[{k: round(v[i][c], 1) for i, k in enumerate(kinds)} for c in range(n)],
         total=round(sum(map(sum, v)), 1), without_usb=round(sum(sum(v[i]) for i in (0, 1, 3, 4)), 1),
         whole=bool(m and int(m[1]) >= 3647000), heard=[l.strip() for l in heard][-3:], streams=len(heard),
         **{k: [x.get(k) for x in s] for k in ("gaps", "late", "underruns")})
print("RESULT", json.dumps(r))
P
