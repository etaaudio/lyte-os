# Interrupts on the Pi: readings for our testing

Not shown in any app (the owner's decision, 2026-12-23). Limit: under 200 a second in normal mode.

## Measured on the real Pi

2026-12-23, Pi 4, Eitr 2, over the cable from the Mac, one sender. `eta rx output`, each reading an average over 10 seconds.

| Buffer | Send cycle | State | Total | arch_timer | xhci_hcd | eth0 | rests / stops |
|---|---|---|---|---|---|---|---|
| 10 ms | 0.25 ms | nothing playing | 323 | 201 | 100 | 22 | 93 / 91 |
| 10 ms | 0.25 ms | playing 192 kHz | 322-323 | 201 | 99-100 | 22 | 81-92 / 80-90 |
| 10 ms | 0.5 ms | playing 44.1 kHz | 322 | 201 | 99 | 22 | 93 / 91 |
| 20 ms | 0.25 ms | playing | **223** | 101 | 100 | 23 | 93 / 91 |
| 2 ms, fast card | 0.125 ms | playing 44.1 kHz | 246-255 | 111-119 | 100 | 31-33 | 122-128 / 114-126 |

Left out: one reading of 266 taken while the buffer was probably being changed. Memory 89.2 to 89.4 MB, 2 programs, start-up 3.6 s.

### All 40 combinations

2026-12-23, 09:10 to 09:26, `tests/measure.py`, 22 s each, playing; 44.1 kHz, except 192 kHz at 14 ms with 1 to 4 ms sends and 16 ms
with 0.25. Total interrupts a second:

| Buffer | 0.25 ms sends | 0.5 | 1 | 2 | 4 |
|---|---|---|---|---|---|
| 10 ms | 323 | 323 | 323 | 323 | 347 |
| 12 ms | 323 | 323 | 321 | 322 | 337 |
| 13 ms | 319 | 323 | 323 | 284 | 297 |
| 14 ms | 223 | 223 | 243 | 272 | 293 |
| 16 ms | 223 | 225 | 223 | 223 | 223 |
| 20 ms | 223 | 223 | 223 | 223 | 223 |
| 30 ms | 223 | 223 | 223 | 223 | 223 |
| 50 ms | 223 | 223 | 223 | 223 | 224 |

- **16 ms and more: always about 223** (one 225, one 224), whatever the send cycle. More buffer saves nothing further.
- 10 to 13 ms: about 320, up to 347 with 4 ms sends. No gaps in any of the 40.
- 14 ms is the edge: 223 with 0.25 and 0.5 ms sends, 243 to 293 with longer ones. The worked-out table below says 0 extra up to 2 ms
  sends, so it is too kind there. The rate also changed to 192 kHz in those three rows, so which of the two did it isn't known.
- Only the timer moves. The USB chip (99-100) and the network port (22-23) stay the same in every row.
- One 10 s reading each: a difference of a few between two rows means nothing.

**Older readings** (2026-12-22, 20 ms, no sources): 206 with nothing playing, 213 playing, 224 with the Mac on Wi-Fi. Why these
are lower than 223 isn't known.

**What counting costs:** read from the code, not measured: under 1 a second. The Pi counts every 10 seconds at a wake-up it
makes anyway, then sends each sender one message. `eta rx output` asks only the Mac.

## Worked out: extra timer wake-ups

`python3 tests/wakes.py` runs the receiver's own code in pretend time. With 0.25 ms sends, while playing:

| Buffer | Extra a second | Total, if the rest stays at 223 |
|---|---|---|
| 10 to 12 ms | 100 | 323 |
| 13 ms | 0 to 100, 35 on average | 223 to 323 |
| 14 ms and more | 0 | 223 |

- It agrees with the two measured sizes: 100 more at 10 ms than at 20.
- Cause: under about 14 ms the sound would run out before the DAC's next 10 ms wake-up, so the receiver sets a timer in between.
  With nothing playing it keeps 2 ms less than the buffer, so there it takes about 16 ms (from the code, not run).
- Send cycles of 0.5 to 2 ms change it only at 12 and 13 ms; 4 ms sends need 16 ms of buffer. Measured above: 14 ms is less clear-cut than this.

**Don't use interrupts per send.** The total hardly changes with the send cycle, so more sends only make each one look cheaper.

## The Clang card (2026-12-23)

91 readings at 44 combinations of buffer and send cycle: **138 to 148 a second in all of them** (USB 100, Ethernet 20-23, timer
16-23), 92 MB. The notick card had 153-155 at 20 ms with 0.5 ms sends; most of that difference is Ethernet (31-33 there), which isn't
explained, so it isn't shown to be Clang's doing.

How it played: gaps plus times the DAC ran dry, in 20 seconds, the worst run: green 0, yellow 1 to 9, orange 10 to 99, red 100 or more, "-" not
possible (under two sends). Most were run twice or three times. Runs made while other tests loaded the Mac were left out where
there was another one.

| Buffer | 0.125 ms sends | 0.25 | 0.5 | 1 | 2 | 4 |
|---|---|---|---|---|---|---|
| 0.5 ms | red | red | - | - | - | - |
| 0.75 ms | red | red | - | - | - | - |
| 1 ms | orange | orange | orange | - | - | - |
| 2 ms | yellow | orange | red | red | - | - |
| 3 ms | yellow | yellow | green | yellow | - | - |
| 5 ms | orange | green | green | yellow | red | - |
| 10 ms | yellow | green | green | yellow | yellow | green |
| 14 ms | green | green | yellow | yellow | yellow | green |
| 20 ms | green | green | green | yellow | yellow | green |
| 50 ms | green | green | green | green | green | green |

20 ms with 0.5 ms sends: nothing missing in 5 minutes. 5 ms with 2 ms sends: 5,036 gaps once, none the next time; not explained.

## Still open

About 100 timer interrupts a second at 20 ms, one for each DAC wake-up. `stops` is close to `rests`, so Linux's clock does stop
when the Pi rests. The cause isn't known.

## Guess: the lowest possible (2026-12-23, not measured)

- **With ETA's settings only:** 223, normal card, 16 ms or more. The send cycle doesn't change it. Fast card: about 250 at every size.
- **Fast card's timer (111-119):** probably Linux's 100-a-second tick on the core that never sleeps (`CONFIG_HZ_100`, `NO_HZ_IDLE`).
  If so, `NO_HZ_FULL` on that core could bring the total to about 150.
  **Emulator, 2026-12-23** (`tests/tick.c`, one core kept busy, no USB chip): today's card 99 on the busy core and 0 on the other;
  `NO_HZ_FULL` alone 0 and 99, so it only moved; with `kernel/0003-tick-let-both-cores-stop.patch` 0 and 4.
  Every card has it since 2026-12-23.
  **On the Pi, 2026-12-23:** 146 idle, 152-162 playing. At 20 ms with 0.5 ms sends 153-155 (USB 100, Ethernet 31-33, timer 20-21), 92 MB,
  0 gaps and 0 late packets after 281 s of music, level 20.35 ms, -0.96 ppm.
- **Fast card at 500 ms, 4 ms sends, on the Pi:** 242-249 (timer 110-113, USB 100, Ethernet 30-33), no gaps in a minute. Same as at 2 ms.
- **Normal card:** USB reports every 20 ms instead of 10 would make 50 USB interrupts. If the unexplained timer interrupts follow the
  DAC wake-ups, they halve too: about 125 in total. It needs a buffer of about 26 to 30 ms, over the 20 ms goal.

## Ethernet: 19 to 33 a second (2026-12-23)

| Card and state | eth0 |
|---|---|
| Notick, nothing playing | 19 |
| Normal, playing or not | 22-23 |
| Fast and notick, playing | 30-33 |

The send cycle doesn't change it (0.125 and 4 ms: the same), so it isn't the music's packets: the receiver collects those itself, with the
chip's interrupts off. Likely, not measured: about 20 a second are the 50 ms limit on keeping them off (`gro_flush_timeout`), and the rest
the Pi's own reports to the sender leaving. In normal mode those fall together with the shared wake-up more often.

## The sound core collects (2026-12-23)

- **USB:** the sound core never sleeps, so it collects finished sound itself, once a millisecond. The chip is told not to interrupt for
  it (`kernel/0004-*.patch`). If nobody collects for 50 ms, new sound interrupts again. Plugging, unplugging and running dry always do.
- **On the Pi:** 142 before, 41-42 after; reports every 16 ms gave 106. Nothing missing in 10 minutes. `docs/designs/quiet-test.md`.
- **Ethernet and timer:** keeping the network chip quiet for 500 ms instead of 50 changed neither (22 and 18), so the guess above, that
  the limit causes them, was wrong. It stays at 50.
- `core1` in the list counts the interrupts that reach the sound core. It takes the place of `stops`.

## What is left on core 0: Ethernet 22, timer 18 (2026-12-24, emulator only)

Four runs of 10 s each, traced, 44.1 kHz, 20 ms, sends of 0.5 ms, a pretend HAT for a DAC. Interrupts a second on core 0:

| | Ethernet out | Timer |
|---|---|---|
| As it is, 10 reports a second to the sender | 10.1 | 23.2 |
| 1 report a second | 3.2 | 22.8 |
| Linux's TCP orphan timer off | 10.0 | 22.9 |
| Both | 3.0 | 23.2 |

- **Ethernet follows the reports the Pi sends.** On the Pi the network chip interrupts whenever everything has been sent (from its
  driver). 20 reports a second to two paired senders (ETA and BAE on one Mac) and about 2 for checking the cable would make the 22.
  Whether two senders were paired when 22 was measured isn't written down, so this is likely, not proven.
- **The timer: two guesses were wrong.** Neither the reports nor the TCP timer cause it. That one goes off 8 times a second, but only
  when the core is awake anyway.
- The timer's 23 here is not the Pi's 18: with no watchdog or green light in the emulator, the starter wakes 8 times a second, on the Pi once.
  Only a trace on the Pi can name the Pi's timers.
- Idea for Ethernet, not built: clean up after a report when the next one is sent, and let the chip interrupt only when its queue is full.

## The Ethernet test card, before the Pi (2026-12-24)

Branch `test-ethernet`, not for a release. A minute by turns: 30 s as 1.0, 30 s with sent packets collected when the next one goes out; then core 0's timers by name.

- **QEMU's Pi 4** (the Pi's network chip, no USB): Ethernet 15 a second as 1.0, 4 to 5 with the fix, the same 10 or 11 packets sent. At most 1 sent packet waiting, also in a
  flood and after 6 s of silence. In the second flood Ethernet was 2,457 a second as 1.0 and under 5 with the fix.
