# Hayesduino Hardware Flow Control Implementation

## Analysis: What Zimodem Gets Right

Looking at Zimodem's `serout.ino`, they have a sophisticated flow control system:

### 1. Circular Output Buffer
```cpp
// Zimodem uses a circular buffer for serial output
static uint8_t TBUF[SER_WRITE_BUFSIZE];
static int TBUFhead = 0;  // Read position
static int TBUFtail = 0;  // Write position

static void enqueSerialOut(uint8_t c) {
    TBUF[TBUFtail] = c;
    TBUFtail++;
    if(TBUFtail >= SER_WRITE_BUFSIZE) TBUFtail = 0;
}
```

### 2. Flow Control Check Before Every Byte
```cpp
bool ZSerial::isSerialOut() {
    switch(flowControlType) {
        case FCT_RTSCTS:
            if(pinSupport[pinCTS]) {
                // CTS from computer: LOW = active (ready to receive)
                return (digitalRead(pinCTS) == ctsActive);
            }
            return true;
        case FCT_NORMAL:
        case FCT_AUTOOFF:
        case FCT_MANUAL:
            return XON_STATE;  // Software flow control
        case FCT_DISABLED:
        default:
            return true;
    }
}
```

### 3. Blocking with Backpressure
```cpp
void ZSerial::enqueByte(uint8_t c) {
    // Try direct write if buffer empty and flow control allows
    if(TBUFtail == TBUFhead) {
        if(isSerialOut()) {
            serialDirectWrite(c);  // Direct write
            return;
        }
    }
    
    // Otherwise queue and wait for space
    while(serialOutBufferBytesRemaining() < 1) {
        if(!isSerialOut())
            delay(1);  // Wait for flow control
        else
            serialOutDeque();  // Drain buffer
        yield();
    }
    enqueSerialOut(c);
}
```

### 4. Dequeue Pattern (Critical for Throughput)
```cpp
static void serialOutDeque() {
    // Only send if buffer has data AND serial port has space
    if((TBUFhead != TBUFtail) && 
       (HWSerial.availableForWrite() >= SER_BUFSIZE)) {
        serialDirectWrite(TBUF[TBUFhead]);
        TBUFhead++;
        if(TBUFhead >= SER_WRITE_BUFSIZE) TBUFhead = 0;
    }
}
```

---

## What tcpser Does

tcpser (for POSIX systems) enables hardware flow control via termios:

```c
// tcpser serial.c
tio.c_cflag = CS8 | CLOCAL | CREAD | CRTSCTS;  // Enable HW flow control
```

This tells the OS to handle RTS/CTS automatically, which Arduino doesn't support natively.

---

## Hayesduino Implementation Plan

### Phase 1: Add Output Buffer

Create a circular buffer in ModemBase for outgoing serial data:

```cpp
// ModemBase.h - Add to private section:
#define SERIAL_OUT_BUFFER_SIZE 256

class ModemBase : public Stream {
private:
    // Circular output buffer
    uint8_t _txBuffer[SERIAL_OUT_BUFFER_SIZE];
    volatile uint16_t _txHead;  // Read position
    volatile uint16_t _txTail;  // Write position
    
    // Flow control state
    bool _hardwareFlowControl;  // true = use RTS/CTS
    bool _rtsState;             // Current RTS input from computer
    
    // Internal methods
    bool canSendToComputer();
    int txBufferSpace();
    void txBufferEnqueue(uint8_t c);
    void txBufferDequeue();
    void txBufferFlush();
    
    // ...existing members...
};
```

### Phase 2: Flow Control Check Function

```cpp
// ModemBase.cpp

// Check if we're allowed to send to the computer
bool ModemBase::canSendToComputer() {
    if (!_hardwareFlowControl) {
        return true;  // Flow control disabled
    }
    
    // Read RTS from computer (pin 22, labeled DCE_CTS in code)
    // Signal is inverted by level shifter: LOW = asserted (ready)
    return (digitalRead(DCE_CTS) == LOW);
}

int ModemBase::txBufferSpace() {
    if (_txTail >= _txHead) {
        return SERIAL_OUT_BUFFER_SIZE - (_txTail - _txHead) - 1;
    }
    return _txHead - _txTail - 1;
}
```

### Phase 3: Buffered Write with Flow Control

