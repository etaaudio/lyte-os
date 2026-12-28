<p align="center"><img src="https://raw.githubusercontent.com/etaaudio/ETA/main/docs/images/logo/eta-player.png" alt="Lyte OS logo" width="128"></p>
<h1 align="center">Lyte OS</h1>
<p align="center">A Raspberry Pi 4 that does one thing: play your music to a USB DAC or a Pi2AES.</p>

<p align="center"><b><a href="https://github.com/etaaudio/lyte-os/releases/latest">Download Lyte OS</a></b> (experimental)</p>

**New to this? Start with [ODE](https://github.com/etaaudio/open-design-endpoint-gentoo) instead.** It works on more Pis and has a web page for everything. Lyte OS is the bare version for people who like it minimal. Nobody expects it to sound different.

## What you need

- A **Raspberry Pi 4**, and a **USB DAC** or a **Pi2AES** (alpha: not yet tried on a real one)
- A **spare** SD card: everything on it is erased
- A network cable, straight from the Pi to your computer
- [ETA](https://github.com/etaaudio/ETA/releases/latest) on a Mac or Windows PC

## Set it up

1. **Download** the file that ends in `card.img.xz` from the [download page](https://github.com/etaaudio/lyte-os/releases/latest). No need to unpack it.
2. **Write it to the card** with [Raspberry Pi Imager](https://www.raspberrypi.com/software/): choose **Use custom** and pick the file. If it offers extra settings, skip them.
3. Turn your amp **down**.
4. Put the card in the Pi. Connect the DAC, then the network cable straight to your computer, then the power.
5. Wait for the **steady green light**. Open ETA Player and play. Turn the amp up slowly.

**Fast blinking** means it is still starting, or it can't find a working DAC.

With a Pi2AES on the Pi and a USB DAC plugged in, the USB DAC plays if it is on when the Pi starts.

Version 1.1 was tried on one Pi 4 with one DAC, from a Mac. The newest version hasn't been tried on a real Pi yet. Under the [MIT licence](LICENSE); the Linux kernel in it is GPL-2.0, and [NOTICE](NOTICE) lists the rest.

---

**[Advanced](docs/ADVANCED.md)**: settings, measurements, playing from a PC, and building it yourself.
