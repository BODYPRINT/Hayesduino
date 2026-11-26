#include "W5100Bridge.h"
#include <algorithm>
#include <iostream>
#include <string>

FakeSPI SPI;
W5100Class W5100;

static void fresh(W5100Bridge &bridge, uint8_t socket=0) {
  W5100=W5100Class(); SPI=FakeSPI(); bridge.begin(socket);
}

static void duplex(bool fixedDelay) {
  W5100Bridge bridge; fresh(bridge);
  auto &s=W5100.sockets[0];
  std::vector<uint8_t> outgoing, incoming, received;
  uint32_t sendStarted=0;
  unsigned lastSends=0;
  unsigned producer=0;
  // Two minutes at 1920 bytes/s in each direction. ACK stalls vary between
  // 1 and 200 ms, while the opposite direction must continue to drain.
  for(uint32_t ms=0;ms<120500;++ms) {
    s.accept();
    if(s.sending && ms-sendStarted >= (fixedDelay ? 200 : 1+(s.sends*17)%200)) {
      s.finish(s.sends%7!=0);
    }
    assert(bridge.poll(ms));
    uint8_t bytes[32];
    int count=bridge.receive(bytes,32,ms);
    received.insert(received.end(),bytes,bytes+count);
    if(ms<120000) {
      producer+=1920;
      while(producer>=1000) {
        producer-=1000;
        uint8_t tx=static_cast<uint8_t>(outgoing.size()*37+11);
        uint8_t rx=static_cast<uint8_t>(incoming.size()*19+7);
        assert(bridge.enqueue(tx)); outgoing.push_back(tx);
        s.input(rx); incoming.push_back(rx);
      }
    }
    // Timestamp each newly launched batch after poll, including back-to-back
    // completions. The fake hardware never finishes a batch by itself.
    if(s.sends!=lastSends) { sendStarted=ms; lastSends=s.sends; }
  }
  assert(bridge.queued()==0);
  assert(s.delivered==outgoing);
  assert(received==incoming);
  assert(bridge.sent()==230400 && bridge.received()==230400);
  assert(bridge.pointerCompletions()>0);
  assert(SPI.maximum<=10); // No wait loop, including failure snapshots.
  std::cout << "duplex (" << (fixedDelay ? "constant" : "variable") << " ACK delay): 230400 bytes each direction; queue high water " << bridge.highWater() << '\n';
}

static void pendingAndBackpressure() {
  W5100Bridge bridge; fresh(bridge);
  auto &s=W5100.sockets[0];
  s.free=0;
  for(unsigned i=0;i<W5100Bridge::QueueSize;++i) assert(bridge.enqueue(uint8_t(i)));
  assert(!bridge.enqueue(0));
  assert(bridge.poll(0) && bridge.poll(1000));
  assert(!bridge.failure() && bridge.queued()==1024);
  s.free=17;
  assert(bridge.poll(1001));
  assert(s.sends==1 && s.flight.size()==17 && bridge.queued()==1024);
  s.accept(); s.input(0x13); s.input(0x11); s.input(0xff); s.input(0);
  assert(bridge.poll(1002));
  uint8_t rx[4];
  assert(bridge.receive(rx,2,1002)==2 && rx[0]==0x13 && rx[1]==0x11);
  for(uint32_t ms=1003;ms<1100;++ms) {
    s.accept(); assert(bridge.poll(ms));
    assert(s.sends==1 && bridge.queued()==1024);
  }
  s.finish(); s.accept(); assert(bridge.poll(1100));
  assert(bridge.queued()==1007 && s.sends==2);
  std::cout << "backpressure: retained queue, bounded reads, receive during pending SEND\n";
}

static void errorsAndReset() {
  W5100Bridge bridge;
  fresh(bridge); bridge.enqueue(1); assert(bridge.poll(0));
  assert(bridge.poll(99)); assert(!bridge.poll(100));
  assert(std::string(bridge.failure())=="command-deadline");
  assert(bridge.snapshot().command==Sock_SEND && bridge.queued()==1);

  fresh(bridge); bridge.enqueue(1); assert(bridge.poll(0));
  W5100.sockets[0].accept(); assert(bridge.poll(1999)); assert(!bridge.poll(2000));
  assert(std::string(bridge.failure())=="send-deadline");

  fresh(bridge); W5100.sockets[0].free=0; bridge.enqueue(1);
  assert(bridge.poll(0xfffffff0)); assert(bridge.poll(uint32_t(0xfffffff0+1999)));
  assert(!bridge.poll(uint32_t(0xfffffff0+2000)));
  assert(std::string(bridge.failure())=="tx-space-deadline");

  fresh(bridge); W5100.sockets[0].ir=SnIR::TIMEOUT|SnIR::RECV;
  assert(!bridge.poll(0)); assert(std::string(bridge.failure())=="w5100-timeout");
  assert(bridge.snapshot().interrupts==(SnIR::TIMEOUT|SnIR::RECV));
  fresh(bridge); W5100.sockets[0].status=SnSR::CLOSED;
  assert(!bridge.poll(0)); assert(std::string(bridge.failure())=="socket-closed");
  fresh(bridge); bridge.noteSerialAvailable(254); assert(!bridge.failure());
  bridge.noteSerialAvailable(255); assert(std::string(bridge.failure())=="uart-rx-saturated");

  // A redial, even reusing the same socket number, cannot inherit queued bytes
  // or a pending SEND from the previous call.
  fresh(bridge); bridge.enqueue(42); bridge.poll(0); bridge.reset();
  assert(bridge.socket()==MAX_SOCK_NUM && bridge.queued()==0 && !bridge.failure());
  fresh(bridge,1); assert(bridge.poll(1)); assert(W5100.sockets[1].sends==0);
  assert(bridge.enqueue(17)); assert(bridge.poll(2));
  assert(W5100.sockets[1].flight==std::vector<uint8_t>{17});
  std::cout << "faults: command/send/space deadlines, millis wrap, timeout, close, UART saturation, redial\n";
}