- **Not tested:** a full send queue with the fix on. The emulated chip sends at once, so it never filled.
- **Failed first:** the wrong driver name, so the fix could not have been switched on; and a flood check that asked for more answers than the emulated Pi can give.
- **Whole sound**, on the other emulated computer (another network chip, so this tests the timer list and not the fix): 9 of 10 runs whole. One lost 38 packets when
  sound and network stopped together for about 65 ms. Then 8 runs beside 8 of 1.0's kernel: all 16 whole. One of 1.0's had a stop of about 200 ms before the music.
  GitHub's computer pausing fits that, but isn't proven.
- **Only the Pi can show** the real count, and real music with the fix on.

### On the Pi (2026-12-24)

Real music from ETA on the Mac over the cable, 44.1 kHz, 20 ms buffer, sends of 0.5 ms, 3 minutes. Raw: [ethernet-pi-raw.json](designs/ethernet-pi-raw.json).
The first window after each switch is left out.

| Interrupts a second | As 1.0 | With the fix |
|---|---|---|
| **Total** | **51** | **21** |
| Ethernet | 32 | 2 |
| Timer | 17.5 | 17.5 |

- 6 windows as 1.0 and 4 with the fix, 10 s each. Nothing missing, late or dry. At most 1 sent packet waiting.
- The card sent 30 packets a second, not the 20 we expected; who the third is wasn't checked. Ethernet follows the packets, so 1.0's total depends on it, the fix's hardly.
- **Core 0's timer, by name:** the tick 15.8 a second; `rcu_preempt` 4; the starter 1; six others 1 or less each. `tcp_orphan_update` 4 and `vmstat_shepherd` 1 only run
  when something else has woken the core, which is why turning the first one off changed nothing before.
