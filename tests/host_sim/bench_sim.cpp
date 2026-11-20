// Runs the three sketches together on a PC: the EQ board, the fake sound chip
// and the fake TV processor, on one simulated I2C bus, with the fake TV's
// remote output wired to the EQ board's D2. Then walks through the same
// checks as the hardware bench test and reports PASS/FAIL for each.
//
// What this proves: the sketches build, speak the same protocol, and the
// logic (rewrites, standby, remote hold/tap, button, beeps) behaves.
// What it does not: real bus timing, clock stretching or two masters
// starting at once. The hardware bench test covers those.
//
// Run with tests/host_sim/run.sh
#include "Arduino.h"
#include "Wire.h"
#include "EEPROM.h"

uint64_t g_us = 0;
Bus g_bus;

struct Pins {
  int v[70];
  void (*isr)() = nullptr;
  void (*wired)(int pin, int val) = nullptr;
  Pins() { for (auto &x : v) x = HIGH; }   // inputs idle high (pull-ups)
};

#define BOARD_PRELUDE(TAG)                                                     \
  Pins P;                                                                      \
  SerialPort Serial(TAG);                                                      \
  TwoWire Wire;                                                                \
  EEPROMClass EEPROM;                                                          \
  inline int digitalRead(uint8_t p) { return P.v[p]; }                         \
  inline void digitalWrite(uint8_t p, uint8_t v) {                             \
    if (p == SDA || p == SCL) return;      /* pull-up control only */          \
    P.v[p] = v;                                                                \
    if (P.wired) P.wired(p, v);                                                \
  }                                                                            \
  inline void pinMode(uint8_t, uint8_t) {}                                     \
  inline void attachInterrupt(int, void (*f)(), int) { P.isr = f; }

namespace eq  { BOARD_PRELUDE("[EQ  ]")
#include "eq_bench.ino"            // sony_tv_eq.ino with the bench remote code
}
namespace msp { BOARD_PRELUDE("[MSP ]")
#include "../../bench/fake_msp/fake_msp.ino"
}
namespace tv  { BOARD_PRELUDE("[TV  ]")
#include "../../bench/fake_tv/fake_tv.ino"
}

// ---------------------------------------------------------- other bus chips
struct Ds3231 : Device {                    // just the seconds register
  uint8_t ptr = 0;
  bool online() override { return true; }
  bool receive(const std::vector<uint8_t> &b) override { if (!b.empty()) ptr = b[0]; return true; }
  std::vector<uint8_t> request(uint8_t n) override {
    std::vector<uint8_t> out;
    for (uint8_t i = 0; i < n; i++) out.push_back(ptr++ == 0 ? (uint8_t)((g_us / 1000000) % 60) : 0);
    return out;
  }
} rtc;

struct Eeprom24c32 : Device {               // 4 KB, 32-byte pages, 5 ms write
  uint8_t mem[4096];
  uint16_t ptr = 0;
  uint64_t busyUntil = 0;
  Eeprom24c32() { memset(mem, 0xFF, sizeof mem); }
  bool online() override { return g_us >= busyUntil; }
  bool receive(const std::vector<uint8_t> &b) override {
    if (b.size() >= 2) ptr = ((b[0] << 8) | b[1]) & 0x0FFF;
    if (b.size() > 2) {
      for (size_t i = 2; i < b.size(); i++) {
        mem[ptr] = b[i];
        ptr = (ptr & 0x0FE0) | ((ptr + 1) & 0x1F);   // wraps within the page
      }
      busyUntil = g_us + 5000;
    }
    return true;
  }
  std::vector<uint8_t> request(uint8_t n) override {
    std::vector<uint8_t> out;
    for (uint8_t i = 0; i < n; i++) { out.push_back(mem[ptr]); ptr = (ptr + 1) & 0x0FFF; }
    return out;
  }
} ee24;

// ---------------------------------------------------------- harness
void step() { eq::loop(); msp::loop(); tv::loop(); g_us += 200; }
void run(double s) { uint64_t end = g_us + (uint64_t)(s * 1e6); while (g_us < end) step(); }
void type(SerialPort &sp, const char *s) { while (*s) sp.input.push_back(*s++); }
int count(const SerialPort &sp, const char *needle) {
  int n = 0;
  for (size_t p = sp.log.find(needle); p != std::string::npos; p = sp.log.find(needle, p + 1)) n++;
  return n;
}
void press(int pin) { eq::P.v[pin] = LOW; run(0.2); eq::P.v[pin] = HIGH; }

int written() { return count(eq::Serial, "equaliser written"); }

int failures = 0;
void check(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) failures++;
}

bool eqHeld() {
  static const uint16_t want[5] = { 0xF800, 0xDA00, 0x1800, 0x3000, 0x1600 };
  bool ok = msp::regs[0x20] == 0xFF00 && msp::regs[0x02] == 0 && msp::regs[0x03] == 0;
  for (int i = 0; i < 5; i++) ok = ok && msp::regs[0x21 + i] == want[i];
  return ok;
}

