A small system for the Raspberry Pi 4 with one job: ETA in from a direct network cable, bit-perfect out to a USB DAC. It speaks ETA @ETA@.

**Download:** `lyte-os-@V@-card.img.xz`. It starts with a 20 ms buffer.

**Put it on a card:** use a **spare** SD card, as everything on it is erased. In Raspberry Pi Imager choose **Use custom**, pick the file as it is (no unpacking), and skip the extra settings. Then plug in the DAC and the network cable, **turn the volume right down**, and turn the Pi on.

**You need:** a Raspberry Pi 4, a USB DAC, and a Mac or PC with [ETA](https://github.com/etaaudio/ETA/releases/latest) on the other end of the cable. On a Mac: ETA 0.5.0 or newer; 1.2.0 for playing in sync, 1.2.7 for "Stored".

**Only for the Raspberry Pi 4 with a USB DAC.** For a HoloAudio Red take [Lyte OS (red)BETA](https://github.com/etaaudio/lyte-os/releases/tag/v1.1.1-red-beta), for a Pi2AES [Lyte OS (Pi2AES) ALPHA](https://github.com/etaaudio/lyte-os/releases/tag/v2.0.0-pi2aes-alpha).

**New in 2.3.0:** a small safety fix in how it reads messages from the network: a part that is missing from a message can't be mistaken for one that is there. Nothing else changes, and it won't sound different. All ETA projects carry the number 2.3 now, which is why it jumps from 2.0. 2.0.0 plays with ETA 2.3 too, so there is no hurry to change the card.

**Since 2.0.0 it stores whole songs.** With ETA Player on the Mac and its play mode "Stored", the Pi keeps whole songs in its memory, all of it but 100 MB, and plays on when the network is weak or gone for a while.

**Tested only on a computer:** the same rules on pretend networks that lose packets or stop for 10 seconds, and the card in an emulator, which has no USB. **This card hasn't run on a real Pi yet.** On a real Pi, storing songs has been shown with [βETA OS](https://github.com/etaaudio/beta-os), which shares this code: with the network cable out for 38 seconds the music played on without a gap.

**Tested on a real Pi:** a build of 1.1.0's code, on one Pi 4 with one DAC, from a Mac over the cable: 2.5 minutes at 44.1 kHz with nothing missing, and about 18 interrupts a second. A Windows PC or another DAC hasn't been tested properly.

**Going back to 2.0.0:** write the [2.0.0 card](https://github.com/etaaudio/lyte-os/releases/tag/v2.0.0) to the SD card the same way. Nothing else needs changing.

**Good to know:** any computer with ETA on the same cable can pair by itself. Buffers of 2 ms and less still have gaps in the music: change the buffer with `b` in `eta-tui`.

**Unplugging the DAC while it plays:** plug it back in and the music comes back by itself. After a short unplug that takes a few seconds. After a longer one the Pi may restart itself, 9 seconds after the DAC went, and the music may take 20 to 30 seconds to come back. This timing, and the latest repairs for unplugging, were tested on a computer but not yet on a real Pi.

The Linux kernel in it is GPL-2.0: its source, patches and settings are listed in `NOTICE` at this tag.
