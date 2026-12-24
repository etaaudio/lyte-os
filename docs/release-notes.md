A small system for the Raspberry Pi 4 with one job: ETA in from a direct network cable, bit-perfect out to a USB DAC. It speaks ETA @ETA@.

**Download:** `lyte-os-@V@-card.img.xz`. It starts with a 20 ms buffer.

**Put it on a card:** use a **spare** SD card, as everything on it is erased. In Raspberry Pi Imager choose **Use custom**, pick the file as it is (no unpacking), and skip the extra settings. Then plug in the DAC and the network cable, and turn the Pi on.

**You need:** a Raspberry Pi 4, a USB DAC, and a Mac or PC with [ETA](https://github.com/etaaudio/ETA/releases/latest) on the other end of the cable. On a Mac: ETA 0.5.0 or newer.

**New in 1.1:** about 18 interrupts a second while playing, down from 51 with 1.0's way the same morning. Sent network packets are cleared away when the next one goes out, and small clean-ups are saved up and done together. Don't expect it to sound different.

**Tested by GitHub:** the card starts in an emulator, which has no USB. A build of the same code was tried on one real Pi 4 with one DAC, from a Mac over the cable: 2.5 minutes at 44.1 kHz with nothing missing. A completely full network send queue was only tested in the emulator; normal music doesn't come near it. A Windows PC or another DAC hasn't been tested properly.

**Going back to 1.0:** write the [1.0.0 card](https://github.com/etaaudio/lyte-os/releases/tag/v1.0.0) to the SD card the same way. Nothing else needs changing.

**Good to know:** any computer with ETA on the same cable can pair by itself. Buffers of 2 ms and less still have gaps in the music: change the buffer with `b` in `eta-tui`.

**Unplugging the DAC while it plays:** plug it back in and the music comes back by itself. After a short unplug that takes a few seconds. After a longer one the Pi may restart itself, 9 seconds after the DAC went, and the music may take 20 to 30 seconds to come back. This timing, and the latest repairs for unplugging, were tested on a computer but not yet on a real Pi.

The Linux kernel in it is GPL-2.0: its source, patches and settings are listed in `NOTICE` at this tag.
