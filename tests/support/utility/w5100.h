#pragma once
#include <cassert>
#include <cstring>
#include <deque>
#include <vector>
#include <cstdint>

#define MAX_SOCK_NUM 4
#define SPI_ETHERNET_SETTINGS 0
struct SnSR { enum { CLOSED=0, ESTABLISHED=0x17, CLOSE_WAIT=0x1c }; };
struct SnIR { enum { SEND_OK=0x10, TIMEOUT=8, RECV=4, DISCON=2, CON=1 }; };
enum SockCMD { Sock_SEND=0x20, Sock_RECV=0x40 };
struct FakeSPI {
  bool active=false;
  unsigned operations=0, maximum=0;
  void beginTransaction(int) { assert(!active); active=true; operations=0; }
  void endTransaction() { assert(active); active=false; if(operations>maximum) maximum=operations; }
};
extern FakeSPI SPI;
struct FakeSocket {
  uint8_t status=SnSR::ESTABLISHED, ir=0, cr=0;
  uint16_t free=1024, rd=0, wr=0, rxrd=0, rxwr=0;
  unsigned sends=0;
  bool sending=false;
  std::vector<uint8_t> staged, flight, delivered;
  std::deque<uint8_t> rx;
  void accept() { cr=0; }
  void finish(bool interrupt=true) {
    assert(sending);
    delivered.insert(delivered.end(),flight.begin(),flight.end());
    rd=wr; free=1024; sending=false;
    if(interrupt) ir |= SnIR::SEND_OK;
  }
  void input(uint8_t byte) { rx.push_back(byte); ++rxwr; ir |= SnIR::RECV; }
};
struct W5100Class {
  static const uint16_t SSIZE=1024;
  FakeSocket sockets[MAX_SOCK_NUM];
  FakeSocket &get(uint8_t s) { assert(s<MAX_SOCK_NUM); assert(SPI.active); ++SPI.operations; return sockets[s]; }
  uint8_t readSnSR(uint8_t s) { return get(s).status; }
  uint8_t readSnIR(uint8_t s) { return get(s).ir; }
  uint8_t readSnCR(uint8_t s) { return get(s).cr; }
  uint16_t readSnTX_RD(uint8_t s) { return get(s).rd; }
  uint16_t readSnTX_WR(uint8_t s) { return get(s).wr; }
  uint16_t readSnRX_RD(uint8_t s) { return get(s).rxrd; }
  uint16_t readSnRX_WR(uint8_t s) { return get(s).rxwr; }
  uint16_t getTXFreeSize(uint8_t s) { return get(s).free; }
  uint16_t getRXReceivedSize(uint8_t s) { return static_cast<uint16_t>(get(s).rx.size()); }
  void writeSnIR(uint8_t s,uint8_t bits) { get(s).ir &= ~bits; }
  void writeSnCR(uint8_t s,uint8_t command) {
    auto &v=get(s); assert(!v.cr); v.cr=command;
    if(command==Sock_SEND) {
      assert(!v.sending); assert(!v.staged.empty());
      v.flight.swap(v.staged); v.staged.clear(); v.sending=true; ++v.sends;
    } else assert(command==Sock_RECV);
  }
  void send_data_processing(uint8_t s,const uint8_t *bytes,uint16_t length) {
    auto &v=get(s); assert(length && length<=512 && length<=v.free);
    assert(!v.sending && v.staged.size()+length<=512);
    v.staged.insert(v.staged.end(),bytes,bytes+length); v.wr+=length; v.free-=length;
  }
  void recv_data_processing(uint8_t s,uint8_t *bytes,uint16_t length) {
    auto &v=get(s); assert(length<=v.rx.size());
    for(unsigned i=0;i<length;++i) { bytes[i]=v.rx.front(); v.rx.pop_front(); }
    v.rxrd+=length;
  }
};
extern W5100Class W5100;
