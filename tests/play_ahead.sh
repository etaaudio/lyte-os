#!/bin/bash
# Songs sent ahead (SPEC 10.4) to the receiver over a pretend cable: whole, with the network gone and packets lost, with little memory, and with the cable out.
# Runs in the Linux copy as root: play_ahead.sh <receiver> <send_ahead> [fast]. SPDX-License-Identifier: MIT
set -u
rx=$1 tx=$2 d=$(mktemp -d) bad=0 if=eth9 ns=lyteahead
[ "${3:-}" = fast ] && { if=eth8 ns=lyteahead2; echo "lyte.fast=1 lyte.buffer_ms=20" >/tmp/lyte-fast.txt; }
ip netns add $ns
ip link add $if type veth peer name $if netns $ns
ip link set $if up; ip -n $ns link set $if up; ip -n $ns link set lo up
trap 'kill $R 2>/dev/null; ip link del $if; ip netns del $ns; rm -rf "$d"' EXIT
sleep 2
sync; echo 3 >/proc/sys/vm/drop_caches   # Lyte OS has no files to keep in memory
chrt -f 50 $rx </dev/null >"$d/rx" 3>/dev/null & R=$!
sleep .5
grep 'songs' "$d/rx" || { echo "FAILED: it can't store songs"; tail -5 "$d/rx"; bad=1; }
song() {   # song <what> <frames at least> <silent frames at most> <seconds> [more for send_ahead]
    local what=$1 least=$2 most=$3 r n; shift 3
    ip netns exec $ns "$tx" $if "$@" >"$d/tx" || bad=1
    sleep .3; r=$(grep PLAYED "$d/rx" | tail -1); n=$(sed 's/.*: \([0-9]*\) frames.*/\1/' <<<"$r")
    echo "$what:"; sed 's/^/  /' "$d/tx"; echo "  $r"
    [[ $r == *" 0 wrong, "* ]] && [ "${n:-0}" -ge "$least" ] && [ "$(sed 's/.*wrong, \([0-9]*\) silent.*/\1/' <<<"$r")" -le "$most" ] || { echo "FAILED: $what"; bad=1; }
}
song "a whole song" 478000 0 10
song "5 packets of 100 lost" 382000 0 8 0 0 50
song "3.5 s without a network" 478000 0 10 1.5 3.5
( sleep 2.6; ip -n $ns link set $if down; sleep 2; ip -n $ns link set $if up ) &
song "the cable out for 2 s" 478000 0 10
wait $!
kill $R
[ $bad = 0 ] && echo "ok songs sent ahead"
exit $bad
