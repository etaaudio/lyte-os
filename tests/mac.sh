#!/bin/bash
# ETA's real Mac sender finds, pairs with and plays to Lyte OS's receiver rules over UDP, all on this Mac.
# Two copies share its address, as ETA and BAE do. mac.sh <eta-sender's files>. SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "$0")/.."
E=$1 O=build/mac P=$PWD/eta-protocol/common
rm -rf $O; mkdir -p $O
cc -std=gnu11 -g -O1 -Wall -Wextra -Werror -I"$P" tests/mac_rx.c rx/eta.c "$P"/eta_{proto,timeline,testsignal}.c -o $O/rx
# its list of interfaces and its raw filter are left out: it only sees the loopback one, whose raw side is a stand-in
cc -std=c11 -g -O2 -I"$P" -I"$E/mac/Shared" -I"$E/mac/Daemon" -Diface_scan=real_iface_scan -Dbpf_set_peer=real_set_peer -c "$E/mac/Daemon/transport_bpf.c" -o $O/bpf.o
D=$(ls "$E"/mac/Daemon/*.c | grep -v 'etad_main\|status_sock\|transport_bpf' | sed 's|.*/||')
(cd "$E/mac/Daemon" && cc -std=c11 -g -O2 -I"$P" -I../Shared -I. $D "$P"/eta_{proto,timeline,clock,format,histo,conf,testsignal,decode,flac}.c \
    "$OLDPWD/tests/mac_tx.c" "$OLDPWD/$O/bpf.o" -framework CoreFoundation -framework SystemConfiguration -framework AudioToolbox -o "$OLDPWD/$O/tx")
once() {
    rm -rf $O/a $O/b; mkdir $O/a $O/b
    $O/rx 18 >$O/rx.log 2>&1 & R=$!
    $O/tx $O/a 5 16 48000 6 11 >$O/a.log 2>&1 & A=$!    # starts first ...
    $O/tx $O/b 8 24 96000 4 8 >$O/b.log 2>&1 & B=$!     # ... and this one, on the same computer, takes over
    trap 'kill $R $A $B 2>/dev/null || true' EXIT
    wait $A && wait $B && wait $R || { why="a program stopped"; return 1; }
    trap - EXIT
    why="not over UDP"; for s in a b; do grep -q '"binding":"udp","current":true' $O/$s.log || return 1; done
    why="the first was not told"; grep -q 'ERROR 0x0009' $O/a.log || return 1
    why="one of them did not play"; for f in "48000 Hz 16" "96000 Hz 32"; do grep -q "^PLAYED $f bit" $O/rx.log || return 1; done
    why="the sound was not exact"; ! grep '^PLAYED' $O/rx.log | grep -qv ' 0 wrong, 0 silent' || return 1
}
for try in 1 2 3; do   # a busy Mac can hold up a sender; that shows as underruns, and is worth another try
    if once; then
        grep '^PLAYED' $O/rx.log
        echo "ok ETA on the Mac over UDP: two senders on one computer, the newest wins (try $try)"
        exit 0
    fi
    echo "try $try: $why; sender stalls: $(cat $O/[ab].log | grep -o '"overwrites\|"underruns":[0-9]*' | tr '\n' ' ')"
done
tail -n 30 $O/*.log
exit 1
