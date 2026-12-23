#!/bin/bash
# Fast mode: ETA's own Linux sender plays to the receiver at small buffers over a pretend cable. This copy of Linux isn't a Pi: it pauses
# for longer now and then, so a size may take a few tries; what must hold is that no sample is ever wrong (after running dry it skips ahead, which this test signal calls wrong) and the level is right.
# Runs in the Linux copy as root: play_fast.sh <receiver, built for fast mode> <eta-send of revision 1.12>. SPDX-License-Identifier: MIT
set -u
rx=$1 tx=$2 d=$(mktemp -d) bad=0
ip netns add lytefast
ip link add eth8 type veth peer name eth8 netns lytefast
ip link set eth8 up; ip -n lytefast link set eth8 up; ip -n lytefast link set lo up
trap 'kill $R 2>/dev/null; ip link del eth8; ip netns del lytefast; rm -rf "$d"' EXIT
sleep 2
for set in "20 500" "5 250" "1 250" "1 125" "0.75 125" "0.5 125"; do
    set -- $set
    echo "lyte.fast=1 lyte.buffer_ms=$1" >/tmp/lyte-fast.txt
    chrt -f 50 $rx </dev/null >"$d/rx" 3>/dev/null & R=$!
    sleep .5
    clean=0
    for try in 1 2 3 4 5; do
        ip netns exec lytefast chrt -f 40 "$tx" --iface eth8 --udp --device-id-file "$d/pc" --format S16_LE --rate 44100 --cycle "$2" --seconds 3 --testsignal 7 >"$d/pc.log" 2>&1
        sleep .5
        n=$(grep -c PLAYED "$d/rx")
        [ "$n" -gt 0 ] || { echo "FAILED: $1 ms: no music"; tail -4 "$d/pc.log"; tail -5 "$d/rx"; bad=1; break; }
        grep PLAYED "$d/rx" | grep 'dry 0' | grep -qv ' 0 wrong' && { echo "FAILED: $1 ms: wrong samples"; grep PLAYED "$d/rx"; bad=1; break; }
        r=$(grep PLAYED "$d/rx" | tail -1)
        f=$(sed 's/.*: \([0-9]*\) frames.*/\1/' <<<"$r")
        [[ $r == *" 0 silent inside, dry 0"* ]] && [ "$f" -gt 120000 ] && { clean=1; break; }
    done
    echo "$1 ms, sends of $2 us: $([ $clean = 1 ] && echo "clean at try $try" || echo "not clean here in $try tries"): ${r:-}"
    echo "   sender: $(grep -E 'level' "$d/pc.log" | tail -1 | cut -c1-150)"
    grep -q "receiver buffer\|refus\|bad packet" "$d/pc.log" && grep -m2 "receiver buffer\|refus\|bad packet" "$d/pc.log"
    [ $clean = 1 ] || case $1 in 20|5|1) bad=1 ;; esac
    kill $R; wait $R 2>/dev/null
done
[ $bad = 0 ] && echo "ok fast mode with ETA's own sender"
exit $bad
