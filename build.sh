#!/bin/bash
# Builds Lyte OS. Never writes to a disk or card. On a Mac it builds in a Linux copy (setup-mac.sh); on Arm Debian 13,
# as on GitHub (.github/workflows/ci.yml), right there: it then needs sudo, git, curl, perl and QEMU 11.2 or newer.
#   ./build.sh           build/lyte-os-card.img, for Raspberry Pi Imager, and the same files in build/sdcard
#   ./build.sh test      quick checks of the settings and the ETA rules, on the Mac (the USB check runs in every build)
#   ./build.sh play      ETA's own sender plays to the receiver, in the Linux copy
#   ./build.sh mac       ETA's Mac sender plays to the receiver rules, on this Mac 
#   ./build.sh usbtest   build/lyte-os-usbtest-card.img: how late the Pi can hand over sound (docs/designs/fast-mode.md, step 2)
#   ./build.sh emulate   start the result in the emulator and check it
#   ./build.sh pi2aes    build/lyte-os-pi2aes-card.img: for the Pi2AES HAT or a USB DAC
#   ./build.sh emulate-pi2aes   start that one in the emulator, which has neither, and check it
set -euo pipefail
cd "$(dirname "$0")"
[ -f eta-protocol/common/eta_proto.h ] || git submodule update --init   # cloned without --recursive
VM=lyte
V=""
HERE=$(uname -s)
TAR=""; [ "$HERE" != Darwin ] || TAR="--no-xattrs --no-mac-metadata"
LINUX=ffa063910ce57d4d61d31097eb8e5bf2439d336c   # raspberrypi/linux rpi-6.18.y, 2026-12-22
FIRMWARE=1.20260915
SENDER=8d57061424758adc577268e5a8d7b99357355c6b   # etaaudio/eta-sender: plays to the receiver in tests, never on a card
FIRMWARE_SUMS='560ead37044d849325755d3684ac1f74654b3ce6450604a42df6dd832cda9ede  start4.elf
d181d5055daebac22513d6904fa9ce21d1e99b852cc391af095ade6f0b45c400  fixup4.dat
c7283ff51f863d93a275c66e3b4cb08021a5dd4d8c1e7acc47d872fbe52d3d6b  LICENCE.broadcom'
say() { printf '\n== %s\n' "$*"; }
die() { printf '\nStopped: %s\n' "$*" >&2; exit 1; }

run_tests() {
    mkdir -p build
    cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined tests/test_settings.c -o build/test_settings
    build/test_settings
    cc -std=c11 -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined tests/test_eta.c eta-protocol/common/eta_{proto,timeline}.c -o build/test_eta -lm
    build/test_eta
    cc -std=c11 -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined tests/test_songs.c eta-protocol/common/eta_{proto,timeline}.c -o build/test_songs -lm
    build/test_songs
    cc -std=gnu11 -O2 -Wall -Wextra -Werror tests/test_late.c -o build/test_late
    build/test_late
    python3 -I tests/quiet.py
}

get_firmware() {
    mkdir -p work/downloads/firmware
    for f in start4.elf fixup4.dat LICENCE.broadcom; do
        [ -f "work/downloads/firmware/$f" ] || curl -fsS -o "work/downloads/firmware/$f" \
            "https://raw.githubusercontent.com/raspberrypi/firmware/$FIRMWARE/boot/$f"
    done
    (cd work/downloads/firmware && shasum -a 256 -c - <<<"$FIRMWARE_SUMS") || die "a start-up file isn't the expected one"
}

get_sender() {   # its files only; it is built with our eta-protocol, not its own
    [ -d work/eta-sender ] || git clone -q https://github.com/etaaudio/eta-sender work/eta-sender
    git -C work/eta-sender rev-parse -q --verify "$SENDER^{commit}" >/dev/null || git -C work/eta-sender fetch -q || die "can't get eta-sender $SENDER"
    rm -rf build/eta-sender && mkdir -p build/eta-sender
    git -C work/eta-sender archive "$SENDER" linux mac windows/source_drv.h tests/stub_drv.c | tar xf - -C build/eta-sender
    ln -s ../../eta-protocol build/eta-sender/eta-protocol
}

to_vm() {   # to_vm [more files]
    tar cf - $TAR --exclude .git init rx eta-protocol kernel tests usbtest "$@" | vm sh -c 'rm -rf ~/lyte && mkdir ~/lyte && tar xf - -C ~/lyte'
}

