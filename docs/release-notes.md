A small system for the Raspberry Pi 4 with one job: ETA in from a direct network cable, bit-perfect out to a USB DAC. It speaks ETA @ETA@.

**Download:** `lyte-os-@V@-card.img.xz`. It starts with a 20 ms buffer.

**Put it on a card:** use a **spare** SD card, as everything on it is erased. In Raspberry Pi Imager choose **Use custom**, pick the file as it is (no unpacking), and skip the extra settings. Then plug in the DAC and the network cable, **turn the volume right down**, and turn the Pi on.

**You need:** a Raspberry Pi 4, a USB DAC, and a Mac or PC with [ETA](https://github.com/etaaudio/ETA/releases/latest) on the other end of the cable. On a Mac: ETA 0.5.0 or newer; 1.2.0 for playing in sync.

**Only for the Raspberry Pi 4 with a USB DAC.** For a HoloAudio Red take [Lyte OS (red)BETA](https://github.com/etaaudio/lyte-os/releases/tag/v1.1.1-red-beta), for a Pi2AES [Lyte OS (Pi2AES) BETA](https://github.com/etaaudio/lyte-os/releases/tag/v1.1.1-pi2aes-beta).

**New in 1.2.0: it plays in sync with other receivers.** With ETA 1.2.0, a receiver you turn on joins the music by itself. The first receiver plays every sample as it is; the others now and then leave out or repeat one to stay with it, so they aren't bit-perfect while several play. One Pi by itself plays as before. This needs the normal card's fast mode, which is on.

If you have one receiver, you don't need this version, and it won't sound different.

**Tested only on a computer:** ETA's Linux sender plays to two receivers with pretend DACs, 100 millionths apart in speed: they stay 8 to 12 millionths of a second together. GitHub starts the card in an emulator, which has no USB. **Neither playing in sync nor this card has run on a real Pi yet.** Two different DACs may be further apart, as a DAC doesn't say how long it takes itself.

**Tested on a real Pi:** a build of 1.1.0's code, on one Pi 4 with one DAC, from a Mac over the cable: 2.5 minutes at 44.1 kHz with nothing missing, and about 18 interrupts a second. A Windows PC or another DAC hasn't been tested properly.

**Going back to 1.1.1:** write the [1.1.1 card](https://github.com/etaaudio/lyte-os/releases/tag/v1.1.1) to the SD card the same way. Nothing else needs changing.

**Good to know:** any computer with ETA on the same cable can pair by itself. Buffers of 2 ms and less still have gaps in the music: change the buffer with `b` in `eta-tui`.

**Unplugging the DAC while it plays:** plug it back in and the music comes back by itself. After a short unplug that takes a few seconds. After a longer one the Pi may restart itself, 9 seconds after the DAC went, and the music may take 20 to 30 seconds to come back. This timing, and the latest repairs for unplugging, were tested on a computer but not yet on a real Pi.

The Linux kernel in it is GPL-2.0: its source, patches and settings are listed in `NOTICE` at this tag.