- The likely reason for the tick, read in the code and not yet measured: core 0 can't stop its tick while clean-ups (RCU callbacks) wait. The next card, branch
  `test-timer`, saves those up (`RCU_LAZY`, `rcu_nocbs=0-1`).

### The timer test card, before the Pi (2026-12-24)

Branch `test-timer`, not for a release: the Ethernet fix always on, and the kernel's clean-ups (RCU) at once or saved up, by turns.

- **QEMU's Pi 4:** about 105 interrupts a second at once, 59 saved up. Its timer is far busier than a Pi's.
- **Whole sound, GitHub,** core 0's clock a second, mean of 10 runs each: 13.8 at once, 8.8 saved up. Total without USB 26 and 21 (no Ethernet fix there: another network chip).
- **Sound lost:** switching every 10 s, 1 run of 8 (55 packets in 5 s, while saved up); 1.0's kernel beside it 0 of 8. Then 10 runs saved up throughout: 0. At once throughout: 1 of 10 (4 ms).
  So the clean-ups are not the likely cause.
- **Not settled:** the test cards' kernel lost sound in 3 of 38 runs, 1.0's in 0 of 18 with this layout. That could be chance, or the list of timers, which only the test cards have.
- **Not explained:** in the first emulator check both runs, side by side on a busy Mac, sent about 4 of 10 reports fewer in the window after the switch. It didn't come back in 3 later switches.

