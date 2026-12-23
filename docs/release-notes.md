**Experimental.** A small system for the Raspberry Pi 4 with one job: ETA in from a direct network cable, bit-perfect out to a USB DAC. It speaks ETA @ETA@.

| Download | For |
|---|---|
| `lyte-os-@V@-card.img.xz` | **Start with this one.** 20 ms buffer |
| `lyte-os-fast-@V@-card.img.xz` | Experiment: small buffers, one core that never rests |
| `lyte-os-notick-@V@-card.img.xz` | Experiment: the fast card with fewer interrupts |
| `lyte-os-clang-@V@-card.img.xz` | Experiment: the notick card with a differently built kernel |

**Put it on a card:** use a **spare** SD card, as everything on it is erased. In Raspberry Pi Imager choose **Use custom**, pick the file as it is (no unpacking), and skip the extra settings. Then plug in the DAC and the network cable, and turn the Pi on.

**You need:** a Raspberry Pi 4, a USB DAC, and a Mac or PC with [ETA](https://github.com/etaaudio/ETA/releases/latest) on the other end of the cable. On a Mac: ETA 0.5.0 or newer.

**Tested by GitHub:** each card starts in an emulator, which has no USB. Earlier builds of the normal, fast and notick cards played on one real Pi 4 with one DAC. These exact files haven't, nor has the clang card, a Windows PC or another DAC.

**Good to know:** any computer with ETA on the same cable can pair by itself. The fast cards start at a 1 ms buffer, where music still has gaps: choose 20 ms with `b` in `eta-tui`.

The Linux kernel in it is GPL-2.0: its source, patches and settings are listed in `NOTICE` at this tag.