int main() {
  g_bus.devices[0x68] = &rtc;
  g_bus.devices[0x57] = &ee24;
  tv::P.wired = [](int pin, int val) {        // fake TV D7 -> 10 k -> EQ D2
    if (pin != 7) return;
    eq::P.v[2] = val;
    if (eq::P.isr) eq::P.isr();
  };

  msp::setup();
  tv::setup();
  eq::setup();

  printf("\n=== 1. power on: EQ board finds the chip, waits 10 s, writes\n");
  run(12);
  check(count(eq::Serial, "MSP answered at 0x40") == 1, "EQ board found the sound chip at 0x40");
  check(written() == 0, "nothing written during the 10 s settling time");
  run(6);
  check(written() == 1, "equaliser written once after the settling time");
  check(eqHeld(), "chip holds tone mode FFh, bass/treble 0, bands F8 DA 18 30 16");

  printf("\n=== 2. TV menu change over the bus\n");
  int w = written();
  type(tv::Serial, "m"); run(3);
  check(written() == w + 1, "EQ board put the equaliser back after a menu change");
  check(eqHeld(), "chip back on your bands");

  printf("\n=== 3. TV keeps fighting every 10 s for 25 s\n");
  w = written();
  type(tv::Serial, "f"); run(25); type(tv::Serial, "f"); run(3);
  check(written() == w + 3, "three more rewrites, one per fight");
  check(eqHeld(), "chip on your bands at the end");

  printf("\n=== 4. channel change inside the chip\n");
  w = written();
  type(msp::Serial, "c"); run(3);
  check(written() == w + 1, "rewrite after a channel change");

  printf("\n=== 5. standby and back\n");
  type(msp::Serial, "o"); run(3);
  check(count(eq::Serial, "MSP stopped answering") == 1, "EQ board noticed the TV went to standby");
  w = written();
  type(msp::Serial, "o"); run(17);
  check(written() == w + 1, "rewrite after coming out of standby (registers had reset)");
  check(eqHeld(), "chip on your bands after standby");

  printf("\n=== 6. listen-only: remote code is printed, nothing written\n");
  int writesBefore = (int)msp::nWrites;
  eq::P.v[5] = LOW;                                  // D5 jumper fitted
  type(tv::Serial, "t"); run(1);
  type(msp::Serial, "c"); run(5);                    // TV changes tone; must stay
  check(count(eq::Serial, "remote: 12-bit code 0xA5") >= 1, "listen-only printed the remote code 0xA5");
  check((int)msp::nWrites == writesBefore, "listen-only wrote nothing");
  w = written();
  eq::P.v[5] = HIGH; run(3);
  check(written() == w + 1, "rewrite once listen-only was switched off");

  printf("\n=== 7. remote hold switches OFF (two beeps)\n");
  int beeps = (int)msp::nBeeps;
  type(tv::Serial, "h"); run(5);
  check(count(eq::Serial, "equaliser OFF (remote)") == 1, "2 s hold switched the equaliser off");
  check((int)msp::nBeeps == beeps + 2, "two beeps");
  check(msp::regs[0x20] == 0x0000 && msp::regs[0x14] == 0x0000, "tone mode back to bass/treble, beeper silent");

  printf("\n=== 8. short tap and a different button do nothing\n");
  type(tv::Serial, "t"); run(3);
  type(tv::Serial, "x"); run(5);
  check(count(eq::Serial, "equaliser ON (") == 0 && count(eq::Serial, "equaliser OFF (") == 1,
        "tap and other button did not toggle");

  printf("\n=== 9. remote hold switches ON again (one beep)\n");
  beeps = (int)msp::nBeeps;
  type(tv::Serial, "h"); run(5);
  check(count(eq::Serial, "equaliser ON (remote)") == 1, "2 s hold switched the equaliser on");
  check((int)msp::nBeeps == beeps + 1, "one beep");
  check(eqHeld(), "chip on your bands");

  printf("\n=== 10. push-button on D4\n");
  press(4); run(3);
  check(count(eq::Serial, "equaliser OFF (button)") == 1, "button switched off");
  press(4); run(3);
  check(count(eq::Serial, "equaliser ON (button)") == 1, "button switched on");
  check(eq::EEPROM.m[0] == 0xE7 && eq::EEPROM.m[1] == 1, "choice saved in the EQ board's EEPROM (ON)");

  printf("\n=== 11. totals\n");
  type(msp::Serial, "s"); type(tv::Serial, "s"); run(1);
  check(msp::nWarnings == 0, "fake chip raised no warnings");
  check(msp::nBad == 0, "no malformed frames");
  check(tv::eeOk >= 5 && tv::eeBad == 0, "settings-memory stand-in: every write/read-back check passed");

  printf("\n%s: %d failure(s)\n", failures ? "FAILED" : "ALL PASSED", failures);
  return failures ? 1 : 0;
}
