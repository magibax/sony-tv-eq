// Minimal stand-in for the Arduino core, enough to run the three sketches on
// a PC. Each sketch is compiled inside its own namespace (see bench_sim.cpp),
// which supplies that board's pins, Serial and Wire. Time is shared.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <string>
#include <deque>
#include <functional>

class __FlashStringHelper;
#define F(x) (reinterpret_cast<const __FlashStringHelper *>(x))
#define HEX 16
#define DEC 10
#define LOW 0
#define HIGH 1
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define CHANGE 1
#define LED_BUILTIN 13
#define SDA 18
#define SCL 19
#define A0 14
#define WIRE_HAS_TIMEOUT 1

// One clock for every board. Reading it moves it on a little, so busy-wait
// loops in the sketches terminate.
extern uint64_t g_us;
inline uint32_t micros() { g_us += 2; return (uint32_t)g_us; }
inline uint32_t millis() { g_us += 1; return (uint32_t)(g_us / 1000); }
inline void delay(uint32_t ms) { g_us += (uint64_t)ms * 1000; }
inline void delayMicroseconds(uint32_t us) { g_us += us; }
inline void noInterrupts() {}
inline void interrupts() {}
inline int digitalPinToInterrupt(int p) { return p == 2 ? 0 : p == 3 ? 1 : -1; }
inline long random(long a, long b) { return a + rand() % (b - a); }
inline void randomSeed(unsigned long s) { srand((unsigned)s); }
inline int analogRead(int) { return 0; }

// Print with the overloads the sketches use.
struct SerialPort {
  std::string tag;
  std::string line;
  std::deque<char> input;
  std::string log;                       // everything printed, for checks
  explicit SerialPort(const char *t) : tag(t) {}
  void begin(long) {}
  int available() { return (int)input.size(); }
  int read() { if (input.empty()) return -1; char c = input.front(); input.pop_front(); return c; }
  void out(const std::string &s) {
    for (char c : s) {
      if (c == '\n') { printf("%8.3f %s %s\n", g_us / 1e6, tag.c_str(), line.c_str()); log += line + "\n"; line.clear(); }
      else line += c;
    }
  }
  void num(unsigned long v, int base) { char b[40]; snprintf(b, sizeof b, base == 16 ? "%lX" : "%lu", v); out(b); }
  void snum(long v, int base) { if (base == 16) num((unsigned long)v, 16); else { char b[40]; snprintf(b, sizeof b, "%ld", v); out(b); } }
  void print(const __FlashStringHelper *s) { out((const char *)s); }
  void print(const char *s) { out(s); }
  void print(char c) { out(std::string(1, c)); }
  void print(unsigned char v, int base = DEC) { num(v, base); }
  void print(int v, int base = DEC) { snum(v, base); }
  void print(unsigned int v, int base = DEC) { num(v, base); }
  void print(long v, int base = DEC) { snum(v, base); }
  void print(unsigned long v, int base = DEC) { num(v, base); }
  void print(double v, int digits = 2) { char b[40]; snprintf(b, sizeof b, "%.*f", digits, v); out(b); }
  template <class T> void println(T v) { print(v); out("\n"); }
  template <class T> void println(T v, int f) { print(v, f); out("\n"); }
  void println() { out("\n"); }
};
