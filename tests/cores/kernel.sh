#!/bin/bash
# kernel.sh <work folder>: Lyte OS's kernel with what QEMU's "virt" machine needs, and its two programs, in ./cores-out. Arm Linux; see .github/workflows/cores.yml.
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "$0")/../.."
top=$PWD out=$PWD/cores-out w=$1
mkdir -p "$out" "$w"
sha=$(sed -n 's/^LINUX=\([0-9a-f]*\).*/\1/p' build.sh)
python3 -I tests/cores/qemu_dac.py rx/usb.c "$w/usb.c"
f="-std=c11 -O2 -Wall -Wextra -Werror -static -s -fstack-protector-strong" c=eta-protocol/common
gcc $f -Irx -I$c rx/{main,net,eta}.c "$w/usb.c" $c/eta_{proto,timeline}.c -o "$w/receiver"
gcc $f -Wno-unused-function -Wno-unused-variable tests/cores/init.c -o "$w/init"
if [ ! -f "$out/Image" ]; then
    [ -d "$w/linux" ] || { git init -q "$w/linux"; git -C "$w/linux" fetch -q --depth 1 https://github.com/raspberrypi/linux "$sha"; git -C "$w/linux" checkout -q FETCH_HEAD; }
    cd "$w/linux"
    git checkout -q -f .
    for p in "$top"/kernel/*.patch; do patch -s -p1 --batch --forward <"$p"; done
    python3 -I "$top/tests/cores/qemu_limit.py" drivers/usb/host/xhci-ring.c
    { grep -v INITRAMFS_SOURCE "$top/kernel/lyte.config"; printf 'CONFIG_%s=y\n' PCI_HOST_GENERIC VIRTIO_MENU VIRTIO_PCI NET_CORE VIRTIO_NET; } >want
    make -s LLVM=1 KCONFIG_ALLCONFIG=want allnoconfig
    for o in PCI_HOST_GENERIC VIRTIO_NET LTO_CLANG_FULL HZ_100 NO_HZ_FULL PREEMPT NET_RX_BUSY_POLL; do grep -qx "CONFIG_$o=y" .config || { echo "not as wanted: $o"; exit 1; }; done
    make -s LLVM=1 -j"$(nproc)" Image
    cp arch/arm64/boot/Image "$out/"
    gcc -O2 -o "$out/gen_init_cpio" usr/gen_init_cpio.c
fi
printf 'dir /dev 0755 0 0\nnod /dev/console 0600 0 0 c 5 1\ndir /proc 0755 0 0\ndir /sys 0755 0 0\nfile /init %s 0755 0 0\nfile /receiver %s 0755 0 0\n' "$w/init" "$w/receiver" >"$w/list"
"$out/gen_init_cpio" "$w/list" >"$out/i.cpio"
ls -l "$out"
