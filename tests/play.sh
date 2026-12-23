#!/bin/bash
# ETA's own Linux sender plays to the Lyte OS receiver over a pretend cable, as a PC would (UDP).
# Runs in the Linux copy as root: play.sh <receiver> <eta-send>. SPDX-License-Identifier: MIT
set -u
rx=$1 tx=$2 d=$(mktemp -d) bad=0
ip netns add lytepc
ip link add eth9 type veth peer name eth9 netns lytepc
ip link set eth9 up; ip -n lytepc link set eth9 up; ip -n lytepc link set lo up
trap 'kill $R 2>/dev/null; ip link del eth9; ip netns del lytepc; rm -rf "$d" /etc/netns/lytepc' EXIT
sleep 2
figures() { local i=0; while sleep 1; do printf 'interrupts/s:%d' $((i++)) || break; done; }   # as the starter's, but ten times as often
chrt -f 50 $rx < <(figures 2>/dev/null) >"$d/rx" 3>"$d/beats" & R=$!
sleep .5
send() { ip netns exec lytepc "$tx" --iface eth9 --udp --device-id-file "$d/${id:-pc}" "$@" >"$d/${id:-pc}.log" 2>&1; }
wrong() { echo "FAILED: $*"; tail -4 "$d/${id:-pc}.log" | cut -c1-200; tail -5 "$d/rx"; bad=1; }
last() { sleep .5; grep PLAYED "$d/rx" | tail -1; }
late() { local l=${1##*woken up to }; [ "${l%%.*}" -ge 3 ]; }   # later than the 3 ms the receiver keeps in hand: not a fair test
for f in "S16_LE 44100" "S24_3LE 48000" "S32_LE 96000" "S32_LE 384000" "S16_LE 44100"; do   # the sender starts anew each time
    set -- $f
    for try in 1 2 3; do
        before=$(grep -c PLAYED "$d/rx")
        send --format "$1" --rate "$2" --seconds 3 --testsignal 7
        r=$(last); echo "$r"
        [[ $r == *" dry 0"* ]] || late "$r" || break
        [[ $r == *" dry 0"* ]] && break
        echo "  this computer woke too late: once more"
    done
    [ "$(grep -c PLAYED "$d/rx")" = $((before + 1)) ] || wrong "$f: expected one unbroken stream"
    n=$(sed 's/.*: \([0-9]*\) frames.*/\1/' <<<"$r")
    [ "${n:-0}" -ge $(($2 * 3 - 1100)) ] || wrong "$f: too short"
    [[ $r == *" 0 wrong, 0 silent inside, dry 0"* ]] || wrong "$f: not exact"
    [ "$(sed 's/.*dry [0-9]*, \([0-9]*\) wake.*/\1/' <<<"$r")" -lt 130 ] || wrong "$f: too many wake-ups"
done
echo "sender: $(grep 'level' "$d/pc.log" | tail -1 | cut -c1-120)"
# Another computer may play too, and still can after the cable was pulled.
mkdir -p /etc/netns/lytepc && tr 0-9a-f 1-9a-f0 </etc/machine-id >/etc/netns/lytepc/machine-id   # another computer
id=pc2
for when in "another PC" "after the cable was pulled"; do
    before=$(grep -c PLAYED "$d/rx")
    send --format S16_LE --rate 44100 --seconds 1 --testsignal 7
    r=$(last); echo "$when: $r"
    [ "$(grep -c PLAYED "$d/rx")" = $((before + 1)) ] && [[ $r == *" 0 wrong, 0 silent"* ]] || wrong "$when: no music"
    [ "$when" = "another PC" ] && { ip -n lytepc link set eth9 down; sleep .5; ip -n lytepc link set eth9 up; sleep 2; }
done
# The buffer changed by the sender while it plays, as `b` in eta-tui does; then a whole stream at that level.
for ms in 15 10; do
    for try in 1 2 3; do
        ( sleep 1.5; python3 -I -c 'import socket, sys
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.sendall(b"rx buffer " + sys.argv[2].encode() + b"\n"); s.recv(4096)' "$d/ask" $ms ) &
        send --status-socket "$d/ask" --format S16_LE --rate 44100 --seconds 4 --testsignal 7
        wait $!
        sleep .5; grep PLAYED "$d/rx" | tail -2 | sed "s/^/  changing to $ms ms: /"
        [ $try -gt 1 ] || [ "$(grep PLAYED "$d/rx" | tail -2 | grep -c '44100 Hz.* 0 wrong, 0 silent')" = 2 ] || wrong "$ms ms: before and after the change"
        before=$(grep -c PLAYED "$d/rx")
        send --format S16_LE --rate 44100 --seconds 3 --testsignal 7
        r=$(last); echo "$ms ms buffer: $r"
        [[ $r == *" dry 0"* ]] && break
        late "$r" || break
        echo "  this computer woke too late: once more"
    done
    [ "$(grep -c PLAYED "$d/rx")" = $((before + 1)) ] && [[ $r == *" 0 wrong, 0 silent inside, dry 0"* ]] || wrong "$ms ms: not exact"
    echo "sender: $(grep 'level' "$d/pc2.log" | tail -1 | cut -c1-120)"
done
[ $bad = 0 ] && echo "ok ETA's own sender"
exit $bad
