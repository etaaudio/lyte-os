#!/bin/bash
# Two receivers in sync (SPEC 10.3): ETA's own Linux sender plays to two copies of the receiver, whose pretend DACs run 60 ppm fast and
# 40 ppm slow, over a pretend switch. When does each play the same frame? This copy of Linux isn't a Pi and pauses now and then, so the
# middle of all samples counts. Runs as root: play_group.sh <receiver> <the same, on core 2> <eta-send>. SPDX-License-Identifier: MIT
set -u
tx=$3 d=$(mktemp -d) bad=0
trap 'kill $(jobs -p) 2>/dev/null; for i in 1 2; do ip netns del lyteg$i; done 2>/dev/null; ip link del ethg 2>/dev/null; ip link del lygbr; rm -rf "$d"' EXIT
ip link add lygbr type bridge; ip link set lygbr up
ip link add ethg type veth peer name ethgp; ip link set ethgp master lygbr; ip link set ethgp up; ip link set ethg up
for i in 1 2; do
    ip netns add lyteg$i
    ip link add lyg$i type veth peer name eth8 netns lyteg$i
    ip link set lyg$i master lygbr; ip link set lyg$i up
    ip -n lyteg$i link set lo up; ip -n lyteg$i link set eth8 up
    ip -n lyteg$i link add eth0 type dummy   # each one's own number comes from this
done
sleep 2
for set in "20 20 48000" "20 40 48000" "40 20 96000"; do   # buffers of the two, sample rate
    set -- "$1" "$2" "$3" $set
    ok=0
    for try in 1 2 3; do   # a stall of this computer can run a DAC dry: worth another try
        for i in 1 2; do
            b=$4 ppm=60 rx=$1; [ $i = 2 ] && b=$5 ppm=-40 rx=$2
            echo "lyte.fast=1 lyte.name=rx$i lyte.buffer_ms=$b" >/tmp/lyte-fast.txt
            DAC_PPM=$ppm ip netns exec lyteg$i chrt -f 50 $rx </dev/null >"$d/rx$i" 2>&1 3>/dev/null & eval "R$i=$!"
            sleep .5
        done
        taskset -c 3 chrt -f 40 "$tx" --iface ethg --udp --device-id-file "$d/pc" --format S32_LE --rate $6 --receivers rx1,rx2 --seconds 12 --testsignal 7 >"$d/pc.log" 2>&1
        sleep .5
        kill $R1 $R2; wait $R1 $R2 2>/dev/null
        python3 -I - "$d/rx1" "$d/rx2" $6 "$4 and $5 ms" <<'P' && ok=1
import statistics, sys
a, b = ([tuple(map(int, l.split()[1:])) for l in open(f) if l.startswith("AT ")] for f in sys.argv[1:3])
rate = int(sys.argv[3]); off = []
for t, n in a:
    if t < a[0][0] + 4e9 or not b: continue   # the first seconds bring them together
    u, m = min(b, key=lambda x: abs(x[0] - t))
    off.append((u - t - (m - n) * 1e9 / rate) / 1000)
mid = statistics.median(off) if off else 1e9
near = sum(abs(o) < 200 for o in off) * 100 // max(1, len(off))
print("%s, %d Hz: %.0f us apart in the middle of %d samples, %d%% of them within 200 us" % (sys.argv[4], rate, mid, len(off), near))
sys.exit(not (len(off) > 80 and abs(mid) < 100))
P
        grep -h '^GROUP\|^PLAYED' "$d/rx1" "$d/rx2" | sed 's/^/   /'
        grep 'sync error' "$d/pc.log" | tail -1
        [ $ok = 1 ] && break
        for f in rx1 rx2 pc.log; do tail -n 8 "$d/$f"; done
    done
    [ $ok = 1 ] || bad=1
done
[ $bad = 0 ] && echo "ok two receivers in sync, with ETA's own sender"
exit $bad
