# Which ETA rules Lyte OS follows

Written against ETA's `docs/SPEC.md`, revision 1.11, and `linux/eta-rx`, both at commit
`2eca5faa50919dfd8fff0005c3a1d7918bf65809`. The code is `rx/eta.c` (rules) and `rx/net.c` (cable).
"Test" is where it is checked: **E** `tests/test_eta.c`, **P** `tests/play.sh` (ETA's own sender),
**M** `tests/mac.sh` (ETA's Mac sender with UDP, twice on one Mac), **G** `tests/play_group.sh` (ETA's own sender to two of these receivers).

## Followed

| SPEC | Rule | Test |
|---|---|---|
| 2.3, 14 | Every length is checked before reading. Damaged packets are dropped | E |
| 2.5 | UDP port 47111, addresses of the local cable only, no splitting of packets, 48 bytes off the packet size. Answers go to the port last used | P |
| 3 | Wrong start bytes, version or type: dropped | E |
| 4.3 | Sound is placed by position. Missing sound plays as silence and counts as a gap. Late packets are dropped and counted. A packet that is only partly late keeps the rest | E |
| 4.3 | Sound from another address or stream is dropped, and the second is counted | E |
| 5.2 | Samples go to the DAC unchanged, in a format and rate the DAC listed | E, P |
| 6.2 | Unknown fields are skipped; a repeated field counts once, the last one | E |
| 7.2 | A message without its required fields is dropped | E |
| 7.3 | CAPS answers HELLO, and is sent again when the DAC comes or goes. One ERROR a second at most | E |
| 7.3, 9.1 | A format the DAC refuses three times in a row, although it lists it, is left out of CAPS, so the sender takes another one. It is back once the DAC was away for 2 seconds | E |
| 7.3 | A repeated OPEN is answered again and changes nothing. A CLOSE for another stream changes nothing | E |
| 7.3 | STATUS every 100 ms, in every state, once paired | E, P |
| 8.1 | Playback starts at the buffer level | E |
| 8.2, 1.6 | Any sending cycle from 250 to 4,000 µs. OPEN is refused if its packet count doesn't add up | E |
| 8.3 | PROBE is answered with the same size | P |
| 10.1 | The play position counts silence like sound. "Running" is 1 only while the stream's own sound plays | E, P |
| 10.3 | A group, on the normal card (fast mode): STATUS says how long after a cycle came the DAC plays it. With a leader's figure (SYNC) it holds the same: one frame left out or played twice at a time (two for DSD inside PCM), and one jump if it is more than 2 ms off. 2 s without SYNC and it plays by itself again. Leading, it never changes a frame. A figure over 550 ms is ignored, and so is a packet that comes over 0.5 ms off the usual, unless that lasts 0.2 s | E, **G** |
| 11 | Up to 8 paired senders, told apart by DEVICE_ID, then address and port. One plays at a time: another's OPEN gets BUSY, or takes over if it carries TAKEOVER, and the first is told TAKEN_OVER. That also counts while the next song waits for the end of the last (10.4). STATUS goes to all | E, `tests/test_songs.c`, M |
| 11.1 | A sender is known by its ID. If it comes from a new address, the old stream ends and it is answered there | E |
| 11.3 | Another sender on the same computer replaces the first, unless music is playing | E |
| 12.2 | States and what each message does in them. A new OPEN drops sound not yet handed to the DAC | E |
| 12.3 | A stream ends after 2 seconds without sound | E |

## Different on purpose

| SPEC | Lyte OS | Why |
|---|---|---|
| 2, 2.5 | UDP only. The SPEC says a receiver with UDP must also take raw Ethernet | Windows uses UDP, and network interrupts can only be kept off that way |
| 8.1 | Silence goes in front of the first sound, so the sound starts exactly at the buffer level | The DAC is already running |
| 12.2 | Up to about 20 ms already with the DAC plays out when a new stream opens in the same format | Dropping it would mean stopping the DAC |
| 4.3 | "Too far ahead" is what doesn't fit in 600 ms, not 200 ms | As `eta-rx` does. 200 ms can't work with buffers up to 500 ms |
| 11 | Every sender that says HELLO is paired. A ninth replaces the one not heard from longest, never the one playing. The list is only in memory: pulling the network cable or the power clears it | The owner's decision, 2026-12-22 |
| 11.1 | The device ID is worked out from the Pi's serial number, not random | Nothing is stored, and the ID must stay the same |
| 12.2 | If the DAC is lost, the receiver tells the sender, ends, and is started again | One way to recover from everything |

## Left out

| SPEC | What | Why |
|---|---|---|
| 2.6 | Announcing by DNS-SD | Optional. Windows and Linux senders find receivers with HELLO |
| 5.1 | Native DSD | Not in the first version. DSD inside PCM (DoP) works, as it is ordinary samples |
| 7.4 | SET: DAC or pairing changed from the PC. Ignored, which the SPEC allows. The buffer can be changed (10 to 500 ms), and in fast mode the USB block (0.125 to 2 ms; `eta rx usb`, for tests; automatic is 0.125) | There is one DAC, and every sender is paired |
| 6.3 | WAITING, and the arrival and write timing summaries | Optional. OUTPUTS lists the one DAC, with the Pi's own figures as its id; asking for it (SET) does nothing. No sender ever waits to be paired. Packets are collected every 10 ms, so their timing can't be measured |
| 10.1 | Several DACs | Not in the first version |
| 10.3 | Groups without fast mode | That receiver sleeps and collects packets every 10 ms, so it doesn't know when one came. It reports no lag, and senders then don't let it join |
| 10.3 | The DAC's own delay past USB | Unknown, so counted as 0: two different DACs may be a little apart by it |
