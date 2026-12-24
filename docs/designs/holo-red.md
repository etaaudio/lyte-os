# A card for the HoloAudio Red

Status: a test card, written 2026-12-24. Nobody here has a Red, and Lyte OS has not run on one. The board's settings are from ZeeFlow
(https://github.com/Comzee/ZeeFlow), whose author tried them on a real Red.

The Red is a Compute Module 4 (CM4) whose own USB goes to a USB processor and then a USB DDC: I2S, AES, coax and optical out. To Lyte OS that
is a USB DAC, so the receiver stays the same. The card starts a Raspberry Pi 4 as well.

| | Raspberry Pi 4 | CM4 in the Red |
|---|---|---|
| USB controller | a chip on PCI | built into the processor, off unless `config.txt` says `otg_mode=1` |
| Linux driver | `xhci-pci` | `xhci-plat`, with the same core, so patches 0002 and 0004 apply; 0006 is 0001 for it |
| Power | the PCI chip's own | a power domain Linux turns on, so `CONFIG_PM=y` |
| Hub 1-1 gone | the chip stopped: start again after 9 s | may be the DDC itself: never start again for it |

Also on it: the clock selector and the longer wait for a DAC that doesn't answer (`fix/dac-answers`).

What the sender shows, as there may be no other way to look inside: the DAC's name with the maker:product number of everything on USB but
hubs, or those numbers and what is wrong; the interrupts by source.

Only a Red can show:

- whether `otg_mode=1` turns the controller on, as in Raspberry Pi OS, and it then finds the DDC;
- whether the controller honours "no interrupt for this one". If not, there are up to thousands of interrupts a second, and the sound may still be whole;
- whether the DDC describes itself as Lyte OS expects (USB Audio 2, high speed, with feedback);
- its network port. The driver is the Pi 4's.

With two DACs on USB (the DDC, and one on USB-OUT) the DDC, 152a:87c0, is taken first.
If the controller doesn't start, the next try is the older one, `dwc2`.
