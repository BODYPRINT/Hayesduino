# Tested Mega 2560 / W5100 application

`Hayesduino.ino.hex` is the application-only v4 build tested on 26 November
2026 at 19200 baud with Lotus II and MiSTer. It contains 35,608 application
bytes and does not contain the bootloader or device-specific EEPROM data.

SHA-256:

```text
0ddc06b99aa9f9dd8b9bacd82890bed454eadd56d3bff526ca47cfd9da461f75
```

Use the Mega 2560 wiring programmer at 115200 baud with normal verification.
The USB banner is `Hayesduino Lotus II async bridge v4`.
See [the change and build documentation](../../Documentation/Lotus-II-bridge.md)
for dependencies, upload example, modem settings, test results and known limits.
