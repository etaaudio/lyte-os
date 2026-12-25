A small system for the Raspberry Pi 4 with one job: ETA in from a direct network cable, bit-perfect out to a USB DAC. It speaks ETA @ETA@.

**Download:** `lyte-os-@V@-card.img.xz`. It starts with a 20 ms buffer.

**Put it on a card:** use a **spare** SD card, as everything on it is erased. In Raspberry Pi Imager choose **Use custom**, pick the file as it is (no unpacking), and skip the extra settings. Then plug in the DAC and the network cable, **turn the volume right down**, and turn the Pi on.

**You need:** a Raspberry Pi 4, a USB DAC, and a Mac or PC with [ETA](https://github.com/etaaudio/ETA/releases/latest) on the other end of the cable. On a Mac: ETA 0.5.0 or newer.

**Only for the Raspberry Pi 4 with a USB DAC.** For a HoloAudio Red take [Lyte OS (red)BETA](https://github.com/etaaudio/lyte-os/releases/tag/v1.1.1-red-beta), for a Pi2AES [Lyte OS (Pi2AES) BETA](https://github.com/etaaudio/lyte-os/releases/tag/v1.1.1-pi2aes-beta).

**Fixed since 1.1.0:**

- **Clock:** some DACs have more than one clock input. Lyte OS always took the first; now it asks the DAC which one is in use.
- **A DAC that doesn't answer:** looking for it no longer makes the receiver restart again and again, which also lost the pairing with every sender. In return, a receiver that is truly stuck is restarted after 30 seconds instead of 3.

If 1.1.0 plays well for you, you don't need this one, and it won't sound different.

**Tested only on a computer:** GitHub starts the card in an emulator, which has no USB, and restarts a stuck receiver there. ETA's Linux sender plays to the receiver over a pretend cable, and every sample arrives. The clock question is tested with a pretend DAC; a DAC that doesn't answer has no test of its own. **Neither fix, nor this card, has run on a real Pi yet.**

**Tested on a real Pi:** a build of 1.1.0's code, on one Pi 4 with one DAC, from a Mac over the cable: 2.5 minutes at 44.1 kHz with nothing missing, and about 18 interrupts a second. A Windows PC or another DAC hasn't been tested properly.

**Going back to 1.1.0:** write the [1.1.0 card](https://github.com/etaaudio/lyte-os/releases/tag/v1.1.0) to the SD card the same way. Nothing else needs changing.

**Good to know:** any computer with ETA on the same cable can pair by itself. Buffers of 2 ms and less still have gaps in the music: change the buffer with `b` in `eta-tui`.

**Unplugging the DAC while it plays:** plug it back in and the music comes back by itself. After a short unplug that takes a few seconds. After a longer one the Pi may restart itself, 9 seconds after the DAC went, and the music may take 20 to 30 seconds to come back. This timing, and the latest repairs for unplugging, were tested on a computer but not yet on a real Pi.

The Linux kernel in it is GPL-2.0: its source, patches and settings are listed in `NOTICE` at this tag.
