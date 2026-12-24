**Only for a Raspberry Pi 4 with a Pi2AES on top, and not yet tried on a real one.** It has only run in an emulator. For a USB DAC, use [Lyte OS 1.1.0](https://github.com/etaaudio/lyte-os/releases/tag/v1.1.0). This is a home-made beta: Pi 2 Design, who make the Pi2AES, have nothing to do with it.

Lyte OS turns the Pi into an ETA receiver: music from ETA on a computer goes over the network, bit-perfect, to the Pi2AES. It speaks ETA @ETA@.

**Before you start**

- Get a **spare** SD card: everything on it is erased. Keep the card you use now; putting it back undoes everything.
- You need a Mac or PC with [ETA](https://github.com/etaaudio/ETA/releases/latest) on the same network as the Pi. On a Mac: ETA 0.5.0 or newer.

**Steps**

1. Download `lyte-os-pi2aes-beta-card.img.xz`. In Raspberry Pi Imager choose **Use custom**, pick the file as it is (no unpacking), and skip the extra settings.
2. Turn the Pi off and unplug it. Swap the SD card, and connect the network cable and your DAC to the Pi2AES.
3. **Turn the volume right down.** Turn the Pi on.
4. Look at the Pi's green light. **Steady:** ready. **Blinking fast:** something is wrong, for example the Pi2AES was not found.
5. **Lyte-Pi2AES** should show up in ETA. Pair with it, play something, and turn the volume up slowly.

**Going back:** turn the Pi off, unplug it, and put your own card back in.

**Good to know**

- Sound comes out of the Pi2AES only. A USB DAC does nothing with this card.
- PCM from 44.1 to 192 kHz, 16 and 24 bit. No DSD.
- It starts with a 20 ms buffer.
- Any computer with ETA on the same network can pair by itself.

**If it doesn't play,** please say what the green light does, which Pi2AES version you have, and what ETA shows for Lyte-Pi2AES.

**Tested:** GitHub built this card from the source at this tag and started it in an emulator of a Raspberry Pi 4, which has no Pi2AES. The part that plays was tested with a pretend one: every sample arrived. Whether a real Pi2AES is found, plays cleanly, and how many interrupts there are while it plays, can only be tested on a real one.

The Linux kernel in it is GPL-2.0: its source, patches and settings are listed in `NOTICE` at this tag.