play() {
    get_sender
    start_vm
    to_vm build/eta-sender
    vm bash -s <<'EOF'
set -euo pipefail
mkdir -p ~/out
cd ~/lyte/build/eta-sender/linux
c=../eta-protocol/common
gcc -O2 -std=c11 -D_GNU_SOURCE -I$c eta-send/{main,net_tx,net_tx_udp,status,player}.c ../tests/stub_drv.c \
    $c/eta_{conf,proto,timeline,clock,testsignal,format,decode,flac}.c -o ~/out/eta-send -lm -lpthread
cd ~/lyte
c=eta-protocol/common
gcc -std=gnu11 -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -DRX_IF='"eth9"' -I$c \
    rx/{main,net,eta}.c $c/eta_{proto,timeline,testsignal}.c tests/play_dac.c -o ~/out/play_rx
sudo bash tests/play.sh ~/out/play_rx ~/out/eta-send
gcc -std=gnu11 -g -O2 -Wall -Wextra -Werror -I$c tests/send_ahead.c $c/eta_{proto,timeline,testsignal}.c -o ~/out/send_ahead
sudo bash tests/play_ahead.sh ~/out/play_rx ~/out/send_ahead
# the way the card works: fast mode. Without the sanitizers, which would hold it up
gcc -std=gnu11 -g -O2 -Wall -Wextra -Werror -DRX_IF='"eth8"' -DRX_CMDLINE='"/tmp/lyte-fast.txt"' -I$c \
    rx/{main,net,eta}.c $c/eta_{proto,timeline,testsignal}.c tests/play_dac.c -o ~/out/play_fast
sudo bash tests/play_fast.sh ~/out/play_fast ~/out/eta-send
sudo bash tests/play_ahead.sh ~/out/play_fast ~/out/send_ahead fast
gcc -std=gnu11 -g -O2 -Wall -Wextra -Werror -DRX_CORE=2 -DRX_IF='"eth8"' -DRX_CMDLINE='"/tmp/lyte-fast.txt"' -I$c \
    rx/{main,net,eta}.c $c/eta_{proto,timeline,testsignal}.c tests/play_dac.c -o ~/out/play_fast2
sudo bash tests/play_group.sh ~/out/play_fast ~/out/play_fast2 ~/out/eta-send
EOF
}

vm() { if [ "$HERE" = Linux ]; then "$@"; else limactl shell --workdir / "$VM" "$@"; fi; }

start_vm() {
    [ "$HERE" != Linux ] || return 0
    command -v limactl >/dev/null || die "run: bash setup-mac.sh"
    if ! limactl list -q 2>/dev/null | grep -qx "$VM"; then
        say "Making the Linux copy (once)"
        limactl start --tty=false --name="$VM" --cpus=4 --memory=4 --disk=30 --mount-none --containerd=none template:debian-13
    else
        limactl start --tty=false "$VM" 2>&1 | tail -1
    fi
}