static void wrapAndInterrupts() {
  W5100Bridge bridge; fresh(bridge);
  auto &s=W5100.sockets[0]; s.rd=s.wr=0xfff0;
  s.ir=SnIR::SEND_OK|SnIR::RECV|SnIR::CON;
  for(unsigned i=0;i<64;++i) assert(bridge.enqueue(uint8_t(i)));
  assert(bridge.poll(0)); assert(!(s.ir&SnIR::SEND_OK));
  assert((s.ir&(SnIR::RECV|SnIR::CON))==(SnIR::RECV|SnIR::CON));
  s.accept(); assert(bridge.poll(1)); assert(bridge.queued()==64);
  s.finish(false); assert(s.rd==0x30); assert(bridge.poll(2));
  assert(bridge.queued()==0 && bridge.sent()==64 && bridge.pointerCompletions()==1);
  s.status=SnSR::CLOSE_WAIT; s.input(0xaa); assert(bridge.poll(3));
  uint8_t rx; assert(bridge.receive(&rx,1,3)==1 && rx==0xaa);
  std::cout << "pointers: 16-bit wrap, missing SEND_OK, stale flags, CLOSE_WAIT tail\n";
}

int main() {
  duplex(false); duplex(true); pendingAndBackpressure(); errorsAndReset(); wrapAndInterrupts();
#ifdef HAYESDUINO_BRIDGE_DIAGNOSTICS
  W5100Bridge bridge; fresh(bridge);
  bridge.enqueue(0xab); assert(bridge.poll(0));
  auto &s=W5100.sockets[0]; s.accept();
  // Model hardware pointers ending somewhere other than the submitted end,
  // with no SEND_OK. The diagnostic must retain the two distinct values.
  ++s.wr; s.finish(false);
  assert(bridge.poll(100) && bridge.diagnosticPending());
  assert(bridge.snapshot().flightEnd==1 && bridge.snapshot().txWrite==2);
  assert(bridge.snapshot().txRead==2 && bridge.snapshot().time==100);
  assert(bridge.snapshot().flightLength==1 && bridge.snapshot().queued==1);
  bridge.diagnosticTaken(); assert(bridge.poll(101) && !bridge.diagnosticPending());
  std::cout << "diagnostics: latched pending SEND target versus hardware pointers\n";
#ifdef HAYESDUINO_BRIDGE_EMPTY_COMPLETION
  assert(bridge.sent()==1 && bridge.queued()==0 && bridge.adjustedCompletions()==1);
  assert(bridge.diagnosticIsRecovery());
  assert(bridge.enqueue(0xcd) && bridge.poll(102));
  assert(s.sends==2); s.accept(); s.finish(); assert(bridge.poll(103));
  assert(s.delivered==std::vector<uint8_t>({0xab,0xcd}));

  fresh(bridge); bridge.enqueue(0xab); assert(bridge.poll(0));
  auto &inconsistent=W5100.sockets[0]; inconsistent.accept();
  inconsistent.rd=inconsistent.wr;
  // Equal pointers alone cannot release the queue while free size still says
  // data is pending.
  assert(bridge.poll(1) && bridge.queued()==1 && bridge.sent()==0);
  inconsistent.free=1024; inconsistent.cr=Sock_SEND;
  assert(!bridge.poll(2) && bridge.queued()==1);
  fresh(bridge); bridge.enqueue(0xab); assert(bridge.poll(0));
  auto &notAccepted=W5100.sockets[0]; notAccepted.rd=notAccepted.wr; notAccepted.free=1024;
  assert(bridge.poll(1) && bridge.queued()==1 && bridge.sent()==0);
  notAccepted.accept(); assert(bridge.poll(2) && bridge.sent()==1);
  std::cout << "recovery: advanced empty pointers, exact bytes/no resend, contradictory free space rejected\n";
#endif
#endif
  std::cout << "All Hayesduino bridge tests passed.\n";
}
