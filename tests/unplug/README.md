# Pulling the DAC out, on an emulated USB chip

Not part of `./build.sh`: run it when `kernel/0002` or `kernel/0004` changes.

- `init.c`: the only program in the emulated computer. Plays, waits for the DAC to be pulled out, and looks for it again, three times.
- `probe.py`: changes a kernel tree that has the patches: keeps to the chip's limit on interrupts, which QEMU ignores, stops at a flood of
  interrupts, and adds `lyte_race=1` and `lyte_old=1`, which take the two fixes out again.
- `run.py <name> "<kernel options>" [hub]`: one run, 25 s. Wants `Image` (QEMU's `virt` machine with PCI, xHCI and usbfs) and `i.cpio`
  (`init.c` as `/init`, and `/dev/console`) in the current folder. The result is in `<name>.log`: three times "BACK" and "TEST END" is a pass.
