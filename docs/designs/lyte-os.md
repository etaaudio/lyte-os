# Lyte OS: a single-purpose ETA player on a cut-down Linux kernel

*   **Author:** ETA Audio
*   **Status:** In Review. The owner approved every section on 2026-12-22, and asked for the music part the same day.
    All of it is built. Music has not been tried on the real Pi yet.
*   **Date:** 2026-12-22

This design replaces `PLAN.md`, which assumed no Linux kernel.

--------------------------------------------------------------------------------

## Overview

Lyte OS turns a Raspberry Pi 4 into a device with one job: take one ETA audio stream from a PC and
play it, unchanged, on a USB DAC. The PC is connected directly to the Pi with one Ethernet cable, with
no router or switch in between.

It uses the Linux kernel with everything this job doesn't need left out. One program runs on top:
the ETA receiver, with a small starter that sets up the system and restarts the receiver if it stops.

## The Problem

ODE already plays ETA streams on a Pi 4, but it is a general Linux system. It carries services and
drivers that playing audio doesn't need. Measured on 2026-12-22, the whole Pi handled about 4,750
interrupts a second with a 50 ms buffer. An interrupt is a moment when hardware makes a processor
core stop and deal with something.

The first Lyte OS plan removed Linux completely. That gave full control, but we would have had to
write a USB controller driver from scratch, which was that plan's biggest job and biggest risk.
Linux already has that driver, and ODE's direct USB output already works with it.

**The strongest argument against this project:** ODE's audio core already has 0 interrupts, so the
remaining ones are on other cores and nobody should expect to hear a difference. An "ETA only" image
that uses Linux also exists in separate work. Lyte OS has to justify itself by being smaller,
starting faster, and having less that can run or fail. If the measurements don't show that, the
better choice is to improve the existing image and stop this project.

## Goals

The interrupt limit and the buffer were set by the owner on 2026-12-22. Targets marked * are proposals. Nothing has
been measured on Lyte OS yet.

| Goal | How we check it | Target |
|---|---|---|
| Plays the stream unchanged | ETA's test signal, checked just before the USB output; then listening on the DAC | 0 wrong samples |
| Plays without gaps | 12-hour run at 44.1 kHz, 32 bit, with the 20 ms buffer below | 0 gaps |
| Small buffer | ETA's buffer level: sound sent but not yet played, wherever it is waiting. Averaged over the same run | **20 ms on average** |
| Few interrupts | Every interrupt on all cores while playing 44.1 kHz, 32 bit: network, USB, timers, and cores signalling each other. Averaged over 60 seconds | **fewer than 200 a second in total** |
| Minimal services | List of running programs, not counting the kernel's own threads | 2: the starter and the receiver |
| Quick start | Power on until ETA can see the device | at most 10 seconds *; ODE measured the same way for comparison |
| Recovers alone | Unplug and reconnect the network cable and the DAC; restart the sender | Ready to play again with no reboot |
| Safe to unplug | Cut the power 20 times while playing | Starts every time |

### Meeting both limits at once

The two limits pull against each other. Fewer interrupts means moving sound in larger pieces, and
larger pieces need a larger buffer. If the network and USB each worked in their own 10 ms pieces, the
waits would add up to the whole 20 ms and leave nothing for delays.

The way to meet both is **one shared wake-up every 10 ms**. The USB chip is told to report at most once
every 10 ms, however many small pieces of sound have finished by then. At that moment the receiver
also collects the packets waiting in the network chip, and queues all the sound that has arrived.
Linux can keep the network chip's own interrupts off while a program does this.

These are estimates from reading the kernel and ETA source, not measurements:

| Source | Today | In this design | Estimate a second |
|---|---|---|---|
| USB: sound and the DAC's feedback | Transfers of at most 4 ms, each reported by itself | 1 ms transfers, reported together every 10 ms | 100 |
| Network, receiving | About 1,000 packets a second, with no grouping requested | Collected at the shared wake-up, interrupts off | about 0 |
| Status messages to the sender | One every 100 ms, required by ETA | Sent at a shared wake-up | about 10 |
| Everything else | The receiver's second thread wakes every 10 ms; clock ticks; cores signalling each other | Work only at the shared wake-up, on one core | about 10 to 20 |
| **Total** | about 4,750 measured on ODE | | **about 120 to 130** |

Where the 20 ms goes: at each wake-up, up to 20 ms of sound is queued for the DAC. If nothing new arrives, it
lasts through the next wake-up. The receiver then sets **one extra wake-up, 3 ms before the sound runs out**,
to collect late packets. So the PC can pause for most of the 20 ms: a simple simulation on 2026-12-22 gave
about 17 ms, and we plan on **about 15 ms**, to allow for small errors in timing and buffer level. Without the
extra wake-up, the same simulation gave 7 ms. It costs an interrupt only when packets are late.

Pieces of 10 ms wouldn't work: the USB chip needs the next piece queued before the current one ends, so
two of them would use all 20 ms.

