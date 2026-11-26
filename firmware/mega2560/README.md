# Tested Mega 2560 / W5100 application

## Easiest upload: no IDE or compilation

The prebuilt HEX can be uploaded with **Arduino CLI**. The Arduino IDE,
Python, Ethernet library and SD library are not required for this route.
This image is for the **ATmega2560 / W5100 Hayesduino hardware** with a
working Mega 2560 serial bootloader and the existing board pin assignments.

### Windows

1. Download the Windows ZIP of [Arduino CLI](https://docs.arduino.cc/arduino-cli/installation/#download)
   and extract it to a folder.
2. Download [`Hayesduino.ino.hex`](Hayesduino.ino.hex) using GitHub's **Download
   raw file** button. Put it beside `arduino-cli.exe`.
3. Connect the board's USB programming connection or its correctly wired
   FTDI programming adapter. Close any terminal or serial monitor using that
   programming port. Uploading restarts the board, so finish any modem call first.
4. Open PowerShell in that folder. Install the board tools once:

   ```powershell
   .\arduino-cli.exe core update-index
   .\arduino-cli.exe core install arduino:avr@1.8.6
   ```

5. Find the board/adapter's serial port:

   ```powershell
   .\arduino-cli.exe board list
   ```

   Note its port, such as COM11. An FTDI adapter may be listed as an unknown
   board; the upload command below explicitly selects the Mega 2560.

6. Upload and verify, replacing COM11 with the port on your computer:

   ```powershell
   .\arduino-cli.exe upload --fqbn arduino:avr:mega:cpu=atmega2560 --port COM11 --input-file ".\Hayesduino.ino.hex" --verify
   ```

   Wait for a successful result. `upload` uses the supplied HEX without
   compiling the source; `--verify` checks the uploaded image. Arduino CLI
   selects the Mega's wiring programmer and 115200 upload baud automatically.
   This command writes application flash and does not request an EEPROM reset
   or bootloader replacement.

7. Reconnect the terminal at the modem's saved baud rate. For the tested
   board that is 2400 after a restart. Send `ATS200=19200`, switch the terminal
   to 19200, then send `ATV1` and `ATE0` before setting up a Lotus call.

On macOS or Linux, install Arduino CLI for that platform, use `arduino-cli`
instead of `.\arduino-cli.exe`, and substitute the serial port shown by
`arduino-cli board list` (for example `/dev/ttyUSB0`). The upload options are
the same. The programming baud is separate from the Amiga-facing modem baud.

If the port is missing or busy, check the USB data cable/adapter driver and
close the program holding the port. See [Arduino's upload troubleshooting](https://support.arduino.cc/hc/en-us/articles/4403365313810-If-your-sketch-doesn-t-upload).

Official reference: [Arduino CLI upload options](https://docs.arduino.cc/arduino-cli/commands-reference/arduino-cli_upload/).

## Image details

`Hayesduino.ino.hex` is the application-only v4 build tested on 26 November
2026 at 19200 baud with Lotus II and MiSTer. It contains 35,608 application
bytes and does not contain the bootloader or device-specific EEPROM data.

SHA-256:

```text
0ddc06b99aa9f9dd8b9bacd82890bed454eadd56d3bff526ca47cfd9da461f75
```

The USB banner is `Hayesduino Lotus II async bridge v4`.
See [the change and build documentation](../../Documentation/Lotus-II-bridge.md)
for dependencies, upload example, modem settings, test results and known limits.
