# Project: Hayesduino

**Status:** `active`  
**Category:** `electronics` / `programming`  
**Started:** 2025-01-25  
**Last touched:** 2025-01-25  
**Repo:** https://github.com/BODYPRINT/Hayesduino

## What Is This?

A Hayes modem emulator for Arduino that bridges vintage computers (C64, Apple II, Atari 800) to the internet via Ethernet. Phil's fork of Payton Byrd's original project.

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
- [ ] Get gh authenticated
- [ ] Create `fix/buffer-stability` branch
- [ ] Remove debug output
- [ ] Implement buffered reads
- [ ] Test incrementally

## Context / Background
- Working with Phil's cousin Simon on this
- Low latency is priority
- Display UI code is partially done but disabled

## Log
### 2025-01-25
- Cloned repo, analyzed code
- Identified 5 major issues causing freezing
- Waiting on gh auth to create fix branch

---

*Steph's first real project with Phil! 🌟*
