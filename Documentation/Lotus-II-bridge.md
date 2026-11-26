# Lotus II: nonblocking Mega 2560 / W5100 bridge

This branch keeps Lotus II at 19200 baud and replaces Hayesduino's blocking
data forwarding with a queued, polled W5100 transport. The tested hardware is
an ATmega2560 with a W5100 Ethernet controller. The installed application is
the v4 build tested on 26 November 2026.

It is based on `bug-fixes-pass-1` at
`4d57bcf9a16b04dc87b921d1854151f8faa54038`. The transport is newly written
Hayesduino code. MiSTer's MidiLink informed the independent send/receive
design; its Linux socket/threading code was not copied or ported.

## What failed

The old data path called `EthernetClient.write()` synchronously. The legacy
Ethernet driver waited for TX space and then SEND_OK in that call. While it
waited, the main loop could not forward received TCP data to the Amiga or
drain newly arriving serial data. Captures showed valid race packets followed
by the Vampire stream stopping mid-packet, while MiSTer continued sending.

The first transport revision bounded these waits but still blocked inside
the write call. The later queued revision removed that wait, but its initial
completion fallback required the hardware read pointer to match a saved
target exactly. Hardware diagnostics exposed why that fallback was too strict:

```text
pending length = 1
saved end      = 60DD
hardware TX_WR = 60DE
hardware TX_RD = 60DE
TX free space  = 1024
socket status  = 17 (ESTABLISHED)
interrupts     = 05 (RECV | CON; no SEND_OK)
command        = 00 (accepted)
```

The hardware reported an empty transmit buffer, with both pointers one byte
beyond the saved end and SEND_OK absent. Waiting for the exact saved target
kept the batch pending. The 1024-byte AVR queue and then the 255-byte usable
UART receive ring filled, ending the call with `uart-rx-saturated`.

The reason for the hardware pointer shift and missing SEND_OK remains
unconfirmed. These observations do not establish a particular silicon erratum.

## Changes that made the sustained link work

- `W5100Bridge` owns the active socket's SEND/RECV commands. A 1024-byte AVR
  ring retains bytes until a send completes, with at most one SEND in flight.
- SEND and RECV are issued once and polled on later main-loop passes. The
  active data path does not call synchronous EthernetClient read/write
  methods or spin waiting for command acceptance or TCP acknowledgment.
- TCP receive continues while a SEND awaits completion, once the command
  register clears. Reads are capped by UART write space and 32 bytes per pass.
- SEND batches can contain up to 512 available bytes, including across the
  AVR queue's wrap point. There is no wait to fill a batch. Small maximum
  batches could not sustain 19200 baud during long ACK delays in the tests;
  the larger limit handles the approximately 384 bytes arriving in 200 ms.
- SEND_OK remains normal completion. If it is absent, after SEND acceptance
  the pump samples both hardware TX pointers twice and also requires fully
  free hardware TX space. Stable equal TX_RD/TX_WR plus full free space
  releases the batch once, even when the current hardware end differs from
  the saved end. The batch is never resent, avoiding duplicate payload.
- The UART RX ring is increased from 64 to 256 bytes with a build flag applied
  to the sketch and Arduino C++ core. A full AVR TX queue applies backpressure
  by pausing serial reads; it is not itself treated as a failed send.
- Command acceptance has a 100 ms deadline; SEND completion and lack of TX
  space have 2000 ms deadlines. A W5100 TIMEOUT, closed socket or saturated
  UART ring ends the call explicitly with NO CARRIER.
- Queue, escape and pending-send state reset across hang-up and new calls.
  While escaped into command mode, already queued sends continue; received
  TCP payload waits for ATO.
- Command input is bounded by the existing 81-byte command buffer, retaining
  a terminator instead of appending beyond the buffer on long input.
