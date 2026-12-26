# Which core does what, with music over the network

2026-12-24, in an emulator on GitHub (`.github/workflows/cores.yml`, `tests/cores`). Not a Pi. 1.0 is unchanged.

ETA's own sender plays a test signal over a pretend cable: 48 kHz, 20 ms buffer, sends of 0.5 ms, 20 s to settle, 40 s counted, two runs of each. Every sample
that came out was checked. Raw: [core-layouts-raw.txt](core-layouts-raw.txt).

Interrupts a second, both runs, **without USB**:

| Layout | Sound program sleeps | Sound program busy |
|---|---|---|
| 1 core | 209, 210 | not possible: fast mode needs a second core |
| 2 cores, shared | 261, 253 | 128, 121 |
| **2 cores, one for sound (1.0 is the busy one)** | 312, 312 | **24, 25** |
| the same, core 0 kept awake | not run | 113, 116 |
| 4 cores, shared | 215, 247 | 137, 136 |
| 4 cores, one for sound | 244, 264 | 32, 37 |
| 4 cores, one job each: system, other programs, network, sound | 265, 257 | 33, 29 |

- **1.0's layout has the fewest.** Two more cores add 5 to 13 a second. A core for each job moves the network's 12 to 14 off core 0, but doesn't lower the total.
- **The sound was whole in all 24 runs**: no gaps, no late packets.
- The receiver noted running dry twice while counting, in one run (core 0 kept awake, round 2), though the recording was whole. Three runs had 1 or 2 from before the counting.
- In 1.0's layout core 1, for sound, had 0.1 a second at most. Core 0 had about 12 from the clock and 12 from the network.

## Per core, mean of two runs

"Between" is one core waking another.

| Layout | Core 0 | Core 1 | Core 2 | Core 3 |
|---|---|---|---|---|
| 2 cores, one for sound, busy | clock 12, network 12 | 0 | | |
| 2 cores, one for sound, sleeps | clock 202, network 10 | between 100 | | |
| 4 cores, one for sound, busy | clock 6, network 12 | 0 | clock 7, between 1 | clock 7, between 1 |
| 4 cores, one job each, busy | clock 4 | 0 | clock 3, between 1, network 13 | clock 9 |
| 4 cores, one job each, sleeps | clock 137, between 1 | between 100 | clock 1, between 1, network 10 | clock 11 |

## USB, counted apart

About 1,000 a second when busy and 100 when sleeping, always on core 0. Neither says anything about a Pi. QEMU ignores a busy player's request for no USB interrupts.
It also ignores the USB chip's limit, so for the sleeping runs `qemu_limit.py` keeps to it with a timer. **That timer is counted under "clock", up to about 100 a
second, so the sleeping figures are too high by up to that much.** Sleeping still comes out well above busy on a core of its own.

## βETA OS's "9 against 258" explained

"2 cores, one for sound, sleeps" was 9 on the Mac and about 258 on GitHub. **258 is right.** The Mac's counter asked Linux how many cores there are, and Linux leaves
out a core kept for sound. So it counted core 0 alone ("CORES 1" in its log) and missed 250 wake-ups a second on core 1. The player's own count in the same
log has them. "4 cores, one for sound" missed one core the same way, but not the sound core. This test takes the cores from the interrupt list itself.

## What was adapted, only in the test

- QEMU's DAC is USB Audio 1, 1 ms packets, no feedback. A test copy of `rx/usb.c` accepts it (`tests/cores/qemu_dac.py`). Network, timing and playing are 1.0's.
- A small first program sets the layout and counts, in place of the starter. No watchdog and no light.
- Sleeping on a core of its own needed no new mode: the program is started there.

## What only a Pi can show

USB interrupts, the real network chip's, and how steady four real cores are. Nothing here is a reason to change 1.0.

## Again, with the code after 1.2.0 (2026-12-25)

The same 24 runs, still in the emulator. **23 were whole. One was not:** "4 cores, one job each, busy", round 1, had a jump in the sound, one gap, and ran dry
twice while counting. Its second round was whole. The cause wasn't looked into; Lyte OS doesn't use that layout.

Lyte OS's own layout (2 cores, one for sound, busy) was whole both times, with 22 and 29 interrupts a second without USB, against 24 and 25 before. One of the two ran dry
once while counting, though its recording was whole. It again had the fewest.

The workflow's green mark says only that every run gave a result, not that the sound was whole: read `whole` in the raw lines.
