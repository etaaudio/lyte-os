#!/bin/sh
# Reads the finished card image back: each driver named here must be on it, the same as the one built, and turned on.
#   tests/card.sh <image> <folder of the built .dtbo files> <driver>...
# SPDX-License-Identifier: MIT
img=$1@@1M built=$2 bad=0; shift 2
for d in "$@"; do
    [ -s "$built/$d.dtbo" ] && mcopy -i "$img" "::/overlays/$d.dtbo" - | cmp -s - "$built/$d.dtbo" || { echo "not on the card as it was built: overlays/$d.dtbo" >&2; bad=1; }
    mcopy -i "$img" ::/config.txt - | tr -d '\r' | grep -qE "^dtoverlay=$d(,|\$)" || { echo "not turned on in config.txt: $d" >&2; bad=1; }
done
[ $# -gt 0 ] && [ $bad = 0 ] || exit 1
echo "ok card: its drivers are on it and turned on: $*"
