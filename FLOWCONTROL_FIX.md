# Hayesduino Flow Control Fix Guide

## Summary of Issues

Based on diagnostic testing, we've confirmed:
1. All signals work correctly through the hardware
2. Signals are **inverted** due to RS-232 level shifter (this is normal)
3. The code has several issues with pin directions and flow control

---

## Issue 1: Pin Direction Mistakes

### Current Code (ModemBase.cpp constructor, ~line 81):
```cpp
pinMode(DCE_RI , OUTPUT);   // Pin 24 - RI out ✅ CORRECT
pinMode(DCE_RTS, OUTPUT);   // Pin 27 - This is CTS to computer ✅ CORRECT (misnamed)
pinMode(DCE_DCD, INPUT);    // Pin 25 - ❌ WRONG! Should be OUTPUT
pinMode(DCE_CTS, INPUT);    // Pin 22 - This is RTS from computer ✅ CORRECT (misnamed)
pinMode(DCE_DTR, OUTPUT);   // Pin 23 - ❌ WRONG! Should be INPUT
pinMode(DTE_DSR, OUTPUT);   // Pin 29 - Not connected, doesn't matter
```

### What It Should Be:
```cpp
pinMode(DCE_RI , OUTPUT);   // Pin 24 - RI to computer (OUTPUT)
pinMode(DCE_RTS, OUTPUT);   // Pin 27 - CTS to computer (OUTPUT) 
pinMode(DCE_DCD, OUTPUT);   // Pin 25 - DCD to computer (OUTPUT) ← CHANGED
pinMode(DCE_CTS, INPUT);    // Pin 22 - RTS from computer (INPUT)
pinMode(DCE_DTR, INPUT);    // Pin 23 - DTR from computer (INPUT) ← CHANGED
pinMode(DTE_DSR, OUTPUT);   // Pin 29 - DSR (not connected but leave as is)
```

---

## Issue 2: Naming Confusion

The pin names mix DTE/DCE perspectives. Here's a clearer mapping:

| Pin | Current Name | Better Name | Function |
|-----|--------------|-------------|----------|
| 22 | DCE_CTS | RTS_FROM_COMPUTER | Read computer's RTS (INPUT) |
| 23 | DCE_DTR | DTR_FROM_COMPUTER | Read computer's DTR (INPUT) |
| 24 | DCE_RI | RI_TO_COMPUTER | Output ring indicator (OUTPUT) |
| 25 | DCE_DCD | DCD_TO_COMPUTER | Output carrier detect (OUTPUT) |
| 27 | DCE_RTS | CTS_TO_COMPUTER | Output clear-to-send (OUTPUT) |

---

## Issue 3: Signal Inversion

Due to the RS-232 level shifter, signals are inverted:

### For INPUTS (RTS, DTR from computer):
- TTL LOW = Computer is asserting the signal (active)
- TTL HIGH = Computer has released the signal (inactive)

### For OUTPUTS (DCD, CTS, RI to computer):
The existing `toggleCarrier()` function handles DCD inversion via the S90 register.
CTS should work the same way - output LOW to assert, HIGH to de-assert (with S90=0).

---

## Issue 4: No Flow Control Implementation

The flow control code is mostly commented out. Here's what needs to happen:

### Reading RTS (computer wants to send):
```cpp
// Computer asserts RTS when it wants to send data
// With inversion: LOW = asserted, HIGH = not asserted
bool computerWantsToSend = (digitalRead(PIN_RTS_FROM_COMPUTER) == LOW);
```

### Writing CTS (telling computer it can send):
```cpp
// Assert CTS (allow sending) - with inversion, output LOW to assert
// De-assert CTS (stop sending) - with inversion, output HIGH to de-assert
void setCTS(bool allowSending) {
    if (_isSignalInverted) {
        digitalWrite(PIN_CTS_TO_COMPUTER, allowSending ? LOW : HIGH);
    } else {
        digitalWrite(PIN_CTS_TO_COMPUTER, allowSending ? HIGH : LOW);
    }
}
```

---

## Recommended Code Changes

### 1. Fix Pin Directions (ModemBase.cpp, constructor)

Change:
```cpp
pinMode(DCE_DCD, INPUT);
pinMode(DCE_DTR, OUTPUT);
```

To:
```cpp
pinMode(DCE_DCD, OUTPUT);   // DCD output to computer
pinMode(DCE_DTR, INPUT);    // DTR input from computer
```

### 2. Add Inversion Support for CTS (similar to DCD)

Add a new setting `_isCtsInverted` or use the same `_isDcdInverted` for all signals.

### 3. Add Flow Control to processData() (ModemBase.cpp, ~line 1584)

```cpp
void ModemBase::processData(EthernetClient *cl, File *myLogFile)
{
    // Check if computer's RTS is asserted (inverted: LOW = asserted)
    bool computerRTS = (digitalRead(DCE_CTS) == LOW);  // DCE_CTS is really RTS from computer
    
    // Only process incoming data if computer says it's ready
    if (!computerRTS) {
        // Computer not ready, don't send data to it
        return;
    }
    
    // ... rest of function
}
```

### 4. Add Buffer-Based CTS Control (Hayesduino.ino main loop)

```cpp
// In the main loop, after reading from ethernet:
int availableSpace = BUFFER_SIZE - currentBufferUsed;  // pseudocode

if (availableSpace < THRESHOLD) {
    // Buffer getting full, tell computer to stop
    digitalWrite(DCE_RTS, HIGH);  // De-assert CTS (inverted)
} else {
    // Buffer has space, allow computer to send
    digitalWrite(DCE_RTS, LOW);   // Assert CTS (inverted)
}
```

---

## Testing After Changes

1. Upload modified code
2. Open terminal on Amiga
3. Verify DCD works: `AT` command should get `OK` response
4. Try a connection: `ATDT somehost:23`
5. Monitor for freezing during high-speed data transfer

---

## Files to Modify

1. **ModemBase.h** - Consider renaming pins for clarity
2. **ModemBase.cpp** - Fix pin directions, add flow control
3. **Hayesduino.ino** - Add buffer-based CTS control in main loop

---

*Created by Steph 🌟 — 2025-01-25*
