#include "W5100Bridge.h"

W5100Bridge::W5100Bridge() { reset(); }

void W5100Bridge::reset() {
  _socket = MAX_SOCK_NUM;
  _command = 0;
  _head = _count = _flightLength = _flightEnd = 0;
  _highWater = _serialHighWater = 0;
  _commandStarted = _sendStarted = _spaceStarted = 0;
  _sent = _received = _pointerCompletions = 0;
  _adjustedCompletions = 0;
  _now = 0;
  _reportedStall = _diagnosticPending = false;
  _diagnosticRecovery = false;
  _waitingForSpace = false;
  _failure = NULL;
  _snapshot = Snapshot();
}

void W5100Bridge::begin(uint8_t socket) {
  reset();
  _socket = socket;
}

bool W5100Bridge::enqueue(uint8_t data) {
  if (_failure || _socket >= MAX_SOCK_NUM || _count == QueueSize)
    return false;
  _data[(_head + _count) % QueueSize] = data;
  ++_count;
  if (_count > _highWater) _highWater = _count;
  return true;
}

void W5100Bridge::noteSerialAvailable(uint16_t count) {
  if (count > _serialHighWater) _serialHighWater = count;
  // With flow control disabled, a full AVR ring gives no guarantee that the
  // following byte was retained. End the call explicitly rather than corrupt it.
  if (count >= SERIAL_RX_BUFFER_SIZE - 1) fail("uart-rx-saturated");
}

void W5100Bridge::capture() {
  if (_socket >= MAX_SOCK_NUM) return;
  _snapshot.flightLength = _flightLength;
  _snapshot.flightEnd = _flightEnd;
  _snapshot.queued = _count;
  _snapshot.time = _now;
  SPI.beginTransaction(SPI_ETHERNET_SETTINGS);
  _snapshot.status = W5100.readSnSR(_socket);
  _snapshot.interrupts = W5100.readSnIR(_socket);
  _snapshot.command = W5100.readSnCR(_socket);
  _snapshot.free = W5100.getTXFreeSize(_socket);
  _snapshot.txRead = W5100.readSnTX_RD(_socket);
  _snapshot.txWrite = W5100.readSnTX_WR(_socket);
  _snapshot.rxSize = W5100.getRXReceivedSize(_socket);
  _snapshot.rxRead = W5100.readSnRX_RD(_socket);
  _snapshot.rxWrite = W5100.readSnRX_WR(_socket);
  SPI.endTransaction();
}

void W5100Bridge::fail(const char *reason) {
  if (_failure) return;
  _failure = reason;
  capture();
}