- USB diagnostics include status/interrupt/command registers, TX free space,
  TX/RX pointers, pending length/end/age, byte counts and queue/UART high water
  marks. `RECOVER` records a completion with a shifted hardware end; `STALL`
  records a SEND still pending after 100 ms. These short records are emitted
  only when the USB UART has enough free write space, without waiting.
  Raw TCP payload is no longer copied to the USB debug console.
- Server housekeeping and legacy synchronous writes no longer run on the
  active data socket. Incoming-call banners and command-mode notices are not
  inserted into TCP payload. Additional incoming calls wait during a call.
- Outgoing call setup no longer sleeps for one second after CONNECT. Incoming
  auto-answer constructs the exact RAM string `ATA`; the old code used an
  ordinary strcpy on a flash-string pointer and included a newline that
  prevented the exact ATA comparison.
- The legacy driver helpers used outside the data pump also have bounded
  command/register reads and send waits, rather than unbounded loops.

Board pins, disabled touchscreen/display configuration, EEPROM layout and
existing Hayes commands are retained. This branch does not adopt the separate
`fix/buffer-stability` branch's default RTS/CTS behavior. Legacy `+++` handling
is retained, including forwarding its first two plus signs and not implementing
guard times. The Lotus modem protocol escapes plus signs in binary frames.

## Build from source

