# Project: Hayesduino

**Status:** `active`  
**Category:** `electronics` / `programming`  
**Started:** 2025-01-25  
**Last touched:** 2025-01-25  
**Repo:** https://github.com/BODYPRINT/Hayesduino

## What Is This?

A Hayes modem emulator for Arduino that bridges vintage computers (C64, Apple II, Atari 800) to the internet via Ethernet. Fork of Payton Byrd's original project.

Features:
- AT command emulation
- "Dial" hostnames via `ATDT host:port`
- Accept incoming connections (BBS hosting!)
- Address book with spoof numbers
- Optional touchscreen display (WIP)

## Current Issue

**Problem:** Rapid TX/RX flashing and connection freezing, especially with one particular game.  
**Suspected cause:** Buffer overflow / data throughput bottleneck.

### Root causes identified:
1. ❌ Debug `Serial.write("::available::");` on every byte
2. ❌ Single-byte read/write (no buffering)
3. ❌ SD card write on every byte
4. ❌ Blocking `delay()` calls (1000ms, 5000ms)
5. ❌ Arduino serial buffer only 64 bytes

## Goals
- [ ] Fix stability issues (freezing)
- [ ] Maintain low latency
- [ ] Eventually: finish touchscreen UI

## Next Actions
- [x] Create `fix/buffer-stability` branch
- [x] Remove debug output
- [x] Implement buffered reads
- [x] Implement hardware flow control (RTS/CTS)
- [ ] Test flow control with high-speed transfers
- [ ] Test Knights of the Sky game

## Context / Background
- Collaborative retro gaming project
- Low latency is priority
- Display UI code is partially done but disabled

## Log
### 2025-01-26
- Studied Zimodem and tcpser source code for flow control implementation
- Implemented proper hardware flow control (RTS/CTS):
  - Added 256-byte circular TX buffer with backpressure handling
  - Added `canSendToComputer()` to check RTS from computer before sending
  - Added `txEnqueue()`/`txDequeue()` for buffered, flow-controlled writes
  - Added `updateCtsOutput()` to assert/deassert CTS based on RX buffer
  - Added `serviceTxBuffer()` for main loop integration
  - Added AT&K0/AT&K3 commands to disable/enable flow control
- Flow control enabled by default for safety at high speeds
- Created FLOWCONTROL_IMPL.md with detailed implementation notes

### 2025-01-25
- Cloned repo, analyzed code
- Identified 5 major issues causing freezing
- Created fix/buffer-stability branch with initial fixes
- Created DiagnosticTest sketch for signal testing
- Tested all DTE/DCE signals with multimeter - all working!
- Discovered signals are inverted (normal for RS-232 level shifter)
- Fixed pin directions: DCD now OUTPUT, DTR now INPUT
- Fixed DCD signal routing (was going to wrong pin)
- Phil tested: **BBS login at 19200 baud - STABLE!** 🎉
- Next: Test Knights of the Sky game
