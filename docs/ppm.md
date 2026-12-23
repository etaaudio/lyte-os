# Clock differences (ppm): readings for our testing

1 ppm is 1 sample in a million: at 44.1 kHz, one sample every 23 seconds. Every clock is off by a little; the sender follows the DAC.

## ETA's own figure is not a measurement

`eta status` and `eta-tui` show "ppm vs the DAC". It is how hard the sender steers at that moment to hold the buffer at its size.
2026-12-23, Mac to the real Pi, read every 5 seconds: it wandered between -176 and +78. With nothing being changed for over 4 minutes
(20 ms, 0.25 ms sends) it went from -153 up to +78 and back to -8, still moving (`build/ppm.log`). So don't read a clock's error from it.

## The USB test card's figures

`./build.sh usbtest`, shown as `DAC +x+-y, USB +x+-y ppm`:

- **DAC:** the DAC's clock against the USB chip's. The DAC asks for its speed in 1/65,536 of a sample for each 0.125 ms, so nothing
  has to be counted in whole samples. Averaged since sound last ran out.
- **USB:** the USB chip's clock against the Pi's own. A core that never sleeps sees the chip's tick within a few millionths of a
  second. Being 5 us off at each end of 10 seconds is 1 ppm; over 10 minutes, under 0.02.
- **DAC against the Pi:** add the two.
- **+-:** how far the last 10 seconds were from the average. Large: not settled, or the DAC's requests jump about.

It says how fast the DAC runs against the Pi, not against true time: the Pi's own clock is off by some ppm too.

## Measured with it

2026-12-23, real Pi 4 and Eitr 2, 44.1 kHz, from `build/usbtest-pi.log`:

| Clocks | ppm |
|---|---|
| DAC against the USB chip | +126 (within 0.4 over the last 10 s, after about 3 minutes) |
| USB chip against the Pi | -146 (within 0.8) |
| DAC against the Pi | about -20 |

Later readings on that card (+408, falling to +130) are wrong: the DAC catches up after sound ran out, and the average began too
soon. The next build waits 15 seconds first.

## Fast card playing, 2026-12-23 (2 ms, 0.125 ms sends)

ETA steering ppm, 2-minute averages: +0.5 (-27 to +86; -4 after the first half minute) and -4.6 (-29 to +16). DAC against the Mac from the played position: about -22, middle half of the pairs -78 to +1, so not settled.
