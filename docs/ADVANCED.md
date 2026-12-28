# Lyte OS: advanced

[Back to the simple page](../README.md)

A small operating system for the Raspberry Pi 4 with one job: take ETA audio from the network cable and play
it bit-perfect on a USB DAC or a Pi2AES. It is a cut-down Linux kernel and two small programs, runs from memory, and never
writes to its SD card.

**Status:** 1.1. It was tried for a few minutes at 44.1 kHz on a real Pi 4 with one USB DAC, from a Mac with ETA. 1.0 played 44.1 and 192 kHz music on the same set-up. A Windows PC
and other DACs haven't been tested properly yet. If the DAC is unplugged for long, the Pi may restart itself.

## The ETA system

Lyte OS has its own small receiver and links to [eta-protocol](https://github.com/etaaudio/eta-protocol) for the rest. When that
changes, GitHub builds and starts the card with it, and only then moves Lyte OS along and publishes a new
[beta](https://github.com/etaaudio/lyte-os/releases/tag/beta). None of ETA's sender goes on the card: a sender only plays to it in tests.

| Step | Project | What you download |
|---|---|---|
| Play and send | [ETA](https://github.com/etaaudio/ETA) | [ETA for Mac and Windows](https://github.com/etaaudio/ETA/releases/latest), with ETA Player |
| Play and send, with tone controls | [BAE Sender](https://github.com/etaaudio/bae-sender) | [BAE for Mac](https://github.com/etaaudio/bae-sender/releases/latest), next to ETA |
| Network | [The ETA protocol](https://github.com/etaaudio/eta-protocol/blob/main/docs/SPEC.md) | nothing: it's what they all speak |
| Receive, on your own Linux | [ETA](https://github.com/etaaudio/ETA) | [The receiver](https://github.com/etaaudio/ETA/releases/latest) |
| Receive, a whole system | [ODE](https://github.com/etaaudio/open-design-endpoint-gentoo) | [An SD card image](https://github.com/etaaudio/open-design-endpoint-gentoo/releases): ETA, AirPlay and others, with a web page |
| Receive, ETA only | **Lyte OS** (this one) | [An SD card image](https://github.com/etaaudio/lyte-os/releases) for a Raspberry Pi 4 and a direct cable |

## The card

There is one card, `lyte-os-card.img`, for a USB DAC or a Pi2AES (alpha: not yet tried on a real one). Until 2.4.0 the Pi2AES had a card of its own.
The USB DAC plays if it is found within 5 seconds of the start, otherwise the Pi2AES. What has played once stays until the next start.

It makes **about 18 interrupts a second** while playing to a USB DAC, measured on a real Pi with 1.1, before the Pi2AES's driver was in it (1.0: 39 to 51):

- It starts with a 20 ms buffer. Choose another, down to 0.5 ms, in `eta-tui` (`b`). At 2 ms and less the music still has gaps.
- One processor core does nothing but sound and never rests. A second one does everything else.
- That core also collects the finished sound from the USB chip, once a millisecond, so the chip doesn't have to interrupt.
- Linux's clock tick, 100 times a second, is off on both cores.
- Sent network packets are cleared away when the next one goes out, and small clean-ups are saved up, so the second core rests more (new in 1.1).
- The kernel is built by Clang and optimised as one piece (full LTO).

The normal, fast and notick cards in [0.1.0](https://github.com/etaaudio/lyte-os/releases/tag/v0.1.0) were the steps to this one.
Nobody expects it to sound different: the point is control, few interrupts, and a device that does one job.

## Measured

On one Raspberry Pi 4 with one USB DAC (Schiit Eitr 2), playing 44.1 kHz from a Mac over a direct cable.
Lyte OS counts these itself, every 10 seconds. Short runs on one set-up: a guide, not a promise.

The card is the one called 1.1 here. Collecting became 1.0, Clang was the card before that, and the others are the steps from 0.1.0.

**Interrupts a second, by source**

| Card | Buffer, send cycle | Timer | USB chip | Ethernet | Total |
|---|---|---|---|---|---|
| Normal | 20 ms, 0.25 ms | 101 | 100 | 23 | **223** |
| Normal | 10 ms, 0.25 ms | 201 | 100 | 22 | **323** |
| Fast | 2 ms, 0.125 ms | 111-119 | 100 | 31-33 | **246-255** |
| Fast | 500 ms, 4 ms | 110-113 | 100 | 30-33 | **242-249** |
| Notick | 20 ms, 0.5 ms | 20-21 | 100 | 31-33 | **153-155** |
| Clang | 20 ms, 0.5 ms | 18-23 | 100 | 20-22 | **140-148** |
| Collecting (1.0) | 20 ms, 0.5 ms | 16-20 | 0 | 22 | **39-43** |
| 1.0's way, on the 24th | 20 ms, 0.5 ms | 17.5 | 0 | 32 | **51** |
| **1.1** | 20 ms, 0.5 ms | 12-16 | 0 | 2 | **15-20** |

The last two were measured in one session. Why Ethernet was 22 in one session and 32 in another hasn't been looked into.

The normal card stays at about 223 from 16 ms up, whatever the send cycle. The fast cards keep one core busy all the time,
which an interrupt count doesn't show.

**Gaps in the music**

| Card | Buffer, send cycle | Watched for | Gaps |
|---|---|---|---|
| Normal | 40 combinations, 10 to 50 ms | 10 seconds each | 0 |
| Notick | 20 ms, 0.5 ms | nearly 5 minutes | **0** |
| Clang | 20 ms, 0.5 ms | 5 minutes | **0** |
| Collecting (1.0) | 20 ms, 0.5 ms | 10 minutes | **0** |
| **1.1** | 20 ms, 0.5 ms | 2.5 minutes | **0** |
| Fast | 500 ms, 4 ms | 1 minute | 0 |
| Fast | 2 ms, 0.125 ms | 2 minutes, twice | 0 and 3: the Mac's player fell behind in the second |

**The rest**

| What | Result |
|---|---|
| Memory in use | 92 to 95 MB |
| Programs running | 2 |
| Linux's start to ready | 3.6 seconds |
| Smallest queue the USB chip played from without running out | 0.5 ms for 10 minutes, with silence; 0.375 ms ran out within 30 seconds |
| Longest time the Pi was held up in that test | 0.62 ms |
| Speed correction by ETA at 2 ms, over 2 minutes | average -4.6 ppm, plus or minus 6.2 |

At 192 kHz the Collecting card made 40 to 49 interrupts a second in a one-minute count. Other DACs haven't been measured. More in `docs/designs/fast-mode.md`.

## Get it

Download a card from [Releases](https://github.com/etaaudio/lyte-os/releases). GitHub builds the card and checks that it
starts in an emulator. The emulator has no USB, so sound is only tested on a real Pi. Builds between releases are under
**Actions**, in the newest **Build the card** run, for 30 days (sign in to GitHub first).

Or build it on an Apple Silicon Mac (M1 or newer) with [Homebrew](https://brew.sh):

```sh
bash setup-mac.sh     # once: installs the tools
./build.sh            # makes build/lyte-os-card.img
./build.sh play       # ETA's own sender plays to it, with a pretend DAC that checks every sample
./build.sh emulate    # starts the card in the emulator and checks it
```

## Put it on a card

1. Use a **spare** SD card. Everything on it is erased.
2. In Raspberry Pi Imager, choose **Use custom** as the operating system, pick the card's `.img.xz` or `.img` file, and write
   it to the card. If it offers extra settings, skip them. (`build/sdcard/lyte.img` is only the kernel: not that one.)
3. Plug the DAC into the Pi, put the card in, and turn it on.

| Green light | Meaning |
|---|---|
| Steady | It works, and the DAC is taking sound |
| Fast blinking | Still starting, a check failed, or no working DAC |
| Off, or slow repeating flashes | It didn't start |

The red light may go out once it runs. That is normal.

**Interrupts, memory, running programs and start-up time:** press `o` in `eta-tui`, on the Mac or the PC. They are listed
beside the DAC's name, from the Pi itself, and measured every 10 seconds, also while music plays. Close the list with
Esc and open it again for newer figures. The start-up time counts from when Linux starts; the Pi's own few seconds
before that aren't in it.

## Play music from the PC

1. Cable the PC straight to the Pi.
2. In `eta-tui` on the PC, press `u` then `y` to forget the old receiver. Lyte-OS then shows up within a few seconds.
3. Play music to the ETA device.

If it isn't found, ETA on the PC is probably using another network adapter (Wi-Fi, for example). Up to 8
senders can stay paired until the cable is pulled or the power goes off; the newest music takes over.

## Settings

Put the card in the PC or Mac and open the drive `LYTE-OS`. You can change the name and the buffer (0.5 to 500 ms) in
`lyte.txt`. Keep it on one line and leave the rest as it is.

## What is here

| File | What it is |
|---|---|
| `docs/designs/lyte-os.md` | The design: what we build, in what order, what could go wrong |
| `docs/designs/fast-mode.md` | Small buffers |
| `build.sh`, `setup-mac.sh` | Build it; get the Mac ready |
| `kernel/`, `init/`, `rx/`, `boot/` | Kernel settings, the starter, the receiver, the Pi's start-up settings |
| `eta-protocol/`, `docs/receiver-rules.md` | A link to ETA's shared files; which of its rules Lyte OS follows |
| `usbtest/` | A card that measures how late the Pi can hand over sound |

## Licence

MIT, see `LICENSE`. The Linux kernel and its patches here are GPL-2.0; `NOTICE` lists everything else that goes on a card.
