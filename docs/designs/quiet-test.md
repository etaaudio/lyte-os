# The quiet test: which changes are real improvements

* **Status:** run on a Pi on 2026-12-23; the results are below. The rules were set before any result was seen.
  The owner set rule 1 the same day: "As long as we go down 1, it is an improvement."

One card goes through every version by itself while music plays, changing every 30 seconds. So a busy Mac, the cable and the DAC
are nearly the same for all of them, and nobody has to swap cards.

## Result, on a Pi 4 with an Eitr 2

At 20/0.5 ms over a cable, 4 windows of 10 s each, nothing missing in any version (`docs/data/quiet-pi-cable-20ms-2026-12-23.csv`):

| Version | Interrupts a second | USB | Ethernet | Timer |
|---|---|---|---|---|
| 0/50, 0/500: the sound core collects | **42, 41** | 0 | 22 | 18 |
| 16/50, 16/500 | 106, 106 | 62 | 22 | 20 |
| 10/50, 10/500: the main card until now | 142, 143 | 100 | 22 | 19-20 |

- The sound core collects from now on. The network limit stays at 50 ms: 500 changed nothing that isn't chance.
- 10, 5, 2 and 1 ms over the cable: nothing missing or late in 4 seconds of each (`tests/quick.py`, network limit 50 ms only).
- Over Wi-Fi every version passed at 20/0.5 ms, and none below. There the new version got stuck: every packet came too late, for whole
  windows, so nothing but silence can have played. The likely cause: the sender stood still and went on from where it was, which leaves it
  behind for good. The old versions got out of it because their DAC kept running dry. Now a stream whose packets have all come too late for 50 ms ends, and the
  sender starts a new one. This was tried in tests only, not on a Pi.

## What changes

| Variable | Values | Where |
|---|---|---|
| How the USB chip reports finished sound | every 10 ms (the main card today), every 16 ms, or never: the sound core collects it | by itself |
| How long the network chip may stay quiet | 50 ms (today), 500 ms | by itself |
| Buffer and send cycle | 20/0.5, 10/0.5, 5/0.25, 2/0.25 and 1/0.25 ms | `tests/quiet.py`, through ETA |
| Cores | two; one | a second card, buffers of 10 ms and more only |

The first two make six versions, written as `usb/network`: `10/50` is today's main card, `0/500` changes the most.
One core sleeps until the USB chip reports, so there only `10/50` and `10/500` are possible.

Not controlled, but written down with each reading: how busy the Mac was, and packets that came late.

## What is measured

Each version runs for three windows of 10 seconds. The first is left out, because the change falls in it. With two rounds that gives four
windows for each version at each size. The second round takes the sizes in the opposite order.

## What counts as better

A version beats today's card only if all of these hold:

1. At least 1 interrupt a second fewer in total, on average. If the readings vary so much that the difference could be chance, the answer
   is UNSURE, and more rounds are needed.
2. No more missing sound or running dry at any size. At 10 ms and up: at most 1.5 times today's, so none if today's has none.
   Under 10 ms: at most 1.5 times today's plus 5 a window.
3. No more windows with late packets than today's card (up to a third more is taken as chance).
4. At most 5 more interrupts a second on the sound core.

Missing sound is compared only in windows without late packets, since those can be the Mac's doing. With fewer than three such windows at
any size the answer is UNSURE, and that size has to be run again. Memory is shown but doesn't decide.

**One core against two** is compared by hand from the two tables: they are different cards, so the conditions are less alike.

## After this

- The winner goes on a normal card and plays for 10 minutes at 20/0.5 ms (the owner's choice; it was 30): nothing missing, or it doesn't
  go into the main card. **Passed on 2026-12-23** over the cable at 44.1 kHz: 10 minutes in one stream, 0 missing, 0 dry, 0 late,
  39 to 42 interrupts a second. At 192 kHz: 44 on average, counted for a minute (`docs/data/play-pi-cable-2026-12-23.txt`).
  Four short windows can't show a fault that comes once in ten minutes.
- **Unplugging the DAC**, found on 2026-12-23 after the ten minutes: the owner pulled it out and it didn't come back as it should.
  ETA heard nothing from the Pi for over half a second both times, and the second time the receiver had been started again.
  - One cause was found on an emulated USB chip (`tests/unplug/`), and is mended. When a port reports a change, Linux's driver lets go of its
    lock for a moment. The sound core could then handle the same report again; driver and chip no longer agreed, and USB stopped.
    DAC straight on the chip: 7 of 11 runs froze before, none of 4 since (12 of 12 unplugs came back).
  - Behind a hub, as inside a Pi 4, the old version did not freeze in the emulator (2 runs, 6 unplugs). **So this isn't proven to be
    what happened on the Pi.**
  - Also changed: the chip may answer at once, not only every 16 ms, when a transfer is cancelled. Letting go was faster in most runs.
  - A recording on the Pi, still with the old version: after a short unplug music came back in 3 s. After a longer one the receiver hung
    and was stopped, and 15 s after the loss the Pi restarted; music after 27 s. 15 s is Linux's 5 s of waiting for a chip that doesn't
    answer, plus our 10. So **the chip, or its answer, gets lost when transfers are cancelled**: that fits, but isn't proven. The owner
    accepts a restart, 9 s after the loss: it now counts from there.
  - "DAC lost" now says how many ms letting go took, so the Pi can tell. Unplugging belongs in every card's test from now on.
- Then: which core handles the interrupts that are left. That is a separate change, tested the same way.

## Limits

- None of this says anything about how it sounds.
- The USB part was tried on an emulated USB chip, not a Pi's. Only the Pi can show its interrupts and its timing.