bool W5100Bridge::poll(uint32_t now) {
  _now = now;
  if (_failure) return false;
  if (_socket >= MAX_SOCK_NUM) return true;

  SPI.beginTransaction(SPI_ETHERNET_SETTINGS);
  const uint8_t status = W5100.readSnSR(_socket);
  const uint8_t interrupts = W5100.readSnIR(_socket);
  const uint8_t command = W5100.readSnCR(_socket);
  SPI.endTransaction();
  if (interrupts & SnIR::TIMEOUT) { fail("w5100-timeout"); return false; }
  if (status != SnSR::ESTABLISHED && status != SnSR::CLOSE_WAIT) {
    fail("socket-closed"); return false;
  }

  if (_command) {
    if (!command) _command = 0;
    else {
      if (uint32_t(now - _commandStarted) >= 100) {
        fail("command-deadline"); return false;
      }
      return true;
    }
  } else if (command) {
    fail("unexpected-command"); return false;
  }

  if (_flightLength) {
    bool complete = (interrupts & SnIR::SEND_OK) != 0;
    if (!complete) {
      // The physical v3 test showed both hardware pointers one byte beyond
      // the saved end, with TX empty and SEND_OK absent. After SEND acceptance,
      // confirm against the current hardware pointers, not the saved target.
      // We own this socket's only outstanding SEND and never stage another
      // batch until it completes. Require stable equal pointers AND full free
      // space. Never resend the batch: it may already have reached the peer.
      SPI.beginTransaction(SPI_ETHERNET_SETTINGS);
      const uint16_t readFirst = W5100.readSnTX_RD(_socket);
      const uint16_t writeFirst = W5100.readSnTX_WR(_socket);
      const uint16_t free = W5100.getTXFreeSize(_socket);
      const uint16_t readSecond = W5100.readSnTX_RD(_socket);
      const uint16_t writeSecond = W5100.readSnTX_WR(_socket);
      SPI.endTransaction();
      complete = readFirst == readSecond && writeFirst == writeSecond &&
                 readFirst == writeFirst && free == W5100.SSIZE;
      if (complete) {
        ++_pointerCompletions;
        if (writeFirst != _flightEnd) {
          ++_adjustedCompletions;
          capture();
          _diagnosticPending = _diagnosticRecovery = true;
        }
      }
    }
    if (complete) {
      SPI.beginTransaction(SPI_ETHERNET_SETTINGS);
      W5100.writeSnIR(_socket, SnIR::SEND_OK);
      SPI.endTransaction();
      _head = (_head + _flightLength) % QueueSize;
      _count -= _flightLength;
      _sent += _flightLength;
      _flightLength = 0;
    } else {
      if (!_reportedStall && uint32_t(now - _sendStarted) >= 100) {
        capture();
        _reportedStall = _diagnosticPending = true;
        _diagnosticRecovery = false;
      }
      if (uint32_t(now - _sendStarted) >= 2000) {
        fail("send-deadline"); return false;
      }
      return true;
    }
  }

  if (!_count) { _waitingForSpace = false; return true; }
  SPI.beginTransaction(SPI_ETHERNET_SETTINGS);
  const uint16_t free = W5100.getTXFreeSize(_socket);
  SPI.endTransaction();
  if (!free) {
    if (!_waitingForSpace) { _spaceStarted = now; _waitingForSpace = true; }
    if (uint32_t(now - _spaceStarted) >= 2000) {
      fail("tx-space-deadline"); return false;
    }
    return true;
  }
  _waitingForSpace = false;
  uint16_t length = _count;
  if (length > BatchSize) length = BatchSize;
  if (length > free) length = free;
  uint16_t first = length;
  if (first > QueueSize - _head) first = QueueSize - _head;

  SPI.beginTransaction(SPI_ETHERNET_SETTINGS);
  // Only clear a stale completion bit, leaving RX and disconnect events intact.
  W5100.writeSnIR(_socket, SnIR::SEND_OK);
  W5100.send_data_processing(_socket, _data + _head, first);
  if (length > first)
    W5100.send_data_processing(_socket, _data, length - first);
  _flightEnd = W5100.readSnTX_WR(_socket);
  W5100.writeSnCR(_socket, Sock_SEND);
  SPI.endTransaction();
  _flightLength = length;
  _reportedStall = false;
  _command = Sock_SEND;
  _commandStarted = _sendStarted = now;
  return true;
}

int W5100Bridge::receive(uint8_t *data, uint16_t capacity, uint32_t now) {
  if (_failure || _socket >= MAX_SOCK_NUM || _command || !capacity) return 0;
  SPI.beginTransaction(SPI_ETHERNET_SETTINGS);
  if (W5100.readSnCR(_socket)) { SPI.endTransaction(); return 0; }
  uint16_t length = W5100.getRXReceivedSize(_socket);
  if (length > capacity) length = capacity;
  if (length > BatchSize) length = BatchSize;
  if (length) {
    W5100.recv_data_processing(_socket, data, length);
    W5100.writeSnCR(_socket, Sock_RECV);
    _command = Sock_RECV;
    _commandStarted = now;
    _received += length;
  }
  SPI.endTransaction();
  return length;
}
