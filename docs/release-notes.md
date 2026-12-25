**For the HoloAudio Red only, and not yet tried on a real one.** For a Raspberry Pi 4, use [Lyte OS 1.1.1](https://github.com/etaaudio/lyte-os/releases/tag/v1.1.1). This is a home-made beta: HoloAudio didn't make or approve it.

Lyte OS turns the Red into an ETA receiver: music from ETA on a computer goes over the network, bit-perfect, to the Red's own outputs (I2S, AES, coax, optical). It speaks ETA @ETA@.

**New since the first Red beta:** the same fixes as Lyte OS 1.1.1, neither tried on a real device yet.

- **Clock:** some DACs have more than one clock input. Lyte OS always took the first; now it asks which one is in use.
- **A DAC that doesn't answer:** looking for it no longer makes the receiver restart again and again, which also lost the pairing with every sender. In return, a receiver that is truly stuck is restarted after 30 seconds instead of 3.

**Before you start**

- Get a **spare** microSD card: everything on it is erased. Keep the Red's own card safe; putting it back undoes everything.
- You need a Mac or PC with [ETA](https://github.com/etaaudio/ETA/releases/latest) on the same network as the Red.

**Steps**

1. Download `lyte-os-red-beta.2-card.img.xz`. In Raspberry Pi Imager choose **Use custom**, pick the file as it is (no unpacking), and skip the extra settings.
2. Turn the Red off and unplug it. Swap the microSD card.
3. Unplug USB-IN, leave USB-OUT empty, and plug in the network cable.
4. **Turn the volume right down.** Plug the Red in and turn it on.
5. Within a minute **Lyte-OS** should show up in ETA. Pair with it, play something, and turn the volume up slowly.

**Going back:** turn the Red off, unplug it, and put its own card back in.

**If it doesn't play,** please send a picture of what ETA shows for Lyte-OS, above all the line with the DAC's name: it says what the Red has on USB and what went wrong. If Lyte-OS never shows up, say so, and whether the network socket's lights are on.

**Good to know**

- PCM only, no DSD: up to 768 kHz if the Red's own USB part offers it. I2S takes that much; the other outputs stop at 192 kHz.
- Leave USB-OUT empty: Lyte OS plays to the Red's own outputs, and a DAC in that socket can't be chosen yet. That is planned for the next beta.
- The Red's screen, remote and other music services do nothing while this card is in.

**Thanks to [ZeeFlow](https://github.com/Comzee/ZeeFlow)** (MIT), whose settings for the Red, tried by its author on a real one, are used here.

**Tested:** GitHub starts the card in an emulator of a Raspberry Pi 4, without USB. Lyte OS itself has not run on a Red: its USB, network and outputs can only be tested on a real one.

The Linux kernel in it is GPL-2.0: its source, patches and settings are listed in `NOTICE` at this tag.
