**An alpha for a Raspberry Pi 4 with a Pi2AES on top, not yet tried on a real one.** It has only run in an emulator. If you only use a USB DAC, take the [normal Lyte OS](https://github.com/etaaudio/lyte-os/releases/latest). This is home-made: Pi 2 Design, who make the Pi2AES, have nothing to do with it.

Lyte OS turns the Pi into an ETA receiver: music from ETA on a computer goes over the network, bit-perfect, to the Pi2AES or a USB DAC. It speaks ETA @ETA@.

**New since the [first Pi2AES beta](https://github.com/etaaudio/lyte-os/releases/tag/v1.1.1-pi2aes-beta)**

- **USB DACs work too.** If one is plugged in and on when the Pi starts, it plays. If none is found within 5 seconds, the Pi2AES plays.
- **It stores whole songs.** With ETA Player's play mode "Stored", the Pi keeps songs in its memory and plays on when the network is weak or gone for a while.
- **It plays in sync with other receivers,** as Lyte OS has since 1.2.0. While several play, all but the first now and then leave out or repeat a sample, so those aren't bit-perfect. How closely a Pi2AES stays with the others hasn't been measured.

**Before you start**

- Get a **spare** SD card: everything on it is erased. Keep the card you use now; putting it back undoes everything.
- You need a Mac or PC with [ETA](https://github.com/etaaudio/ETA/releases/latest) on the same network as the Pi. On a Mac: ETA 0.5.0 or newer; 1.2.0 for playing in sync, 1.2.7 for "Stored".

**Steps**

1. Download `lyte-os-@V@-card.img.xz`. In Raspberry Pi Imager choose **Use custom**, pick the file as it is (no unpacking), and skip the extra settings.
2. Turn the Pi off and unplug it. Swap the SD card, connect the network cable, and connect your DAC to the Pi2AES or to USB.
3. **Turn the volume right down.** Turn the Pi on.
4. Look at the Pi's green light. **Steady:** ready. **Blinking fast:** something is wrong, for example no DAC was found.
5. **Lyte-Pi2AES** should show up in ETA, with the DAC it uses. Pair with it, play something, and turn the volume up slowly.

**Going back:** turn the Pi off, unplug it, and put your own card back in.

**Good to know**

- **One output at a time.** To change between USB and the Pi2AES, turn the Pi off, plug the USB DAC in or out, and turn it on again. Pulling out a USB DAC while it plays doesn't move the music to the Pi2AES.
- The Pi2AES plays PCM from 44.1 to 192 kHz, 16 and 24 bit. No DSD.
- It starts with a 20 ms buffer.
- Any computer with ETA on the same network can pair by itself.

**If it doesn't play,** please say in a [GitHub issue](https://github.com/etaaudio/lyte-os/issues) what the green light does, which Pi2AES version you have, and what ETA shows for Lyte-Pi2AES. Good news is welcome too.

**Tested:** GitHub built this card from the source at this tag and started it in an emulator of a Raspberry Pi 4, which has no Pi2AES and no USB. Separately, on a Mac, its receiver played to a pretend Pi2AES (Linux's loopback sound card): 13 tracks, 44.1 to 192 kHz in 16 and 24 bit, arrived without one wrong or missing sample. So did a stored song, also with the network gone for 3.5 seconds. With 1 in 20 packets lost, the first stored song had 60 ms of silence in it, most likely because the test computer was busy; the next 10 were exact. Whether a real Pi2AES is found and plays cleanly, and how a USB DAC plays with this card, can only be tested on a real Pi.

The Linux kernel in it is GPL-2.0: its source, patches and settings are listed in `NOTICE` at this tag.
