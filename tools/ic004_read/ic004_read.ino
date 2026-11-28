/*
  ic004_read: READ-ONLY backup of the TV's settings memory (IC004, M24C08, 1 KB)

  Runs on the 5 V Nano. The Nano talks to the TV's 3.3 V bus only through the
  BSS138 level converter, never directly:

      Nano 5V  -> converter HV        clip pin 8 (IC004 VCC) -> converter LV
      Nano GND -> converter HV GND    clip pin 4 (IC004 GND) -> converter LV GND
      Nano A4  -> converter HV1       clip pin 5 (SDA)       -> converter LV1
      Nano A5  -> converter HV2       clip pin 6 (SCL)       -> converter LV2
      Nothing on clip pins 1, 2, 3, 7 (pin 7 high keeps the chip write-protected)

  Why it cannot change the chip:
    * An M24C08 only writes after it has received an address byte, at least
      one data byte, and then a STOP. This sketch sends the address byte
      alone, followed by a repeated START to read. There is no Wire.write()
      of data anywhere in this file.
    * IC004's write-control pin (7) measured high, which blocks writes in
      the chip itself, and this sketch leaves it alone.

  Sharing the bus with the TV's processor: before every transfer it waits
  until both lines have been quiet for 20 ms, runs at 50 kHz, and reads each
  16-byte piece twice. The two copies must match or the piece is read again.

  Serial 115200. Nothing touches the bus until you send a command:
    p   probe: ask whether the memory answers (address only, no data)
    r   read the whole memory once and print it as hex, with a CRC32
  Do "r" twice. tools/ic004_dump.py turns the log into .bin files and checks
  the reads match.

  Bench rehearsal: build with -DBENCH_24C32=1 to read the first 1 KB of the
  DS3231 module's 24C32 (address 0x57, 2-byte addresses) instead.
*/
#include <Wire.h>

#ifndef BENCH_24C32
#define BENCH_24C32 0
#endif

const uint32_t I2C_CLOCK_HZ    = 50000;
const uint32_t BUS_IDLE_US     = 20000;   // quiet time before we talk
const uint32_t BUS_WAIT_MAX_MS = 500;     // give up waiting for quiet after this
const uint16_t MEM_SIZE        = 1024;
const uint8_t  CHUNK           = 16;
const uint8_t  MAX_TRIES       = 20;

#if BENCH_24C32
const char TARGET_NAME[] = "BENCH 24C32 at 0x57 (first 1 KB)";
#else
const char TARGET_NAME[] = "TV IC004 M24C08 at 0x50-0x53";
#endif

static inline bool busLinesHigh() {
  return (PINC & 0x30) == 0x30;            // PC4 = SDA (A4), PC5 = SCL (A5)
}

bool waitBusIdle() {
  uint32_t t0 = millis();
  uint32_t quietFrom = micros();
  while (millis() - t0 < BUS_WAIT_MAX_MS) {
    if (!busLinesHigh()) quietFrom = micros();
    else if (micros() - quietFrom >= BUS_IDLE_US) return true;
  }
  return false;
}

// 7-bit device address that holds byte `addr`.
uint8_t devFor(uint16_t addr) {
#if BENCH_24C32
  (void)addr;
  return 0x57;
#else
  return 0x50 | ((addr >> 8) & 0x03);      // M24C08: A9..A8 in the device address, E2 = 0
#endif
}

