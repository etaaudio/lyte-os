A small system for the Raspberry Pi 4 with one job: ETA in from a direct network cable, bit-perfect out to a USB DAC. It speaks ETA @ETA@.

**Download:** `lyte-os-@V@-card.img.xz`. It starts with a 20 ms buffer.

**Put it on a card:** use a **spare** SD card, as everything on it is erased. In Raspberry Pi Imager choose **Use custom**, pick the file as it is (no unpacking), and skip the extra settings. Then plug in the DAC and the network cable, and turn the Pi on.

**You need:** a Raspberry Pi 4, a USB DAC, and a Mac or PC with [ETA](https://github.com/etaaudio/ETA/releases/latest) on the other end of the cable. On a Mac: ETA 0.5.0 or newer.

**Tested by GitHub:** the card starts in an emulator, which has no USB. A build from the same day played on one real Pi 4 with one DAC, from a Mac over the cable: 10 minutes at 44.1 kHz with nothing missing, about 42 interrupts a second. This exact file hasn't been on a Pi, nor have a Windows PC or another DAC been tested properly.

**Good to know:** any computer with ETA on the same cable can pair by itself. Buffers of 2 ms and less still have gaps in the music: change the buffer with `b` in `eta-tui`.

**Unplugging the DAC while it plays:** plug it back in and the music comes back by itself. After a short unplug that takes a few seconds. After a longer one the Pi may restart itself, 9 seconds after the DAC went, and the music may take 20 to 30 seconds to come back. This timing, and the latest repairs for unplugging, were tested on a computer but not yet on a real Pi.

The Linux kernel in it is GPL-2.0: its source, patches and settings are listed in `NOTICE` at this tag.