# Runs inside the Linux copy, in ~/lyte.
guest_build() {
    cat <<EOF
set -euo pipefail
cd ~/lyte
LINUX=$LINUX
V=$V
EOF
    cat <<'EOF'
pkgs="build-essential bison flex bc git libssl-dev musl-tools linux-libc-dev python3 patch fdisk dosfstools mtools clang lld llvm"
echo "== Programs"
OUT=~/out$V SRC=~/linux-clang make="make -s LLVM=1"   # V: "", "-usbtest" or "-pi2aes"
dacs=rx/usb.c card="" extra=""
if [ "$V" = -pi2aes ]; then dacs="rx/usb.c rx/hat.c" card=-DLYTE_HAT extra=hifiberry-digi-pro; fi
if ! dpkg -s $pkgs >/dev/null 2>&1; then
    sudo apt-get update -qq
    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends $pkgs >/dev/null
fi
mkdir -p ~/out $OUT ~/inc
# musl has no kernel headers; lend it the system's, after its own.
ln -sfn /usr/include/linux ~/inc/linux; ln -sfn /usr/include/sound ~/inc/sound; ln -sfn /usr/include/asm-generic ~/inc/asm-generic
ln -sfn /usr/include/aarch64-linux-gnu/asm ~/inc/asm
[ ! -d /usr/lib/ccache ] || export PATH=/usr/lib/ccache:$PATH   # on GitHub: ci.yml keeps what it compiled
flags="-std=c11 -O2 -Wall -Wextra -Werror -static -s -fstack-protector-strong -idirafter $HOME/inc"
musl-gcc $flags init/starter.c -o $OUT/starter
if [ "$V" != -usbtest ]; then musl-gcc $flags $card rx/{main,net,eta}.c $dacs eta-protocol/common/eta_{proto,timeline}.c -o $OUT/receiver
else musl-gcc $flags '-DRX_LABEL="lasted 10 minutes"' usbtest/usbtest.c rx/eta.c rx/net.c eta-protocol/common/eta_{proto,timeline}.c -o $OUT/receiver; fi
gcc -std=gnu11 -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined tests/test_usb.c -o ~/out/test_usb
~/out/test_usb
gcc -std=gnu11 -g -O2 -Wall -Wextra -Werror -fsanitize=address,undefined tests/test_usbfast.c -o ~/out/test_usbfast
for k in 1 4 16; do ~/out/test_usbfast $k >~/out/usbfast.$k 2>&1 & fast="${fast:-} $!"; done   # pieces of 0.125, 0.5 and 2 ms, at once
for p in $fast; do wait $p || { tail -3 ~/out/usbfast.*; exit 1; }; done
tail -qn1 ~/out/usbfast.*
gcc -std=gnu11 -g -O2 -Wall -Wextra -Werror -fsanitize=address,undefined tests/test_usbtest.c rx/eta.c rx/net.c eta-protocol/common/eta_{proto,timeline}.c -o ~/out/test_usbtest -lm
~/out/test_usbtest
gcc -std=gnu11 -g -O2 -Wall -Wextra -Werror -fsanitize=address,undefined tests/test_hat.c -o ~/out/test_hat
~/out/test_hat
gcc -std=gnu11 -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined tests/test_either.c -o ~/out/test_either
~/out/test_either
gcc -std=gnu11 -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined tests/test_starter.c -o ~/out/test_starter
~/out/test_starter
echo "== Kernel source"
if [ "$(git -C ~/linux rev-parse HEAD 2>/dev/null)" != $LINUX ]; then
    mkdir -p ~/linux && cd ~/linux
    [ -d .git ] || git init -q
    [ -s ~/lyte/linux.tar ] && tar xf ~/lyte/linux.tar || git fetch -q --depth 1 https://github.com/raspberrypi/linux $LINUX
    git checkout -q -f $LINUX
fi
[ -d $SRC ] || git -C ~/linux worktree add -q --detach $SRC $LINUX
cd $SRC
[ "$(git rev-parse HEAD)" = $LINUX ] || git checkout -q -f $LINUX
git checkout -q -f . && for p in ~/lyte/kernel/*.patch; do patch -p1 --batch --forward <"$p"; done
grep -q 'imod_interval = 16000000;' drivers/usb/host/xhci-pci.c
echo "== Kernel"
cp ~/lyte/kernel/initramfs.list . && sed -i "s#^file /init starter#file /init $OUT/starter#; s#^file /receiver receiver#file /receiver $OUT/receiver#" initramfs.list
want=$OUT/wanted.config
if [ -z "$card" ]; then cp ~/lyte/kernel/lyte.config $want
else { sed '/CONFIG_SOUND is/d' ~/lyte/kernel/lyte.config; cat ~/lyte/kernel/hat.config; } >$want; fi
$make KCONFIG_ALLCONFIG=$want allnoconfig
bad=0
while read -r l; do
    case "$l" in
    CONFIG_*) grep -qxF "$l" .config || { echo "not as wanted: $l"; bad=1; } ;;
    '# CONFIG_'*) n=${l#\# }; n=${n%% *}; ! grep -q "^$n=" .config || { echo "came back on: $n"; bad=1; } ;;
    esac
done <$want
[ $bad = 0 ] || exit 1
export KBUILD_BUILD_USER=lyte KBUILD_BUILD_HOST=lyte KBUILD_BUILD_TIMESTAMP=2026-12-22
$make -j4 Image broadcom/bcm2711-rpi-4-b.dtb overlays/disable-bt.dtbo overlays/disable-wifi.dtbo ${extra:+overlays/$extra.dtbo}
rm -rf $OUT/sdcard && mkdir -p $OUT/sdcard/overlays
cp arch/arm64/boot/Image $OUT/sdcard/lyte.img
cp arch/arm64/boot/dts/broadcom/bcm2711-rpi-4-b.dtb $OUT/sdcard/
o=arch/arm64/boot/dts/overlays
cp $o/disable-{bt,wifi}.dtbo ${extra:+$o/$extra.dtbo} $OUT/sdcard/overlays/
cp .config $OUT/kernel.config
# The Pi's start-up software applies the overlays; the emulator has none, so join them here.
scripts/dtc/fdtoverlay -i arch/arm64/boot/dts/broadcom/bcm2711-rpi-4-b.dtb -o $OUT/emulate.dtb $o/disable-bt.dtbo $o/disable-wifi.dtbo ${extra:+$o/$extra.dtbo}
musl-gcc $flags ~/lyte/tests/tick.c -o $OUT/tick   # for tick()
echo "file /init $OUT/tick 755 0 0" >$OUT/tick.list
usr/gen_init_cpio $OUT/tick.list >$OUT/tick.cpio
EOF
}

build() {
    run_tests
    say "Start-up files"
    get_firmware
    start_vm
    to_vm
    local kept="work/downloads/linux-$LINUX.tar"   # its Git data, in case the download disappears
    if [ -f "$kept" ] && [ "$(vm sh -c 'git -C ~/linux rev-parse HEAD 2>/dev/null' || true)" != "$LINUX" ]; then
        vm sh -c 'cat >~/lyte/linux.tar' <"$kept"
    fi
    guest_build | vm bash -s
    if [ ! -f "$kept" ] && [ "$HERE" != Linux ]; then
        vm sh -c 'tar cf - -C ~/linux .git' >"$kept.part" && mv "$kept.part" "$kept"
    fi
    say "SD card files"
    local at=build${V:+/${V#-}} img=lyte-os$V-card.img line
    line=$(cat boot/lyte.txt)
    [ "$V" != -usbtest ] || line="$line lyte.test=usb"
    [ "$V" != -pi2aes ] || line=$(sed 's/name=Lyte-OS/name=Lyte-Pi2AES/' boot/lyte.txt)
    rm -rf $at/sdcard && mkdir -p $at/sdcard
    vm sh -c 'tar cf - -C ~/out'$V'/sdcard .' | tar xf - -C $at/sdcard
    vm sh -c 'cat ~/out'$V'/kernel.config' >$at/kernel.config
    vm sh -c 'cat ~/out'$V'/emulate.dtb' >$at/emulate.dtb
    vm sh -c 'cat ~/out'$V'/tick.cpio' >$at/tick.cpio
    cp work/downloads/firmware/* boot/config.txt $at/sdcard/
    echo "$line" >$at/sdcard/lyte.txt
    # The HAT may name an overlay itself; ours is the one that counts.
    [ "$V" != -pi2aes ] || printf 'force_eeprom_read=0\ndtoverlay=hifiberry-digi-pro\n' >>$at/sdcard/config.txt
    # The same files as one card image: a 63 MB FAT32 partition, starting 1 MB in.
    tar cf - $TAR -C $at/sdcard . | vm sh -c 'set -e; export PATH=$PATH:/usr/sbin
        rm -rf ~/card ~/card.img; mkdir ~/card; tar xf - -C ~/card; truncate -s 64M ~/card.img
        echo "2048,,c,*" | sfdisk -q ~/card.img
        mkfs.vfat -F 32 -s 1 -n LYTE-OS -i 4c595445 --offset 2048 -h 2048 ~/card.img 64512 >/dev/null
        mcopy -s -i ~/card.img@@1M ~/card/* ::/
        cat ~/card.img' >build/$img
    (cd $at/sdcard && find . -type f | sort | xargs ls -l | awk '{print $5, $9}')
    printf '\nDone. Write build/%s to a spare SD card with Raspberry Pi Imager.\n' "$img"
}

# QEMU's Pi 4 has no USB chip: that check must fail, everything else must work.
emulate_one() {   # $1 = lyte.test value, $2 = seconds, $3... = texts that must appear
    local test="$1" at=build${V:+/${V#-}} log="build/emulate-$1$V.log" t="$2" pid miss=0 edit="" net="-nic none"; shift 2
    [ "$test" != normal ] || net="-nic socket,udp=127.0.0.1:47201,localaddr=127.0.0.1:47202"
    [ "$test" != spoiled ] || edit='s/maxcpus=2//; s/buffer_ms=20/buffer_ms=0.4/' 
    rm -f "$log"
    qemu-system-aarch64 -M raspi4b -kernel $at/sdcard/lyte.img -dtb $at/emulate.dtb \
        -append "$(sed "$edit" $at/sdcard/lyte.txt) lyte.test=$test" \
        $net -display none -monitor none -serial "file:$log" 2>"$log.err" & pid=$!
    sleep $((t * ${SLOW:-1})); kill $pid 2>/dev/null || true; wait $pid 2>/dev/null || true
    for want in "$@"; do grep -qE "$want" "$log" || { echo "MISSING in $log: $want"; miss=1; }; done
    [ $miss = 0 ] && echo "ok $log"
    return $miss
}
emulate() {
    [ -f build/sdcard/lyte.img ] || die "build first: ./build.sh"
    local a b c d q h r=0
    # A sender on the emulated cable: message and field numbers come from ETA's own list.
    python3 -I tests/hello.py 47201 47202 $(sed -nE 's/^.*ETA_(T|TAG)_(HELLO|CAPS|STATUS|VERSIONS|NAME|DEVICE_ID|OUTPUTS) *= *(0x[0-9A-Fa-f]+|[0-9]+).*/\2=\3/p' eta-protocol/common/eta_proto.h) & h=$!
    emulate_one normal 30 'ok two cores' 'ok watchdog' 'ok network port' 'FAIL USB chip' 'programs running: 2' \
        'fast mode, buffer 20 ms, user 1000' 'ok network open' 'interrupts: [0-9]+ a second' 'memory: [1-9][0-9.]* MB used of [1-9]' 'no suitable DAC found' & a=$!
    emulate_one stop 30 'receiver stopped: exit 7' 'receiver started' & b=$!
    emulate_one freeze 60 'receiver hangs: stopping it' 'receiver stopped: signal 9' & c=$!
    emulate_one spoiled 30 'FAIL two cores: cores 0-3' '1 bad setting' 'buffer 20 ms' 'NOT READY' & d=$!
    emulate_one quiet 65 'test: usb 16, net 50' 'interrupts: [0-9]+ a second' & q=$!
    wait $h || r=1; wait $q || r=1; wait $d || r=1; wait $a || r=1; wait $b || r=1; wait $c || r=1
    for t in stop freeze; do
        [ "$(grep -c 'receiver started' build/emulate-$t.log)" -ge 2 ] || { echo "not started again after: $t"; r=1; }
    done
    python3 -I tests/flood.py build/sdcard/lyte.img "$(cat boot/lyte.txt)" 47211 build/emulate-flood.log || r=1   # alone: it needs the computer
    [ $r = 0 ] || die "the emulator test failed"
    tick 10
}

