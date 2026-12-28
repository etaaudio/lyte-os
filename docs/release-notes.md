A small system for the Raspberry Pi 4 with one job: ETA in from a direct network cable, bit-perfect out to a USB DAC or a Pi2AES. It speaks ETA @ETA@.

**Download:** `lyte-os-@V@-card.img.xz`. It starts with a 20 ms buffer.

**Put it on a card:** use a **spare** SD card, as everything on it is erased. In Raspberry Pi Imager choose **Use custom**, pick the file as it is (no unpacking), and skip the extra settings. Then connect the DAC, by USB or to the Pi2AES, and the network cable, **turn the volume right down**, and turn the Pi on.

**You need:** a Raspberry Pi 4, a USB DAC or a Pi2AES with a DAC, and a Mac or PC with [ETA](https://github.com/etaaudio/ETA/releases/latest) on the other end of the cable. On a Mac: ETA 0.5.0 or newer; 1.2.0 for playing in sync, 1.2.7 for "Stored".

**Only for the Raspberry Pi 4.** For a HoloAudio Red take [Lyte OS (red)BETA](https://github.com/etaaudio/lyte-os/releases/tag/v1.1.1-red-beta).

**The Pi2AES part is an alpha, not yet tried on a real one.** It has only run in an emulator and against a pretend Pi2AES, where 13 tracks from 44.1 to 192 kHz in 16 and 24 bit arrived without one wrong or missing sample. This is home-made: Pi 2 Design, who make the Pi2AES, have nothing to do with it.

- **One output at a time.** To change between USB and the Pi2AES, turn the Pi off, plug the USB DAC in or out, and turn it on again. Pulling out a USB DAC while it plays doesn't move the music to the Pi2AES.
- **With a Pi2AES on the Pi, turn a USB DAC on first.** One that is found later than 5 seconds after the start has to wait for the next start.
- The Pi2AES plays PCM from 44.1 to 192 kHz, 16 and 24 bit. No DSD.
- If it doesn't play, please say in a [GitHub issue](https://github.com/etaaudio/lyte-os/issues) what the green light does, which Pi2AES version you have, and what ETA shows for Lyte-OS. Good news is welcome too.

**New in 2.4.0**

- **One card for USB DACs and the Pi2AES.** Until now the [Pi2AES](https://github.com/etaaudio/lyte-os/releases/tag/v2.0.0-pi2aes-alpha) had a card of its own. If a USB DAC is plugged in and on when the Pi starts, it plays. If none is found within 5 seconds, the Pi2AES plays. It shows up in ETA as Lyte-OS, no longer as Lyte-Pi2AES. Without a Pi2AES nothing changes: it waits for your USB DAC, as before.
- **Another computer can't get in between two of your songs** any more.
- **A format your DAC refuses** no longer stops the music for good: after three tries the song plays in another one.
- **A DAC pulled out just between two songs** no longer brings an old song back later.

**Since 2.0.0 it stores whole songs.** With ETA Player on the Mac and its play mode "Stored", the Pi keeps whole songs in its memory, all of it but 100 MB, and plays on when the network is weak or gone for a while.

**Tested only on a computer:** the same rules on pretend networks that lose packets or stop for 10 seconds, and the card in an emulator, which has no USB. **This card hasn't run on a real Pi yet.** On a real Pi, storing songs has been shown with [βETA OS](https://github.com/etaaudio/beta-os), which shares this code: with the network cable out for 38 seconds the music played on without a gap.

**Tested on a real Pi:** a build of 1.1.0's code, on one Pi 4 with one DAC, from a Mac over the cable: 2.5 minutes at 44.1 kHz with nothing missing, and about 18 interrupts a second. A Windows PC or another DAC hasn't been tested properly.

**Going back to 2.0.0:** write the [2.0.0 card](https://github.com/etaaudio/lyte-os/releases/tag/v2.0.0) to the SD card the same way. Nothing else needs changing.

**Good to know:** any computer with ETA on the same cable can pair by itself. Buffers of 2 ms and less still have gaps in the music: change the buffer with `b` in `eta-tui`.

**Unplugging the DAC while it plays:** plug it back in and the music comes back by itself. After a short unplug that takes a few seconds. After a longer one the Pi may restart itself, 9 seconds after the DAC went, and the music may take 20 to 30 seconds to come back. This timing, and the latest repairs for unplugging, were tested on a computer but not yet on a real Pi.

The Linux kernel in it is GPL-2.0: its source, patches and settings are listed in `NOTICE` at this tag.