What this costs:

*   **The PC must not pause for longer than about 15 ms.** In a short stream from the Windows PC to ODE on
    2026-12-22, the longest wait between packets was 13.3 ms. That would fit, with little to spare. A longer
    pause makes a gap, and only a larger buffer or a change on the PC can prevent it.
*   **The interrupts don't stop when the music does.** The DAC runs all the time, so Lyte OS takes about the same
    120 to 130 a second while silent.

*   **The audio core can't stay at 0 interrupts.** ODE does that with a core that never sleeps, which
    makes Linux run a clock of at least 100 interrupts a second on another core. With the 100 for USB
    sound, that alone reaches the limit. In this design the cores sleep between wake-ups.
*   **Windows' way of sending only.** The method for keeping network interrupts off works for ETA over
    UDP, which Windows uses. ETA's other way, raw Ethernet, would need a different method.

## Non-Goals

*   Better sound than ODE. No audible difference is expected.
*   Wi-Fi, Bluetooth, a desktop, a web page, or remote login.
*   Other players such as AirPlay or Roon.
*   Use on a shared network. The device accepts whichever ETA sender is on the other end of the cable.
*   Volume control, mixing, or changing the audio in any way.
*   Expanding the storage to fill the card, in this or any later release. Lyte OS writes nothing, so the card image keeps
    its fixed 64 MB (the owner's decision, 2026-12-22).
*   DSD, and several DACs at once, in the first version.
*   DACs that aren't high-speed USB Audio 2 with feedback. The direct USB output can't drive them,
    and this design has no Linux sound system to fall back on.
*   Other boards or custom hardware in the first version. The Pi 4 is what we have measurements for.
*   Changing ODE or the "ETA only" image.

## Open Questions

*   **How late does the Windows PC get?** Measure it over a long run before building the rest. If it is
    often more than about 15 ms late, 20 ms with 0 gaps can't be reached without changing the sender.
*   **If the real Pi can't meet all three** (under 200 interrupts, 20 ms, 0 gaps), which one gives way?
    This needs an answer only if the first experiment fails.
*   **Does the Pi's USB chip obey the 10 ms reporting limit?** The setting is standard for this kind of
    chip, but only the real Pi can show that this one follows it. The fallback is a larger kernel change
    that asks for a report only on every tenth piece.
*   **Does ETA's sender stay in step** when the receiver works once every 10 ms instead of constantly?
*   **Does Windows' firewall let ETA through on a direct cable?** Windows may treat a cable with no
    router as an unknown public network and block replies. Check this during the Windows timing test.
*   **Overlap:** what does the "ETA only" image already achieve on the goals above? It should be
    measured the same way before much is built here.
*   **Updates:** the plan assumes that copying one file to the SD card is enough for the first version.
*   **Selling it:** the kernel's licence (GPL version 2) requires giving buyers the source of the
    kernel we ship, with our changes. Separate programs can stay private. A lawyer should confirm this
    before any sale.

## Critical User Journeys

### 1: First use

*   **Given** a spare SD card with Lyte OS, the DAC, and an Ethernet cable straight from the Pi to the PC.
*   **When** the owner turns the Pi on.
*   **Then** it appears in ETA, accepts that PC, and plays. No screen, keyboard or pairing step on the
    Pi is needed.

### 2: Everyday use

*   **Given** a device that was switched off by pulling the plug.
*   **When** it gets power again and the PC plays music.
*   **Then** music plays with no action on the Pi.

### 3: Something is unplugged

*   **Given** music is playing.
*   **When** the DAC or network cable is removed and put back.
*   **Then** the sound stops, ETA shows that playback stopped, and the device is ready again without anyone
    restarting it. The DAC is expected to stay plugged in, so this is a safety net, not everyday use.

## Technical Plan

### The whole system

```text
 SD card                         Raspberry Pi 4, one core in use
+----------------+   start   +--------------------------------------------+
| Pi start files |---------->| Linux kernel, cut down                     |
| kernel file    |           |   Ethernet | USB | timers | memory         |
| lyte.txt       |           +--------------------------------------------+
+----------------+           | starter: sets up, restarts the receiver    |
                             | receiver: ETA in, USB sound out            |
                             +--------------------------------------------+
        PC --- network cable ---^                        v--- USB --- DAC
```

The starter and the receiver are built into the kernel file. The Pi's own start-up software reads the
card, then passes the settings in `lyte.txt` to the kernel. Lyte OS itself has no SD card driver. It
runs from memory and can't write to the card, so pulling the plug shouldn't damage it. The 20 power cuts
test this.

### The DAC runs from the start

The DAC is always plugged in. The receiver takes it at power-on, sets it to 44.1 kHz and the largest sample size it
offers, and starts sending silence. From then on the DAC never stops, except for a moment when the music's format
changes. Music replaces the silence, and silence returns when the music ends.

This gives Lyte OS **one way of running, whether music plays or not**. The DAC's rhythm wakes the receiver every
10 ms, and the network is read at the same moment. There is no separate waiting state, so a stream can't start
with network interrupts in the wrong state.

### One wake-up, every 10 ms

1.  The USB chip interrupts: about ten 1 ms pieces have played, and the DAC has sent feedback.
2.  The receiver takes back the finished pieces and works out the play position.
3.  It collects every waiting packet from the network chip and places the sound by its position in the
    stream, as ETA's receiver does today.
4.  It queues all the sound that has arrived, in 1 ms pieces sized by the DAC's feedback, up to 32 pieces. The rest
    waits in the receiver's buffer.
5.  If the queue won't last until 3 ms after the next wake-up, it sets one extra wake-up, 3 ms before the queue
    runs out. There it collects and queues again.
6.  If there is still nothing to queue at that extra wake-up, it adds 4 ms of silence and counts a gap. If the sound is still
    missing after that, it fills up to 14 ms at a time, so a long pause can't cause hundreds of wake-ups. With no
    stream open, it simply keeps 14 ms of silence queued, and counts nothing.
7.  At every tenth wake-up it checks the cable and sends ETA's status message.

**Exact rules**

| Question | Rule |
|---|---|
| How much is queued? | Worked out from the clock: when the piece now playing started, plus the pieces after it. Finished pieces are only reported every 10 ms, so counting them isn't enough |
| When did the piece now playing start? | The last known start plus 1 ms for each finished piece, never later than "now". If that is more than 1 ms ago, it moves forward by at most 0.01 ms a wake-up. That follows the USB chip's clock, but a late wake-up can't throw it off. At most about 1.2 ms off in the test |
| Did the queue run out? | Yes, if the clock says nothing is left when the next piece is added |
| How does a stream start? | At the first wake-up with music, add silence so that the queued silence plus the music that has arrived equals the buffer setting. Then add the music. ETA is told the output is running once the first real sound plays |
| How does it end? | The music already received plays out, then silence. No gap is counted. The same happens after 2 seconds without packets |
| A new stream in the same format? | Up to 20 ms already with the DAC plays out first. ETA's rules say to drop it; stopping the DAC to do so would be worse |
| A new format or rate? | Stop, set the DAC, wait 50 ms for its clock, start again with silence, then answer ETA |
| DAC lost? | The receiver keeps running, so the senders stay paired, and looks for the DAC ten times a second. If the USB chip itself has stopped, the starter restarts the Pi 9 seconds after the loss (the owner's decision, 2026-12-23) |
| No DAC at power-on? | The receiver looks 10 times a second, tells ETA it has no DAC, and the green light blinks fast |

**Settings that keep network interrupts off:** the starter writes `napi_defer_hard_irqs` = 1 and
`gro_flush_timeout` = 50,000,000 (50 ms) for the network port. The receiver sets `SO_BUSY_POLL`,
`SO_PREFER_BUSY_POLL` and `SO_BUSY_POLL_BUDGET` = 64 on its connection before it gives up its rights. Each
10 ms read then restarts the 50 ms limit, so it is never reached.

If the receiver hangs, the starter stops it after 30 seconds (a search for a DAC that
doesn't answer can take 24) and starts it again. If the starter or Linux
hangs, the Pi's hardware watchdog (a timer that restarts the Pi unless it is reset regularly) restarts the
Pi after 15 seconds.

### Parts

| Part | New or reused | What it does |
|---|---|---|
| Kernel | Raspberry Pi's Linux 6.18, our settings | Built with only: Pi 4 basics, Ethernet, IPv6, USB, direct USB access for programs, watchdog, serial text. No sound system, Wi-Fi, Bluetooth, graphics, SD card or other disks, or loadable modules |
| Kernel change | New, about one line | Sets the USB chip's reporting limit to 10 ms. Linux fixes it at 0.04 ms for this kind of chip today |
| Starter | New, small | First program to run. Checks the hardware, sets up the network, starts the receiver, restarts it if it stops or hangs, lets it use the DAC, feeds the watchdog |
| Receiver | New, small, one loop | ETA protocol, buffer, DAC output |
| Direct USB output | From ETA's `usb-direct` branch | Needs changes: runs from power-on, 1 ms pieces, more of them queued, position from a 10 ms look, and finding the DAC without Linux's sound system |
| ETA's shared code | Reused as it is | Message format, sound formats, test signal |

### Decided here, because one answer clearly fits

*   **One processor core.** The work is small, and a single core removes the interrupts that cores use
    to signal each other.
*   **No real-time kernel.** ETA's current receiver needs it for its never-sleeping mode, which this
    design doesn't use. We expect wake-ups to be late by much less than the 2 ms kept for them, but haven't
    measured it. If they aren't, this is the first thing to add.
*   **UDP only** in the first version. Windows uses it, and the method for keeping network interrupts off
    doesn't cover raw Ethernet.
*   **The receiver doesn't run with full rights** once it is set up, because it reads data from the
    network and from the DAC. The starter keeps full rights and hands it the DAC each time one is plugged in.
    This is the main reason for having two programs.
*   **The DAC is always Lyte OS's**, from power-on to power-off. Nothing else on the device could use it.

### Choices made by the owner

#### Choice 1: where the receiver comes from. Decided 2026-12-22: a small new receiver

The owner chose a new program over changing ETA's receiver, `eta-rx`. It has one loop, and uses ETA's
shared code and the USB output from ODE. ODE and ETA's receiver stay
unchanged. Choice 3 adds a small change to ETA's sender.

The known danger is missing rare cases that `eta-rx` already handles. To limit that:

*   Before coding, list every receiver rule in ETA's `SPEC.md` and every special case in `eta-rx`. Mark
    each one as handled, or as left out with a reason.
*   Test the new receiver with ETA's own sender and test signal, next to `eta-rx`, and compare results.
*   Record which ETA version it was written against, so later protocol changes can be checked.

The option not chosen is under "Alternatives Considered".

#### Choice 2: what the device remembers without power. Decided 2026-12-22: nothing

The owner connects the PC directly to the Pi, so there is only one possible sender. The device accepts
it and plays.

*   It pairs with every ETA sender that says hello, up to 8, and keeps them only in memory. The newest music takes
    over. (Changed 2026-12-22 by the owner; it was one sender. ETA and BAE on one Mac are two senders.)
*   It forgets them all when the Ethernet cable is unplugged or the power goes off. Moving the cable to
    another PC then works without restarting the Pi.
*   ETA senders remember a receiver by an ID that must stay the same. The Pi works it out from its own
    built-in serial number each time it starts, so it needs no storage.
*   The PC and the Pi find each other with the addresses that IPv6 gives every cable connection. No
    router or address setup is needed.
*   The device's name and buffer are read from `lyte.txt`, which any computer can edit on the SD card.
    Lyte OS never writes this pairing to the card.

If the device is connected to a shared network anyway, any ETA sender there could take it. That is
accepted for this version.

#### Choice 3: where fault messages go. Decided 2026-12-22: to the PC, shown in `eta-tui`

The receiver sends its messages to the ETA sender on the PC, and `eta-tui` shows them.

Already works with ETA 0.4.8, with no changes: gaps, underruns, how regularly packets arrive, and
whether the receiver was lost.

Needs a small ETA change: free text such as "DAC unplugged" or "receiver restarted after a fault".

*   Today's sender stops the music when it gets a general error message. It writes the text only to its
    own log, and `eta-tui` says "lost the receiver". So Lyte OS can't use that message for a warning.
*   Instead, Lyte OS adds an optional text field to the status message it already sends every 100 ms.
    Losing one message doesn't matter, and the text goes away when the fault does.
*   The sender puts that text where `eta-tui` already looks for the last error, which it shows as a red
    line. `eta-tui` itself needs no change.
*   This means a small addition to ETA's `SPEC.md` and its sender, as separate work in the ETA project.
    Until a sender has it, music still plays and only the text is missing.
*   If the receiver stops, the starter keeps the reason in memory and the restarted receiver reports it.

**What `eta-tui` can't show:** a Pi that doesn't start, or a fault in the network part. The kernel keeps
its text output on the Pi's serial pins for those cases. It is for development and needs a serial cable;
normal use doesn't.

### What can be tested where

The order of work, and what stops it, is in the build plan below.

An emulator can check that the image starts and that the receiver handles ETA messages. It can't prove
interrupt counts, timing, the DAC, or gaps.

## Alternatives Considered

### A: No Linux kernel, using Zephyr or Circle (the first plan)

*   **For:** full control over every interrupt, and the smallest system.
*   **Against:** Zephyr has no driver for the Pi's USB ports, so we would write one. Circle has one, but
    buyers would have to be able to get the source of the whole program.
*   **Why not:** the USB driver was the biggest job and risk. The owner now allows Linux, which has it.
*   **When to reconsider:** if Linux can't stay under 200 interrupts a second on the real Pi.

### B: Improve the existing "ETA only" image

*   **For:** it exists, and may already meet some goals. This would be the least work.
*   **Against:** by the project notes it still uses Linux in the ODE style. We haven't examined or
    measured it.
*   **Why not:** the interrupt limit needs a receiver that works in a different way, not only fewer
    services. This reason is weaker than the others, because it rests on no measurement.
*   **When to reconsider:** if that image measures close to these goals.

### C: Change ETA's receiver

*   **For:** pairing, gaps, restarts and rare cases are already handled.
*   **Against:** it has two threads and timers, which would need reworking without breaking ODE.
*   **Why not:** the owner chose a small new program made for this design.
*   **When to reconsider:** if the list of rules and special cases shows that the new receiver would grow
    to nearly the same size.

### D: Keep one core awake all the time, as ODE does

*   **For:** 0 interrupts on the audio core, and the quickest reaction to late packets.
*   **Against:** Linux then runs a clock of at least 100 interrupts a second on another core. With 100
    for USB, that alone reaches the limit.
*   **Why not:** the owner put the total for the whole system first.

### E: Longer USB transfers with a larger buffer

*   **For:** 16 ms transfers need no kernel change and give more room for a late PC.
*   **Against:** they need a buffer of about 100 ms.
*   **Why not:** the owner asked for 20 ms on average.
*   **When to reconsider:** if Windows is often more than about 15 ms late. A larger buffer is the simplest
    way out.

### F: Use Linux's sound system for the DAC

*   **For:** it supports many more DACs and is well tested.
*   **Against:** it adds another queue and more parts to the kernel. ODE's notes say it causes more
    interrupts than direct USB output.
*   **Why not:** it works against both limits. The cost is that some DACs won't work.

### G: Remember the PC, or name it in a settings file

*   **For:** only a known PC could play.
*   **Against:** it needs writing to the SD card or a manual step.
*   **Why not:** with one direct cable there is only one possible sender.

### H: Report faults by serial cable or a file on the SD card

*   **For:** serial text works even when the Pi doesn't start. A file needs no extra equipment.
*   **Against:** one needs a cable, and the other needs the card taken out to read it.
*   **Why not:** the owner wants faults shown in `eta-tui`. Serial text stays available for development.

--------------------------------------------------------------------------------

## Detailed Implementation Plan

Paths are relative to the project's main folder. Everything is written in plain C, plus one shell script. Versions are pinned so a build can be repeated.

### Files to create

#### 1. `./build.sh`

*   **What:** the one command that builds everything, run on the Mac.
*   **Where it builds:** in a Linux copy inside the Mac, made with Lima, a free tool. It is Debian 13 for
    Arm, the same processor type as the Pi, so no cross-compiler is needed. It gets 4 GB of memory, 4
    processor cores and a 30 GB disk, and can't see the Mac's files: the script copies the source in and
    the result out. The kernel's files need this, because some of their names differ only in capital
    letters, which a normal Mac disk treats as the same file.
*   **Steps:**
    1.  Downloads pinned versions by full commit ID, which also proves they are unchanged: Raspberry Pi
        Linux `ffa063910ce57d4d61d31097eb8e5bf2439d336c` and, from stage 2, ETA
        `2eca5faa50919dfd8fff0005c3a1d7918bf65809`. From the Pi's start-up files, tag `1.20260915`, it takes
        only the three files needed and checks them against SHA-256 values kept in the script. A copy of
        every download stays in `work/downloads/`, in case one disappears.
    2.  Builds the starter and receiver as single files, with all warnings treated as errors. They use the
        musl C library, whose licence (MIT) allows selling them without giving out their source.
    3.  Builds the kernel, at most 4 parts at a time, with both programs inside it.
    4.  Checks the finished kernel settings against the lists in file 2, and that file 3 was applied.
    5.  Writes `build/sdcard/`, and the same files as one card image for Raspberry Pi Imager,
        `build/lyte-os-card.img`.
*   **What is in `build/sdcard/`:** `start4.elf`, `fixup4.dat`, `LICENCE.broadcom`,
    `bcm2711-rpi-4-b.dtb`, `overlays/disable-bt.dtbo`, `overlays/disable-wifi.dtbo`, `lyte.img` (the kernel),
    `config.txt` and `lyte.txt`. The `.dtb` and `.dtbo` files are built with the kernel.
*   **Other forms:** `./build.sh test` runs the quick checks. The USB check runs in every build. `./build.sh emulate` starts the result in the emulator.
*   **Why:** it never writes to a disk or card, so it can't overwrite the ODE card. Copying is a separate step.

#### 2. `./kernel/lyte.config`

*   **What:** the kernel features to turn on. The build starts from `allnoconfig`, which has everything off.
    The list as built is `kernel/lyte.config`, which also turns on memory areas for older devices, stack
    protection and a restart 5 seconds after a kernel crash.

| Purpose | Must be on |
|---|---|
| Pi 4 | `ARCH_BCM2835`, `MAILBOX`, `BCM2835_MBOX`, `RASPBERRYPI_FIRMWARE`, `CLK_BCM2835`, `CLK_RASPBERRYPI`, `BCM2835_POWER`, `RASPBERRYPI_POWER`, `PINCTRL_BCM2835`, `GPIO_RASPBERRYPI_EXP`, `REGULATOR_FIXED_VOLTAGE` |
| USB | `PCI`, `PCI_MSI`, `PCIE_BRCMSTB`, `RESET_RASPBERRYPI`, `USB_SUPPORT`, `USB`, `USB_PCI`, `USB_XHCI_HCD`, `USB_XHCI_PCI` |
| Network | `NET`, `INET`, `IPV6`, `NETDEVICES`, `ETHERNET`, `NET_VENDOR_BROADCOM`, `BCMGENET`, `BROADCOM_PHY`, `NET_RX_BUSY_POLL` |
| Timing | `HIGH_RES_TIMERS`, `NO_HZ_IDLE`, `HZ_100`, `PREEMPT` |
| Running programs | `BLK_DEV_INITRD`, `BINFMT_ELF`, `DEVTMPFS`, `PROC_FS`, `SYSFS`, `MULTIUSER`, `FUTEX`, `EPOLL`, `POSIX_TIMERS` |
| Safety and results | `WATCHDOG`, `BCM2835_WDT`, `PANIC_ON_OOPS`, `NEW_LEDS`, `LEDS_CLASS`, `LEDS_GPIO`, `PRINTK`, `TTY`, `SERIAL_AMBA_PL011` and its console |

*   **Must be off:** `MODULES`, `BLOCK`, `MMC`, `SOUND`, `DRM`, `CFG80211`, `BT`, `HID`, `USB_STORAGE`.
*   **Check:** the build stops if a name in either list isn't as it should be.
*   **USB power saving** is turned off on the kernel's start line, so the DAC is never put to sleep.

#### 3. `./kernel/0001-xhci-report-every-10-ms.patch`

*   **What:** changes the USB chip's shortest time between reports from 40,000 ns to 10,000,000 ns in
    `drivers/usb/host/xhci-pci.c`.
*   **Why:** Linux has no setting for this on the Pi 4's kind of USB chip.
*   **Side effect:** finding and setting up the DAC takes a little longer, as those steps also wait up to
    10 ms each.

#### 4. `./init/starter.c`

*   **What:** the first program. It keeps full rights and has no network connection. In order, it:
    1.  opens the system folders `/proc`, `/sys` and `/dev`;
    2.  checks the hardware: one core in use, the network port, the USB chip and the watchdog. What it finds
        goes to serial;
    3.  sets how long network interrupts may stay off, and turns on the network port. Linux gives it an address
        for the cable by itself;
    4.  starts the receiver;
    5.  then wakes once a second to feed the watchdog, check on the receiver, and give any newly plugged-in USB
        device's file to the receiver's user (number 1000).
*   **How the receiver shows it is alive:** it writes one letter to a pipe about once a second, during a wake-up it
    has anyway: `d` if the DAC is playing as it should, `n` if it isn't or there is none. After 3 seconds with nothing, the starter stops it. After any stop, it waits 1 second and starts
    it again, for as long as needed. It keeps feeding the watchdog during this, so only a hang of the starter or
    Linux restarts the Pi.
*   **Why a stop happened** goes to serial. Showing it in `eta-tui` waits for the owner's decision on faults.
*   **The owner's three measures** are RAM, running programs and interrupts. The starter measures them every 10 seconds and
    hands them to the receiver through a pipe. The receiver sends them to every sender in ETA's list of DACs (OUTPUTS), where
    the DAC's address would be, so `eta-tui` shows them on `o`. Start-up time, counted from when Linux starts, is there too.
    They go to serial once, 10 seconds after a change. The light no longer blinks them (the owner's decision, 2026-12-22).
*   **The green LED**, once the receiver reports for the first time:

| Green LED | Meaning |
|---|---|
| Steady | Every check passed, and the DAC is playing as it should |
| Fast blinking | Started, but a check failed, or the DAC is missing or not playing properly. It turns steady once that is put right |
| Off, or a repeating pattern of slow flashes | Lyte OS didn't start. The Pi's own start-up software uses this light for its errors |

#### 5. `./rx/main.c`

*   **What:** the receiver's single loop, as in "One wake-up, every 10 ms". **In stage 1** it takes the DAC and plays
    silence. The network comes in stage 2.
*   **"Playing as it should"**, checked every second: 44,100 samples a second within 2%, the queue never ran out, no
    packet failed, and the DAC's feedback kept arriving. So the green light can't be steady with a DAC that isn't
    taking sound.
*   **Settings**, read from the kernel's start line, all optional: `lyte.name` (letters, digits and hyphens,
    default `Lyte-OS`), `lyte.buffer_ms` (10 to 500, default 20). A bad value is
    reported on serial and the default used.
*   **Rights:** it opens the network connection, then becomes user 1000 with no special rights. It can open the
    DAC because the starter gives it that file.

*   **Also made in stage 1:** `./rx/settings.h`, which reads the settings, its check `./tests/test_settings.c`, and
    `./kernel/initramfs.list`, the list of what goes inside the kernel file. `lyte.test=stop` and
    `lyte.test=freeze` break the receiver on purpose for the emulator test.

#### 6. `./rx/eta.c` and `./rx/eta.h`

*   **What:** ETA's receiver rules, with no Linux or USB calls, so tests can run on the Mac. Message in,
    actions out.
*   **States:** no sender, idle, playing, no DAC.
*   **Handles:** HELLO, PROBE, OPEN, CLOSE, status every 100 ms, and ending
    a stream after 2 seconds without sound. Everything else is refused as ETA's rules say.
*   **Buffer:** a fixed ring of 600 ms. Each packet goes in by its stream position. Missing sound plays as
    silence and counts as a gap; late packets are dropped and counted.
*   **Device ID:** worked out from the Pi's serial number with a fixed one-way calculation, so the serial
    number itself isn't sent.
*   **Buffer from `eta-tui`** (`b`, 10 to 500 ms; the owner's request, 2026-12-22): SET ends the stream, the sender starts it
    again at the new level, and it lasts until the power goes off. Under 17 ms the silence kept queued shrinks with it:
    simulated, 15 ms still wakes about 100 times a second, 10 ms about 200.
*   **Not yet:** the fault text in the status message.
*   **ETA's shared files:** `./eta/` holds exact copies of ETA's message and timing code. Each build checks them.

#### 7. `./rx/net.c`

*   **What:** one UDP connection on port 47111, IPv6 addresses of the local cable only. Collects all waiting
    packets, up to 64 at a time, without network interrupts. Checks ten times a second whether the cable is
    connected; if not, it forgets the sender.

#### 8. `./rx/usb.c` and `./rx/usb.h`

*   **What:** the DAC. It starts from `usb_out.c` in ETA's `usb-direct` branch and the DAC search in
    its `usb-direct.c`.
*   **What the rest of the receiver can ask of it:**

| Call | What it does |
|---|---|
| `usb_open` | Finds and takes the first suitable DAC. Says "none" or "not suitable" if it can't |
| `usb_start(size, rate)` | Sets the DAC's sample size and rate, also while it runs |
| `usb_formats`, `usb_name` | What the DAC can play, and its name |
| `usb_wait(until)` | Sleeps until the USB interrupt or the given time |
| `usb_collect` | Takes back finished pieces, follows the feedback, counts errors |
| `usb_left` | How much sound is queued, by the clock |
| `usb_piece`, `usb_send` | Gives room for the next 1 ms, already silent; then queues it |

*   **Kept from ODE:** reading the description, setting the clock, following the feedback, memory shared with the USB
    chip. The four feedback transfers stay at 4 ms each. Shorter ones would run dry between wake-ups.
*   **Changed:** 32 pieces of 1 ms, in place of 8 of up to 4 ms, with 8 KB of memory each. A new position rule, because
    ODE's expects a look every 0.5 ms.
*   **Removed:** ODE's fallback to Linux's sound system, giving the DAC back, and the hand-over between two threads.
*   **Suitable means:** high-speed USB Audio 2, stereo, with feedback, at 16, 24 or 32 bits. Anything else counts as no DAC.
*   **The owner's DAC:** ODE's last stream had exactly 4 ms queued if it ran at 192 kHz, which matches ODE's direct
    USB output. So it is probably suitable. The first card test settles it.

#### 9. No test tone

The owner decided on 2026-12-22 that there is no test tone. The DAC plays silence from power-on, and the check in file 5
shows whether it works. The first real sound is music from ETA, in stage 2.

#### 10. `./boot/config.txt` and `./boot/lyte.txt`

*   **`config.txt`**, for the Pi's start-up software. The owner never needs to change it:

```text
arm_64bit=1
kernel=lyte.img
cmdline=lyte.txt
enable_uart=1
dtoverlay=disable-bt
dtoverlay=disable-wifi
disable_splash=1
```

*   **`lyte.txt`**, one line, which must stay one line. The owner may change the name and the buffer:

```text
lyte.name=Lyte-OS lyte.buffer_ms=20 maxcpus=1 usbcore.autosuspend=-1 console=ttyAMA0,115200 loglevel=4
```

*   **Why `maxcpus=1` is in the owner's file:** this kernel can't have it built in when the start-up software
    also passes settings, and the Pi 4's other cores can't be turned off later. The starter checks it, so
    removing it by accident shows as a failed check instead of going unnoticed.

#### 11. `./tests/test_usb.c` (stage 1) and `./tests/test_eta.c` (stage 2)

*   **What:** small checks that run on the Mac with no extra tools.
    *   ETA: each state change; lost, late, repeated and damaged packets; positions near the number limit;
        a cable change; a restart of the sender.
    *   USB: the real code runs against a pretend DAC, in the Linux copy, in every build. It covers following the DAC's
        speed, the USB chip's clock drifting, late wake-ups, unplugging and coming back, and 300,000 damaged
        descriptions. 
    *   The extra wake-up, in the ETA test: a pause of 15 ms plays with no gap, and one of 25 ms counts one.
*   **`./tests/play.sh`**, run by `./build.sh play`: ETA's own Linux sender plays its test signal to the receiver.

#### 12. `./docs/receiver-rules.md`

*   **What:** the list promised in Choice 1. Every receiver rule in `SPEC.md` and every special case in
    `eta-rx`, each marked "handled", with its test, or "left out", with the reason. **Written before
    `rx/eta.c`.**

#### 13. `./NOTICE`

*   **What:** the licences and sources of the kernel, the Pi's start-up files, ETA and the ODE USB code.

### Files to change

| File | Change | Why |
|---|---|---|
| `./CLAUDE.md` | "No Linux kernel" becomes "a cut-down Linux kernel"; the design's new location | The rule now contradicts the design |
| `./README.md` | New description, how to build, how to copy to a card | It describes the first plan |
| `./HANDOVER.md` | Decisions made and the next step | The next session reads it first |
| `./docs/base-comparison.md` | One line at the top: set aside on 2026-12-22, kept for reference | It recommends Zephyr |
| `./setup-mac.sh` | Remove the Zephyr and Circle parts; install Lima (2.3.1 when checked), and keep QEMU, the emulator | They are no longer used, and the build needs Lima |

### File to delete

*   `./PLAN.md`: replaced by this document. Its history stays in Git.

### Separate work in the ETA project

Not part of Lyte OS, and only with the owner's go-ahead. Music doesn't depend on it.

*   `docs/SPEC.md`: the new optional status field for fault text, as a new revision.
*   `common/eta_proto.h`: its number.
*   `linux/eta-send/main.c`, which the Windows sender also uses: show the text as the last error, and clear
    it when it goes away.
*   `tests/test_proto.c`: a message with and without the field.

### Order, and what stops the work

| Stage | What gets built | Continue only if |
|---|---|---|
| 0. Set-up | "Files to change" and "File to delete" above | Done on 2026-12-22 |
| 1. Base system and DAC | Files 1 to 5, 8, 10 and 13, and the USB test | The green LED is steady with the DAC plugged in, within 10 seconds of power |
| 2. Appears in ETA | File 12 first, then 6, 7 and the ETA tests | The device is listed and accepts the PC |
| 3. Music | Nothing new | Every goal in the table is met, or the owner accepts the difference |

Stage 1 was built on 2026-12-22. It passes the pretend DAC test and the emulator test. On the
owner's Pi the green light is steady with the DAC plugged in (2026-12-22). Still to measure there: seconds to steady,
interrupts a second, unplugging the DAC, and five restarts.

Stages 2 and 3 were built on 2026-12-22 and pass the same tests, plus `./build.sh play`. The next step is music on the
owner's Pi, with the steps in `README.md`.

**Windows timing** is measured alongside stage 1 with the existing ODE receiver. It decides the buffer size. The
owner went ahead without it: 20 ms can be raised in `lyte.txt` if there are gaps.

#### Stage 1, for the owner (about 5 minutes)

1.  Take the ODE card out of the Pi and put it away.
2.  Put a **spare** SD card in the Mac. Check its name and size: everything on it will be erased.
3.  In Raspberry Pi Imager, choose "Use custom" as the operating system, pick `build/lyte-os-card.img`, and write it to
    that card. Skip any extra settings it offers.
4.  Put the card in the Pi, with the DAC plugged in. The network cable isn't needed yet.
5.  Turn the Pi on and time it. Watch the **green** light. It blinks fast at first, then turns steady once the DAC is
    playing silence. The red one may go out; that is normal.
6.  Still blinking, or off, after 30 seconds: note what both lights do.
    Otherwise connect a sender, wait 10 seconds and press `o` in `eta-tui`. The interrupts must be under 200 a second, also
    with music playing.
7.  Unplug the DAC. The green light should blink fast within a few seconds. Plug it back in: it should turn steady again.
8.  Pull the plug and turn the Pi on again five times. It should reach steady green each time.
9.  Put the ODE card back.

### Verification

*   **Build:** `./build.sh` finishes with no warnings, and the USB test and the checks on kernel settings pass.
*   **In the emulator** (QEMU's `raspi4b` machine): the kernel starts, exactly two programs run, a receiver that is
    stopped or frozen on purpose is started again, and a missing USB chip, a missing one-core setting or a bad setting is reported instead of
    stopping the system. The starter prints this to serial, and `./build.sh emulate` fails if the text isn't
    there within 30 seconds. The emulator has the Pi's network port, but not its USB chip or green light, so it
    proves nothing about those two. `./tests/hello.py` calls the system over that network port as
    a PC would, and it must answer and report ten times a second.
*   **On the Mac:** `./build.sh test` passes. With `./build.sh play`, ETA's own sender plays its test signal to the receiver in the
    Linux copy, with a pretend DAC, and every sample matches.
*   **Only on the real Pi:** the USB chip, network port, watchdog restart, start-up time, interrupts, gaps, the DAC,
    unplugging, and the 20 power cuts. Each goal is checked the way the Goals table says.

--------------------------------------------------------------------------------

*Drafted with EGM*
