# Lyte OS fast mode

Status: approved by the owner, 2026-12-22, starting with step 1. Reviewed twice the same day and corrected. Step 2 passed for
0.5 ms. Step 4 is built (`./build.sh fast`, 2026-12-23, at the owner's request ahead of step 1), not yet run on the Pi.

## The problem

Lyte OS holds 20 ms of music, and can go down to 10. The owner wants the sizes that ODE played cleanly: 3, 2, 1.5, 1,
0.75, 0.5, 0.4 and 0.35 ms.

ODE's test proves one part only: that a Pi 4 can hand sound to the DAC that late. The Pi sent the sound to itself, for 8 to
9 seconds a size (60 seconds at 0.35 ms). A computer and a cable were not part of it.

**What a small buffer gives:** less delay, for video, games and live playing. **What it doesn't give:** better sound. The
DAC gets the same samples at every size.

**The strongest argument against it:** the buffer must be longer than the longest pause in what the computer sends. The only
figure we have from the owner's PC is a longest wait of 13.3 ms, in one short stream. If that is typical, 1 ms would not play
cleanly from that PC, whatever the Pi does. Step 1 finds out.

## Goals

| Goal | How we check it |
|---|---|
| The sizes 5, 3, 2, 1.5, 1, 0.75, 0.5, 0.4 and 0.35 ms can be chosen | From `eta-tui` |
| Honest about each size | 10 minutes each, from the Mac and from the PC, over the cable. The gaps are written down, not only the best run |
| Normal mode stays as it is | Its interrupts, memory and buffer are the same with fast mode off |
| Few interrupts in fast mode too | Measured and shown. No promise yet: see "Interrupts" |

## Non-goals

- Clean sound at every size from every computer. Some sizes will probably click.
- Wi-Fi. Its pauses are many times longer than these buffers.
- Fast mode as the default.
- Changing ODE.

## How it works

Normal mode sleeps, wakes every 10 ms, collects what has arrived and hands it to the DAC. Nothing under about 10 ms can
work that way.

| Part | Normal mode | Fast mode |
|---|---|---|
| Processor | One core, asleep most of the time | A second core that never sleeps, only for sound |
| Network | Looked at every 10 ms | Looked at all the time, its interrupts still off |
| Sound handed to the DAC | 1 ms pieces | 0.125 ms pieces, the smallest USB step, each added just before it is needed |
| USB chip's reports | Every 10 ms | Still every 10 ms: the pieces play without a report |
| Computer sends | Every 0.25 to 4 ms | Every 0.25 ms, the fastest ETA allows |
| Power and heat | Low | One core at full load. The Pi will be warmer |

**Why a second core:** a program that never sleeps would keep the starter from feeding the watchdog, and the Pi would
restart. The starter, Linux and the USB chip's interrupts stay on the first core.

**Turning it on:** `lyte.fast=1` in `lyte.txt`, then a restart. The second core has to be there from the start, and normal
mode shouldn't pay for it. With it on, `eta-tui` offers the small sizes. With it off, 10 ms stays the smallest.

**The second core and today's check:** `lyte.txt` starts Linux with `maxcpus=1`, and the starter fails its check if another
core is on. So `lyte.fast=1` alone is not enough: both have to change with it.

**The smallest sizes.** Packets come every 0.25 ms, so just before the next one a 0.35 ms buffer holds 0.1 ms: less than one
USB piece. **0.35 ms can't work at ETA's fastest cycle, and 0.4 ms is doubtful.** Both would need ETA to send every 0.125 ms.
*Added to ETA 2026-12-23 at the owner's request (branch `buffer-samples`), with both sizes in the menus.
Lyte OS doesn't take 0.125 ms yet: the sender then uses 0.5. Fast mode must add it.*

**What the receiver needs that it doesn't have:**

- Its idea of what the DAC has played can be 1.2 ms wrong today, more than most of these buffers. It has to be far closer.
- It queues at most 32 pieces. With reports every 10 ms it needs about 128 of the small ones.
- The kernel has no way yet to keep other work off the second core, or to run sound first. ODE's kernel does. Without it,
  expect pauses of a millisecond or more.
- The DAC must take a packet every 0.125 ms. Others can't use fast mode.

### Interrupts

The first estimate given to the owner was well over 1,000 a second. That assumed one interrupt for every piece of sound,
which this design avoids. Expected: about 200 to 350 a second: today's 213, and about 100 for a clock on the second core. **This is a
calculation, not a measurement.** Normal mode was expected to have 110 to 120 and has 213, so that cause must be found first.

The limit of 200 stays for normal mode. Fast mode has no limit until it has been measured.

### What has to change in ETA

ETA counts the buffer in whole milliseconds from 10 to 500, in its rules, in both senders and in `eta-tui`. Its rules also
forbid starting with less than 10 ms of sound. Fast mode needs a new revision of the rules:

1. A buffer size in millionths of a second, next to the old one. A receiver offers it only if it can do it.
2. Starting at that level, for receivers that offer it.
3. The senders' speed control aiming at it. It must hold the level within about 0.1 ms, where today 2 ms is fine.
4. The small sizes in `eta-tui`'s `b` list, marked "may click".

The places: ETA's rules, its shared code, the Mac program, its sound driver and app, the Windows player and its settings page,
the Linux sender and receiver, and `eta-tui`.

**The delay in the computer comes on top.** ETA for Windows holds 8 or 60 ms before sending, depending on how it takes the
sound. A 1 ms buffer on the Pi doesn't make that shorter.

Old senders and receivers keep working: they don't see the new size. This touches ETA itself, which other sessions work on,
so it needs its own approval.

## Risks

| Risk | What we do |
|---|---|
| The computer pauses longer than the buffer | Step 1 measures it before anything is built |
| The USB chip needs sound handed over earlier than 0.35 ms ahead when it reports only every 10 ms | Step 2 tests it on the real Pi. If so, it reports more often, and interrupts go up |
| The DAC drops off USB again | The same step runs with changes of rate |
| A late piece stops the USB queue | Count it, start again with silence, show it in `eta-tui` |
| More heat | Read the Pi's temperature after 30 minutes |

## Step 2, measured

2026-12-23, real Pi 4 and Eitr 2, silence at 44.1 kHz, second core never sleeping, USB reports every 10 ms:

| Queued | Ran out in 30 s | In 10 minutes |
|---|---|---|
| 3, 2, 1.5, 1, 0.75 ms | 0 | not finished when written |
| **0.5 ms** | 0 | **0** |
| 0.375 and 0.25 ms | 20, where it stops counting | not run |

- The USB chip wants sound only 0.125 ms ahead, and reports every 10 ms are no obstacle. The limit is the loop being held up:
  0.62 ms at worst, seen in the smallest sizes; 0.38 ms before them. One of 0.62 ms at the wrong moment would empty 0.5 ms.
- This is the USB queue alone. The network's lateness comes on top (step 1). Rate changes and music were not in it.

## Steps

Only sizes that pass a step go on to the next. If none is left, the project stops there. One computer passing is enough.

1.  **Measure the computers.** With the ODE card, over the cable and UDP, sending every 0.25 ms. `tests/timing.py` plays 12
    rounds of 20 seconds from the Mac and notes the longest pause in each. For the PC the same figure is read on the ODE Pi.
    **A size passes** if at most 1 round in 12 has a longer pause. This measures the space between packets, not lateness that
    adds up, so passing means "worth trying", not "clean".
2.  **Prove the Pi's part.** First read how far ahead the USB chip must be given its work: if that is a whole millisecond, no
    size under 1 ms is possible. Then a test card that plays silence with the second core and reports how late it could hand
    sound over. No change to ETA. **A size passes** if it runs 10 minutes without running dry.
3.  **ETA's new revision,** in its own branch, with tests. *Written 2026-12-23 at the owner's request, ahead of steps 1 and 2
    (branch `buffer-samples`): sizes from 0.35 ms, at least two sends each. Tested in the Linux copy only.*
4.  **Build it into Lyte OS,** and test each size as in "Goals".

## Step 4, as built

- `lyte.fast=1 lyte.buffer_ms=1` with `maxcpus=2 isolcpus=1`, on a card of its own. Normal mode and its card are unchanged.
- **1 ms at first, with 0.25 ms sends:** at least about 0.75 ms stays queued, more than the 0.5 ms that lasted 10 minutes. Smallest offered:
  0.5 ms. 0.4 and 0.35 are left out: 0.375 ms ran out 20 times in half a minute.
- Takes 0.125 ms sends. Knows what is playing to about 0.1 ms, from the USB chip's own count, and never thinks too much is queued.
- After running dry it skips what is late, so the delay doesn't stay longer. The skip falls right after the click of running dry.
- Tested: the rules and USB code in pretend time, ETA's own sender in the Linux copy (5 to 0.5 ms, no wrong sample), and starting in the
  emulator. Not tested: rates above 44.1 kHz in fast mode.
- **First run on the real Pi, 2026-12-23:** 44.1 kHz at 2 ms with 0.125 ms sends, 246-255 interrupts/s, 92 MB. Two minutes without a gap,
  then two minutes with 3 gaps, while the Mac's player fell behind 167 times (its queue was empty at a send). A later minute with only two readings
  taken: 3 more gaps, and 503 more sends with the player's queue empty, so the frequent readings weren't the cause. 1 ms and long plays: not measured.

## Making it fit the whole system (suggestions, 2026-12-23, not approved)

| Where | Change | Why |
|---|---|---|
| Sender | Choose the send cycle from the buffer: a quarter of it or less, and 0.125 ms at 0.5 ms | Two settings that must match are easy to get wrong |
| Sender | Remember the buffer for each receiver, and send it when playing starts | Lyte OS stores nothing |
| Sender | Show its own late sends and "raise the buffer to x" when there are gaps | The user sees which side is too slow |
| Protocol | The receiver also says which buffer it advises, not only its smallest | The smallest isn't what plays best |
| Protocol | The receiver reports the DAC's measured ppm in STATUS | The sender starts at the right speed. Today it hunts for minutes by up to 170 ppm (`docs/ppm.md`), too much for 1 ms |
| Protocol | Stay as it is for old versions: unknown fields are skipped, and they use 10 ms | Nothing breaks |
| Receiver | The same rules in Lyte OS and `eta-rx`, checked by one shared set of tests | They already differ in small ways |
| Receiver | One card for both modes, chosen in `lyte.txt` | Three images are easy to mix up |

Order: ppm in STATUS and the automatic send cycle first; they decide whether small buffers stay clean for long.

## Alternatives

- **An interrupt for every piece.** Simpler, and the processor can sleep in between. Up to 8,000 interrupts a second
  with 0.125 ms pieces. It is the fallback if step 2 fails.
- **Use ODE for small buffers.** Nothing to build in Lyte OS. ODE has the same 10 ms minimum when a computer sends, so
  steps 1 and 3 are still needed.
- **One core, waking about every 1 ms.** May be enough for 5 and 3 ms, without a core that never sleeps. It also goes over 200
  interrupts a second. Compare it after step 1 if only the larger sizes are left.
- **Stop at 5 ms.** Probably enough for video and games, and far more likely to be clean. Worth choosing if step 1 shows
  waits of 2 to 4 ms.

## Tests

- **Without a Pi:** the receiver's rules in pretend time at every size, with late, lost and doubled packets; ETA's real
  sender playing through the new revision; an old sender with a new receiver, and the other way round.
- **Only on the real Pi:** the USB chip's behaviour, interrupts, heat, and every claim of "clean".
