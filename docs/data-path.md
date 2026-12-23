# Where the music waits, from the computer to the DAC

For newcomers. Lyte OS in normal mode, with a 20 ms buffer and a send every 0.25 ms.

    1. COMPUTER (sender)
       Waiting area ........ room for about 250 ms; the music app fills it
            |
            |  Ethernet cable: 4,000 small packets a second, almost no delay
            v
    2. RASPBERRY PI (Lyte OS)
       Ethernet chip ....... letterbox: packets wait until the Pi wakes, every 10 ms      0 to 10 ms
       Memory .............. sorting table: puts packets in order, keeps what USB has
                             no room for (it could hold 600 ms)                           0 ms
       USB queue ........... conveyor belt to the DAC, room for 32 ms                     20 down to 10 ms
            |                                                                             -------------
            |  USB cable: a steady stream, in time with the DAC's own clock       together: always 20 ms
            v
    3. USB DAC
       Its own small buffer: size not known to us

**The buffer you choose is the three on the Pi together,** not each of them.

| Moment | Ethernet chip | Memory | USB queue | Together |
|---|---|---|---|---|
| The Pi just woke | 0 ms | 0 ms | 20 ms | 20 ms |
| 5 ms later | 5 ms | 0 ms | 15 ms | 20 ms |
| Just before it wakes again | 10 ms | 0 ms | 10 ms | 20 ms |

With 50 ms, the USB queue fills to 32 ms and the other 18 stay in memory. Under about 14 ms the USB queue would run out
before the next wake-up, so the Pi sets a timer and wakes in between: `docs/interrupts.md`.

Worked out from the code (`rx/eta.c`, `rx/usb.h`, `kernel/0001-xhci-report-every-10-ms.patch`), rounded to whole
milliseconds. The time the sound spends in the computer and in the DAC comes on top.
