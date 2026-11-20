// Transaction-level I2C bus. Every board's Wire object talks to one shared
// Bus. Timing, clock stretching and arbitration are NOT modelled: those are
// what the hardware bench test is for.
#pragma once
#include "Arduino.h"
#include <vector>
#include <map>

struct Device {                           // anything that answers on the bus
  virtual ~Device() {}
  virtual bool online() = 0;
  virtual bool receive(const std::vector<uint8_t> &bytes) = 0;   // false = NACK
  virtual std::vector<uint8_t> request(uint8_t n) = 0;
};

struct Bus {
  std::map<uint8_t, Device *> devices;
  Device *find(uint8_t a) {
    auto it = devices.find(a);
    return it != devices.end() && it->second->online() ? it->second : nullptr;
  }
};
extern Bus g_bus;

// AVR-style TwoWire, master and slave halves.
struct TwoWire : Device {
  // master
  uint8_t txAddr = 0;
  std::vector<uint8_t> tx;
  std::deque<uint8_t> rx;
  // slave
  uint8_t ownAddr = 0;
  bool slaveOn = false;
  bool inRequest = false;
  std::vector<uint8_t> slaveOut;
  void (*onRx)(int) = nullptr;
  void (*onReq)() = nullptr;

  void begin() {}
  void begin(uint8_t a) { ownAddr = a; slaveOn = true; g_bus.devices[a] = this; }
  void end() { slaveOn = false; }
  void setClock(uint32_t) {}
  void setWireTimeout(uint32_t, bool) {}
  void onReceive(void (*f)(int)) { onRx = f; }
  void onRequest(void (*f)()) { onReq = f; }

  void beginTransmission(uint8_t a) { txAddr = a; tx.clear(); }
  size_t write(uint8_t b) {
    if (inRequest) slaveOut.push_back(b); else tx.push_back(b);
    return 1;
  }
  size_t write(const uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) write(p[i]); return n; }
  uint8_t endTransmission(bool stop = true) {
    (void)stop;
    Device *d = g_bus.find(txAddr);
    if (!d) return 2;                     // address not acknowledged
    return d->receive(tx) ? 0 : 3;
  }
  uint8_t requestFrom(uint8_t a, uint8_t n) {
    Device *d = g_bus.find(a);
    if (!d) return 0;
    std::vector<uint8_t> got = d->request(n);
    while (got.size() < n) got.push_back(0xFF);   // AVR master pads with FFh
    for (uint8_t i = 0; i < n; i++) rx.push_back(got[i]);
    return n;
  }
  int available() { return (int)rx.size(); }
  int read() { if (rx.empty()) return -1; int v = rx.front(); rx.pop_front(); return v; }

  // Device side, when this board is a slave.
  bool online() override { return slaveOn; }
  bool receive(const std::vector<uint8_t> &bytes) override {
    rx.assign(bytes.begin(), bytes.end());
    if (onRx) onRx((int)bytes.size());
    rx.clear();
    return true;
  }
  std::vector<uint8_t> request(uint8_t) override {
    slaveOut.clear();
    inRequest = true;
    if (onReq) onReq();
    inRequest = false;
    return slaveOut;
  }
};