### The timer test card on the Pi (2026-12-24)

Real music from ETA on the Mac over the cable, 44.1 kHz, 20 ms buffer, sends of 0.5 ms, 3 minutes, the Ethernet fix always on. Raw: [timer-pi-raw.json](designs/timer-pi-raw.json).
The first window after each switch is left out.

| Interrupts a second | Clean-ups at once | Saved up |
|---|---|---|
| **Total, mean** | **21.4** | **18.8** |
| Total, each window | 23, 23, 20, 22, 19 | 19, 25, 17, 18, 16, 18 |
| Ethernet | 2.0 | 2.0 |
| Timer | 18.4 | 15.0 |

- Nothing missing, late or dry at the receiver. The Mac itself was busy (load 15 to 24) and noted 5 late sends in ETA; the 20 ms buffer covered them.
- **A small gain, and not certain:** 2.6 fewer, with one window of 25 among the saved-up ones. The direction is the same as in the emulator.
- It is less than the 5 hoped for. `rcu_preempt` still goes off about 4 times a second with the clean-ups saved up half of the time, so something still asks for them at once. Not looked into.
- With both: 51 to about 19. FreeBSD (βETA OS) had 16 at the same settings, on another day.

### 1.1, before the Pi (2026-12-24)

Branch `quieter-core0`: 1.0 with both changes and nothing of the test cards. Not released.

- **Whole sound, GitHub:** 10 of 10 runs, and 10 of 10 of 1.0 beside them. Core 0's clock 9.3 a second against 12.9. The list of timers, which the test cards had and 1.1 has not,
  may have been what lost sound in 3 of their 38 runs; not proven.
- **QEMU's Pi 4:** 56 interrupts a second against 114 of 1.0.
- **A full send queue:** a special build counted the queue as full after every packet. 11,088 answers a second, about 4,560 Ethernet interrupts, reports back after the flood and after
  5 s of silence. The emulated chip sends at once, so a real queue that stays full is still untested.
- **Fresh review of the network change:** nothing broken found, from reading only. It needs `BQL` and `CONFIG_PACKET` off; the build now insists.
- **Failed once:** the figures came too late for the start-up check, with six emulators at once on a busy Mac. Alone, 1.0 and 1.1 both took 21 s. The whole set then passed.

### 1.1 on the Pi (2026-12-24)

The try card, real music from ETA on the Mac over the cable, 44.1 kHz, 20 ms buffer, sends of 0.5 ms, 150 s. Raw: [lyte-1.1-pi-raw.json](designs/lyte-1.1-pi-raw.json).

- **17.5 interrupts a second** on average, 15 to 20 in 15 reports: timer 13.9, Ethernet 2, between the cores 1.1, the sound core 0. 1.0 had 51.
- Nothing missing, late or dry; no late sends. Memory 92.1 MB, 2 programs, start-up 3.6 s; 1.0 used 92 to 95 MB.
- **Left out:** a first try, cut short when ETA on the Mac dropped the reader's connection. Its reports, soon after the music began: 27, 20, 20.
- FreeBSD (βETA OS) had 16 at the same settings on another day, 7 to 25 across runs: the two can't be told apart by this.
- A full send queue has still not been tested on a Pi.