// One read: address byte(s) only, repeated START, then read n bytes.
bool readOnce(uint16_t addr, uint8_t *buf, uint8_t n) {
  if (!waitBusIdle()) return false;
  uint8_t dev = devFor(addr);
  Wire.beginTransmission(dev);
#if BENCH_24C32
  Wire.write((uint8_t)(addr >> 8));        // 24C32 takes a 2-byte address
#endif
  Wire.write((uint8_t)(addr & 0xFF));
  if (Wire.endTransmission(false) != 0) return false;   // false = no STOP
  uint8_t got = Wire.requestFrom(dev, n, (uint8_t)true);
  if (got != n) {
    while (Wire.available()) Wire.read();
    return false;
  }
  for (uint8_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}

uint32_t crcUpdate(uint32_t crc, uint8_t b) {
  crc ^= b;
  for (uint8_t k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320UL & (0 - (crc & 1)));
  return crc;
}

void printHex2(uint8_t v) {
  if (v < 0x10) Serial.print('0');
  Serial.print(v, HEX);
}

void probe() {
#if BENCH_24C32
  const uint8_t first = 0x57, last = 0x57;
#else
  const uint8_t first = 0x50, last = 0x53;
#endif
  Serial.print(F("probe "));
  Serial.println(TARGET_NAME);
  for (uint8_t dev = first; dev <= last; dev++) {
    uint8_t err = 0xFF;
    for (uint8_t t = 0; t < 5 && err != 0; t++) {
      if (!waitBusIdle()) { err = 0xFE; continue; }
      Wire.beginTransmission(dev);          // address only: START, addr+W, STOP
      err = Wire.endTransmission();
    }
    Serial.print(F("  0x"));
    printHex2(dev);
    if (err == 0)         Serial.println(F(" answered"));
    else if (err == 0xFE) Serial.println(F(" bus never quiet (lines held low?)"));
    else { Serial.print(F(" no answer, error ")); Serial.println(err); }
  }
  Serial.println(F("probe done"));
}

void readAll() {
  static uint8_t a[CHUNK], b[CHUNK];
  uint32_t crc = 0xFFFFFFFFUL;
  uint16_t retries = 0;
  uint32_t t0 = millis();
  Serial.print(F("begin read "));
  Serial.println(TARGET_NAME);
  for (uint16_t addr = 0; addr < MEM_SIZE; addr += CHUNK) {
    bool ok = false;
    for (uint8_t t = 0; t < MAX_TRIES && !ok; t++) {
      if (t) { retries++; delay(20); }
      ok = readOnce(addr, a, CHUNK) && readOnce(addr, b, CHUNK) &&
           memcmp(a, b, CHUNK) == 0;
    }
    if (!ok) {
      Serial.print(F("FAILED at 0x"));
      Serial.print(addr, HEX);
      Serial.println(F(" (no answer or copies differ). Read stopped, nothing was changed."));
      return;
    }
    Serial.print('@');
    if (addr < 0x100) Serial.print('0');
    if (addr < 0x10)  Serial.print('0');
    Serial.print(addr, HEX);
    for (uint8_t i = 0; i < CHUNK; i++) {
      Serial.print(' ');
      printHex2(a[i]);
      crc = crcUpdate(crc, a[i]);
    }
    Serial.println();
  }
  crc ^= 0xFFFFFFFFUL;
  Serial.print(F("crc32 "));
  for (int8_t s = 24; s >= 0; s -= 8) printHex2((uint8_t)(crc >> s));
  Serial.print(F(" bytes "));
  Serial.print(MEM_SIZE);
  Serial.print(F(" retries "));
  Serial.print(retries);
  Serial.print(F(" ms "));
  Serial.println(millis() - t0);
  Serial.println(F("end read"));
}

void setup() {
  Serial.begin(115200);
  Wire.begin();
  // No internal pull-ups: the converter's own 10k resistors do that job.
  digitalWrite(SDA, LOW);
  digitalWrite(SCL, LOW);
  Wire.setClock(I2C_CLOCK_HZ);
#if defined(WIRE_HAS_TIMEOUT)
  Wire.setWireTimeout(25000, true);
#endif
  Serial.println(F("ic004_read: READ-ONLY settings-memory backup"));
  Serial.print(F("target: "));
  Serial.println(TARGET_NAME);
  Serial.print(F("bus lines now: "));
  Serial.println(busLinesHigh() ? F("both high (good)") : F("LOW - check wiring and power"));
  Serial.println(F("send p to probe, r to read"));
}

void loop() {
  if (!Serial.available()) return;
  char c = Serial.read();
  if (c == 'p') probe();
  else if (c == 'r') readAll();
}