# The timer interrupts of both cores, one kept busy, with the card's own kernel and start line: 100 with the tick, about 0 without.
tick() {   # $1 = the most allowed
    local at=build${V:+/${V#-}} log=build/tick$V.log pid n
    rm -f "$log"
    qemu-system-aarch64 -M raspi4b -kernel $at/sdcard/lyte.img -dtb $at/emulate.dtb -initrd $at/tick.cpio \
        -append "$(cat $at/sdcard/lyte.txt)" -nic none -display none -monitor none -serial "file:$log" & pid=$!
    sleep $((30 * ${SLOW:-1})); kill $pid 2>/dev/null || true; wait $pid 2>/dev/null || true
    n=$(sed -nE 's/^tick: ([0-9]+) timer.* core, ([0-9]+) on.*/\1 + \2/p' "$log")
    [ -n "$n" ] && [ $((n)) -le "$1" ] || die "the tick, busy core + other: ${n:-no answer}, at most $1 wanted ($log)"
    echo "ok $n timer interrupts a second, busy core + other"
}

case "${1:-}" in
'') build ;;
usbtest) V=-usbtest; build ;;
test) run_tests ;;
play) play ;;
mac) get_sender; tests/mac.sh build/eta-sender ;;
emulate) emulate ;;
pi2aes) V=-pi2aes; build ;;
emulate-pi2aes) V=-pi2aes; emulate_one hat 30 'ok two cores' 'ok network port' 'FAIL USB chip' 'no DAC: nothing on USB; no HAT: the Pi2AES was not found' 'up to [0-9]+ MB for songs' 'programs running: 2' 'interrupts: [0-9]+ a second'; tick 10 ;;
*) die "use: ./build.sh [test|play|mac|emulate|usbtest|pi2aes|emulate-pi2aes]" ;;
esac