To install the already compiled image, use the
[no-IDE upload quick start](../firmware/mega2560/README.md#easiest-upload-no-ide-or-compilation).
It needs Arduino CLI and the AVR board package, with no Python or sketch
libraries. The steps below are only needed to rebuild or modify the firmware.

The tested toolchain is Arduino CLI 1.6.0, Arduino AVR core 1.8.6, Ethernet
1.1.2 and SD 1.3.0. Python 3.8 or later runs the build helper.

```text
python tools/build_firmware.py --install-deps
```

Use `--cli /path/to/arduino-cli` if it is not on PATH. By default dependencies
are installed under `.build/arduino`, with a complete isolated Ethernet copy
overlaid by this repository's modified library files. The helper stages the
sketch into a directory named Hayesduino and compiles with:

```text
--fqbn arduino:avr:mega:cpu=atmega2560
--build-property compiler.cpp.extra_flags=-DSERIAL_RX_BUFFER_SIZE=256
```

The flag must also apply to HardwareSerial.cpp, not just the sketch. Output
is `.build/firmware/Hayesduino.ino.hex`. `--tool-root` can reuse an existing
portable tool root containing `data`, `downloads`, and `sketchbook` directories.
The user's installed Ethernet library is not overwritten.

The prebuilt, application-only image is
[`firmware/mega2560/Hayesduino.ino.hex`](../firmware/mega2560/Hayesduino.ino.hex).
It is the tested v4 image: 35,608 flash bytes and 3,993 bytes of static RAM,
leaving 4,199 bytes for stack/local storage. Its SHA-256 is:

```text
0ddc06b99aa9f9dd8b9bacd82890bed454eadd56d3bff526ca47cfd9da461f75
```

Upload with the usual Mega 2560 wiring programmer, verified port, 115200 baud
and normal flash verification. Use the application-only HEX, not a
bootloader-inclusive image. For example, substituting the config and port:

```text
avrdude -C <avrdude.conf> -p atmega2560 -c wiring -P <serial-port> -b 115200 -D -U flash:w:firmware/mega2560/Hayesduino.ino.hex:i
```

AVRDUDE verified all 35,608 uploaded application bytes. A separate checksummed
STK500v2 read confirmed all 4,096 EEPROM bytes still matched the pre-update
backup. That backup is device-specific and is not needed to build this branch.
The USB boot banner is `Hayesduino Lotus II async bridge v4`.

## Modem setup used for the game

Use matching Lotus modem builds, PAL, 19200 8N1, no character translation and
no RTS/CTS or XON/XOFF. On Hayesduino, send `ATS200=19200` at its current baud,
then switch the terminal to 19200 before sending `ATV1` and `ATE0`. ATE0 is
essential because this firmware's echo setting also applies in data mode.
ATS200 changes the current session; the tested board still boots at its
saved 2400 baud after a reset.

On MiSTer use `ATQ0`, `AT&D0`, `ATTEL0`, `AT&K0` and `ATTRANS0` before dialing.
End any old call before preparing a new one. To call Hayesduino directly,
set `ATS0=0` there, dial `ATDT<Hayesduino-IP>:6300` from MiSTer, then answer
with `ATA` when Hayesduino reports RING. Check text both ways, leave the
terminals without hanging up and start Lotus. Outgoing Hayesduino calls use
the usual `ATDT<host>:<port>` syntax.

Opening the USB debug console can reset the board: start USB capture before
baud setup and dialing, and do not reopen it during a game.

## Validation and remaining work

Run the real pump against fake W5100 registers:

```text
python tools/test_bridge.py
```

The runner supports g++, clang++, or an installed Windows MSVC C++ toolchain.
Tests cover two two-minute duplex runs at 1920 bytes/s in each direction
(230,400 bytes each way per run), variable and constant 200 ms ACK delays,
receive during pending SEND, queue wrap/backpressure, limited TX space,
missing/stale completion interrupts, 16-bit pointer and millisecond wrap,
command/send/space deadlines, closed/timeout states, UART saturation and redial.
They also reproduce shifted empty TX pointers and check exact byte delivery
without resend, rejecting contradictory free-space or unaccepted commands.

The physical relay session carried three shared game stages over about
16 minutes on one TCP connection. The user confirmed both games stayed linked
and progressed. There were 26 pointer recoveries, no STALL reports and no
firmware-initiated hang-up. The call was later ended deliberately to test a
direct connection. Its final queue high water was 63/1024 bytes; UART high
water was 5/255 bytes.

The user subsequently confirmed they were using the Lotus
`Lotus2-SAGA-r5-modem-fix1` build during testing; the installed game files on
both machines were not independently hashed. The later fix2 game package
adds repeated opening-handshake signals to tolerate a missed initial signal.
Fix1 already includes the Fast RAM relocation correction. Fix2 does not
change the race packet protocol, so this distinction does not invalidate
the observed in-race firmware failure or its recovery with v4.

| Stage | MiSTer valid packets | Vampire valid packets | Duration | Max packet gap, MiSTer / Vampire |
| --- | ---: | ---: | --- | --- |
| 0007 | 9,141 | 9,504 | 6m 34s | 73 / 82 ms |
| 0138 | 5,856 | 6,271 | 4m 17s | 81 / 94 ms |
| 0207 | 7,062 | 7,368 | 5m 07s | 72 / 119 ms |

The relay trace also recorded two bad-CRC packets and eight incomplete frames
from the Vampire; MiSTer had none in the three shared stages. Some incomplete
frames can involve transitions. Two short frames clearly occurred during a
race; inserting one missing zero into one of them uniquely restored its CRC.
These rare integrity faults are not localized to the game, UART or W5100.
The successful hang recovery is not proof of a byte-perfect link. A physical
binary transfer or passive CRC comparison at UART ingress is still useful.

Direct-call testing also exercised the incoming path. The one-hour USB capture
recorded 47 direct-call pointer recoveries, spanning more than seventeen
minutes from the first to the last, with no transport failure report.
The user was still testing that path when these notes were prepared. It has
no PC wire trace, so no direct-call CRC statistics are claimed.

## References

- [W5100 datasheet](https://docs.wiznet.io/assets/files/W5100_DS_V128E-68b8612e5ec92bb4cdf8f53cf6bfb8a9.pdf),
  especially command/interrupt registers and TX pointer/free-space descriptions.
- [MidiLink modem](https://github.com/MiSTer-devel/MidiLink_MiSTer/blob/master/modem.c)
  and [TCP implementation](https://github.com/MiSTer-devel/MidiLink_MiSTer/blob/master/tcpsock.c),
  architectural references for independently progressing serial/TCP paths.
