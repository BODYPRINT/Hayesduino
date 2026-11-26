#ifndef LOTUS_W5100_BRIDGE_H
#define LOTUS_W5100_BRIDGE_H
#define HAYESDUINO_BRIDGE_DIAGNOSTICS 1
#define HAYESDUINO_BRIDGE_EMPTY_COMPLETION 1

#include <Arduino.h>
#include "utility/w5100.h"

// Owns the active data socket's TX buffer and command register. Do not mix
// EthernetClient::write/read with this pump while a call is active.
class W5100Bridge {
public:
  static const uint16_t QueueSize = 1024;
  // At 19200 baud a 200 ms TCP ACK delay accumulates about 384 bytes.
  // Allow that backlog to leave in one SEND without waiting to fill a batch.
  static const uint16_t BatchSize = 512;
  struct Snapshot {
    uint8_t status, interrupts, command;
    uint16_t free, txRead, txWrite, rxSize, rxRead, rxWrite;
    uint16_t flightLength, flightEnd, queued;
    uint32_t time;
  };

  W5100Bridge();
  void reset();
  void begin(uint8_t socket);
  bool poll(uint32_t now);
  int receive(uint8_t *data, uint16_t capacity, uint32_t now);
  bool enqueue(uint8_t data);
  uint16_t availableForWrite() const { return QueueSize - _count; }
  void noteSerialAvailable(uint16_t count);
  void fail(const char *reason);
  const char *failure() const { return _failure; }
  uint8_t socket() const { return _socket; }
  uint16_t queued() const { return _count; }
  uint16_t highWater() const { return _highWater; }
  uint16_t serialHighWater() const { return _serialHighWater; }
  uint32_t sent() const { return _sent; }
  uint32_t received() const { return _received; }
  uint32_t pointerCompletions() const { return _pointerCompletions; }
  uint32_t adjustedCompletions() const { return _adjustedCompletions; }
  uint16_t flightLength() const { return _flightLength; }
  uint16_t flightEnd() const { return _flightEnd; }
  uint8_t pendingCommand() const { return _command; }
  uint32_t sendAge() const { return uint32_t(_now - _sendStarted); }
  uint32_t now() const { return _now; }
  bool diagnosticPending() const { return _diagnosticPending; }
  bool diagnosticIsRecovery() const { return _diagnosticRecovery; }
  void diagnosticTaken() { _diagnosticPending = false; }
  const Snapshot &snapshot() const { return _snapshot; }
  void capture();

private:
  uint8_t _data[QueueSize];
  uint8_t _socket, _command;
  uint16_t _head, _count, _flightLength, _flightEnd;
  uint16_t _highWater, _serialHighWater;
  uint32_t _commandStarted, _sendStarted, _spaceStarted;
  uint32_t _sent, _received, _pointerCompletions;
  uint32_t _adjustedCompletions;
  uint32_t _now;
  bool _reportedStall, _diagnosticPending, _diagnosticRecovery;
  bool _waitingForSpace;
  const char *_failure;
  Snapshot _snapshot;
};

#endif