```cpp
// ModemBase.cpp

void ModemBase::txBufferEnqueue(uint8_t c) {
    // If buffer empty and flow control allows, send directly
    if (_txHead == _txTail && canSendToComputer()) {
        if (_serial->availableForWrite() > 0) {
            _serial->write(c);
            return;
        }
    }
    
    // Wait for buffer space (with yield to prevent lockup)
    unsigned long startTime = millis();
    while (txBufferSpace() < 1) {
        txBufferDequeue();  // Try to drain
        if (millis() - startTime > 5000) {
            // Timeout - something is very wrong, force it
            break;
        }
    }
    
    // Add to buffer
    _txBuffer[_txTail] = c;
    _txTail = (_txTail + 1) % SERIAL_OUT_BUFFER_SIZE;
}

void ModemBase::txBufferDequeue() {
    if (_txHead == _txTail) return;  // Buffer empty
    if (!canSendToComputer()) return;  // Flow control blocked
    
    // Send as many bytes as serial port can accept
    while (_txHead != _txTail && 
           canSendToComputer() && 
           _serial->availableForWrite() > 0) {
        _serial->write(_txBuffer[_txHead]);
        _txHead = (_txHead + 1) % SERIAL_OUT_BUFFER_SIZE;
    }
}

void ModemBase::txBufferFlush() {
    unsigned long startTime = millis();
    while (_txHead != _txTail) {
        txBufferDequeue();
        if (millis() - startTime > 5000) break;  // Timeout
    }
    _serial->flush();
}
```

### Phase 4: Override write() to Use Buffer

```cpp
// ModemBase.cpp

size_t ModemBase::write(uint8_t c) {
    txBufferEnqueue(c);
    return 1;
}

// Add bulk write for efficiency
size_t ModemBase::write(const uint8_t *buffer, size_t size) {
    for (size_t i = 0; i < size; i++) {
        txBufferEnqueue(buffer[i]);
    }
    return size;
}
```

### Phase 5: Main Loop Integration

In `Hayesduino.ino`, add periodic buffer drain:

```cpp
void loop() {
    // ... existing code ...
    
    // Periodically drain TX buffer (flow control aware)
    modem.serviceTxBuffer();  // New method that calls txBufferDequeue()
    
    // ... rest of loop ...
}
```

And add the service method:

```cpp
// ModemBase.cpp
void ModemBase::serviceTxBuffer() {
    txBufferDequeue();
}
```

### Phase 6: Input Buffer Management (CTS to Computer)

When OUR buffer fills up, we need to tell the computer to stop:

```cpp
// In main loop or processData:

void updateCTSToComputer() {
    // Calculate available buffer space (Arduino RX buffer + our buffer)
    int rxAvailable = Serial1.available();
    int rxSpace = 64 - rxAvailable;  // Arduino has 64-byte RX buffer
    
    // If buffer getting full, de-assert CTS (tell computer to stop)
    // Signal is inverted: HIGH = de-assert (stop sending)
    if (rxSpace < 16) {
        digitalWrite(DCE_RTS, HIGH);  // CTS de-assert (inverted)
    } else {
        digitalWrite(DCE_RTS, LOW);   // CTS assert (inverted)
    }
}
```

---

## Complete Implementation Checklist

### ModemBase.h Changes
- [ ] Add `SERIAL_OUT_BUFFER_SIZE` define
- [ ] Add `_txBuffer[]`, `_txHead`, `_txTail`
- [ ] Add `_hardwareFlowControl` bool
- [ ] Add method declarations: `canSendToComputer()`, `txBufferEnqueue()`, etc.

### ModemBase.cpp Changes
- [ ] Initialize buffer in constructor: `_txHead = _txTail = 0;`
- [ ] Initialize flow control: `_hardwareFlowControl = true;`
- [ ] Implement `canSendToComputer()` - check RTS from computer
- [ ] Implement `txBufferEnqueue()` - buffer with backpressure
- [ ] Implement `txBufferDequeue()` - drain when allowed
- [ ] Implement `txBufferFlush()` - force drain
- [ ] Implement `serviceTxBuffer()` - for main loop
- [ ] Modify `write(uint8_t)` to use buffer

### Hayesduino.ino Changes
- [ ] Add `modem.serviceTxBuffer()` call in main loop
- [ ] Add `updateCTSToComputer()` call in main loop
- [ ] Optionally add AT command for flow control toggle

---

## AT Command Extension (Optional)

Add a command to enable/disable flow control:

```cpp
// AT&K0 - Disable flow control
// AT&K3 - Enable RTS/CTS flow control (default)

if (strstr(_commandBuffer, "&K0") != NULL) {
    _hardwareFlowControl = false;
}
if (strstr(_commandBuffer, "&K3") != NULL) {
    _hardwareFlowControl = true;
}
```

---

## Testing Plan

1. **Basic Function Test**
   - Connect to a telnet BBS
   - Type commands, verify responses
   - No freezing or data loss

2. **High-Throughput Test**
   - Download a file via XMODEM/ZMODEM
   - Verify file integrity
   - Watch for TX/RX lockups

3. **Flow Control Verification**
   - Use oscilloscope on CTS/RTS lines
   - Verify CTS de-asserts when buffer fills
   - Verify RTS is respected before sending

4. **Game Test** (Knights of the Sky)
   - The original problem case
   - Should not freeze anymore

---

*Analysis by Steph 🌟 — 2025-01-26*
*Based on Zimodem source code study*
