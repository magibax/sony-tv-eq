#pragma once
#include <stdint.h>
struct EEPROMClass {
  uint8_t m[1024];
  EEPROMClass() { for (auto &x : m) x = 0xFF; }
  uint8_t read(int a) { return m[a]; }
  void update(int a, uint8_t v) { m[a] = v; }
};
