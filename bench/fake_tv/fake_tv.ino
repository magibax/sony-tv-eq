/*
  fake_tv — bench stand-in for the TV's own processor.

  Runs on the Arduino Mega 2560 (or any other spare 5 V Arduino). It shares
  the I2C bus with the EQ board and the fake sound chip, and does what the
  TV's processor would do:

    * keeps the bus busy with harmless reads of the DS3231 clock (0x68),
      the way the TV's processor polls its tuner and other chips
    * writes and checks a test pattern in the 24C32 memory on the DS3231
      module (0x57) every 10 s. This stands in for the TV's settings memory
      (IC004): if the EQ board ever corrupted a transfer, it would show here
    * on command, puts the sound chip's tone settings back, the way the TV
      does after a channel change or a menu change
    * sends Sony remote (SIRCS) frames to the EQ board's D2, so the
      hold-to-toggle can be tested without an IR receiver

  Wiring (see docs/WALKTHROUGH.md, "Bench test"):
    Mega 20 = SDA, 21 = SCL (Uno-style boards: A4, A5), GND shared.
    Mega D7 -> 10 k resistor -> EQ board D2  (remote line).

  Serial monitor at 115200 baud. Type a letter and press Enter:
    0 1 2 3  bus traffic: off / light (every 200 ms) / heavy (every 15 ms,
             never 20 ms quiet) / near-miss (gaps of 18-24 ms, to provoke
             the EQ board and this board starting at the same moment)
    m        menu change: write bass +3 dB, treble +1 dB, tone mode
             bass/treble to the sound chip
    f        fight: repeat the menu change every 10 s (on/off)
    h        hold the test remote button for 2 s   (should toggle)
    t        tap it briefly, 3 frames              (should NOT toggle)
    x        hold a different button for 2 s      (should NOT toggle)
    e        EEPROM check now
    s        statistics
    ?        help
*/

#include <Wire.h>

// ------------------------------------------------------------------ settings
const uint8_t  MSP_ADDR = 0x40;     // fake sound chip
const uint8_t  RTC_ADDR = 0x68;     // DS3231 clock
const uint8_t  EE_ADDR  = 0x57;     // 24C32 memory on the ZS-042 DS3231 module

const uint8_t  PIN_SIRCS  = 7;      // -> 10 k -> EQ board D2
const uint32_t TEST_CODE  = 0xA5;   // what the EQ board should be set to
const uint8_t  TEST_BITS  = 12;
const uint32_t OTHER_CODE = 0x92;   // a different button (volume up, address 1)

const uint32_t EE_CHECK_MS = 10000;
const uint32_t FIGHT_MS    = 10000;
const uint32_t STATS_MS    = 15000;
const uint32_t I2C_CLOCK_HZ = 100000;

// ------------------------------------------------------------------ state
uint8_t  traffic = 1;               // 0 off, 1 light, 2 heavy, 3 near-miss
bool     fight = false;
uint32_t nextTraffic = 0, nextEe = 0, nextFight = 0, nextStats = 0;
uint32_t okCount = 0, failCount = 0;
uint32_t eeOk = 0, eeBad = 0, eeSkipped = 0, eeRetries = 0;
uint8_t  eePattern = 0;

// Remote: frames are sent from loop() one at a time, so the bus traffic
// carries on between them, as it would in the TV.
uint32_t irCode = 0;
uint8_t  irBits = 0;
uint32_t irUntil = 0, irNextFrame = 0;
int      irFramesLeft = 0;             // used for a tap; -1 = timed hold
bool     irActive = false;

// ------------------------------------------------------------------ I2C
bool count(bool ok) { if (ok) okCount++; else failCount++; return ok; }

bool readRtcSeconds() {
  Wire.beginTransmission(RTC_ADDR);
  Wire.write((uint8_t)0x00);
  if (Wire.endTransmission(false) != 0) return count(false);
  if (Wire.requestFrom(RTC_ADDR, (uint8_t)1) != 1) return count(false);
  Wire.read();
  return count(true);
}

bool mspWrite(uint16_t reg, uint8_t hi, uint8_t lo) {
  Wire.beginTransmission(MSP_ADDR);
  Wire.write((uint8_t)0x12);
  Wire.write((uint8_t)(reg >> 8));
  Wire.write((uint8_t)(reg & 0xFF));
  Wire.write(hi);
  Wire.write(lo);
  return count(Wire.endTransmission(true) == 0);
}

void menuChange() {
  // Same order a TV would use: tone values, then the mode.
  bool ok = mspWrite(0x0002, 0x18, 0x00)      // bass +3 dB
         && mspWrite(0x0003, 0x08, 0x00)      // treble +1 dB
         && mspWrite(0x0020, 0x00, 0x00);     // tone mode bass/treble
  Serial.println(ok ? F("menu change written to the sound chip")
                    : F("menu change FAILED (bus busy or chip not answering)"));
}

// Wait for the 24C32 to finish its internal write (it ignores its address
// until then), up to 20 ms.
bool eeWaitReady() {
  uint32_t t0 = millis();
  while (millis() - t0 < 20) {
    Wire.beginTransmission(EE_ADDR);
    if (Wire.endTransmission(true) == 0) return true;
  }
  return false;
}

void eeCheck() {
  Wire.beginTransmission(EE_ADDR);
  if (Wire.endTransmission(true) != 0) {
    eeSkipped++;
    if (eeSkipped == 1) Serial.println(F("no memory chip at 0x57: EEPROM check skipped"));
    return;
  }
  eePattern++;
  uint8_t data[8];
  for (uint8_t i = 0; i < 8; i++) data[i] = eePattern + i * 37;

  // Page write at memory address 0x0F00 (well away from anything useful).
  // A transfer that loses a clash with the EQ board fails cleanly and is
  // simply retried, as the TV's processor would. Only data that reads back
  // wrong after a successful write counts as a failure: that would mean a
  // transfer was corrupted.
  bool written = false;
  for (uint8_t tries = 0; tries < 5 && !written; tries++) {
    Wire.beginTransmission(EE_ADDR);
    Wire.write((uint8_t)0x0F);
    Wire.write((uint8_t)0x00);
    for (uint8_t i = 0; i < 8; i++) Wire.write(data[i]);
    written = Wire.endTransmission(true) == 0;
    if (!written) { eeRetries++; delay(2); }
  }
  if (!written || !eeWaitReady()) {
    Serial.println(F("EEPROM check: bus too busy to write, skipped"));
    return;
  }

  uint8_t got[8];
  bool readOk = false;
  for (uint8_t tries = 0; tries < 5 && !readOk; tries++) {
    Wire.beginTransmission(EE_ADDR);
    Wire.write((uint8_t)0x0F);
    Wire.write((uint8_t)0x00);
    readOk = Wire.endTransmission(false) == 0 && Wire.requestFrom(EE_ADDR, (uint8_t)8) == 8;
    for (uint8_t i = 0; i < 8; i++) got[i] = readOk ? Wire.read() : 0;
    if (!readOk) { eeRetries++; delay(2); }
  }
  if (!readOk) {
    Serial.println(F("EEPROM check: bus too busy to read back, skipped"));
    return;
  }

  bool same = true;
  for (uint8_t i = 0; i < 8; i++) if (got[i] != data[i]) same = false;
  if (same) {
    eeOk++;
    Serial.print(F("EEPROM check ok (#")); Serial.print(eeOk); Serial.println(')');
  } else {
    eeBad++;
    Serial.println(F("EEPROM check FAILED: data read back wrong (corrupted transfer)"));
  }
}

// ------------------------------------------------------------------ remote
// The TV's IR receiver output idles high and goes low for each burst.
void sircsFrame(uint32_t code, uint8_t bits) {
  digitalWrite(PIN_SIRCS, LOW);  delayMicroseconds(2400);       // start
  for (uint8_t i = 0; i < bits; i++) {
    digitalWrite(PIN_SIRCS, HIGH); delayMicroseconds(600);      // gap
    digitalWrite(PIN_SIRCS, LOW);
    delayMicroseconds((code >> i) & 1 ? 1200 : 600);            // bit
  }
  digitalWrite(PIN_SIRCS, HIGH);
}

void startRemote(uint32_t code, uint8_t bits, uint32_t holdMs, int frames) {
  irCode = code; irBits = bits;
  irUntil = millis() + holdMs;
  irFramesLeft = frames;
  irNextFrame = millis();
  irActive = true;
}

void pollRemote() {
  if (!irActive || (int32_t)(millis() - irNextFrame) < 0) return;
  bool more = irFramesLeft > 0 || (irFramesLeft < 0 && (int32_t)(millis() - irUntil) < 0);
  if (!more) { irActive = false; Serial.println(F("remote: released")); return; }
  irNextFrame += 45;                     // Sony repeats every 45 ms
  sircsFrame(irCode, irBits);
  if (irFramesLeft > 0) irFramesLeft--;
}

// ------------------------------------------------------------------ main
void help() {
  Serial.println(F("traffic 0/1/2/3, m menu, f fight, h hold, t tap, x other key, e eeprom, s stats"));
}

void stats() {
  Serial.print(F("bus: ")); Serial.print(okCount); Serial.print(F(" ok, "));
  Serial.print(failCount); Serial.print(F(" failed | EEPROM: "));
  Serial.print(eeOk); Serial.print(F(" ok, ")); Serial.print(eeBad);
  Serial.print(F(" FAILED, ")); Serial.print(eeRetries);
  Serial.print(F(" retries | traffic ")); Serial.print(traffic);
  Serial.print(F(", fight ")); Serial.println(fight ? F("on") : F("off"));
}

void setup() {
  pinMode(PIN_SIRCS, OUTPUT);
  digitalWrite(PIN_SIRCS, HIGH);
  Serial.begin(115200);
  Wire.begin();
  digitalWrite(SDA, LOW);                // no internal pull-ups: use the bench's
  digitalWrite(SCL, LOW);
  Wire.setClock(I2C_CLOCK_HZ);
#if defined(WIRE_HAS_TIMEOUT)
  Wire.setWireTimeout(25000, true);
#endif
  randomSeed(analogRead(A0));
  Serial.println(F("fake_tv: bench stand-in for the TV's processor"));
  help();
  nextEe = millis() + 3000;
  nextStats = millis() + STATS_MS;
}

void loop() {
  uint32_t now = millis();
  pollRemote();

  if (traffic && (int32_t)(now - nextTraffic) >= 0) {
    readRtcSeconds();
    uint32_t gap = traffic == 1 ? 200 : traffic == 2 ? 15 : random(18, 25);
    nextTraffic = now + gap;
  }
  if ((int32_t)(now - nextEe) >= 0)    { nextEe = now + EE_CHECK_MS; eeCheck(); }
  if (fight && (int32_t)(now - nextFight) >= 0) { nextFight = now + FIGHT_MS; menuChange(); }
  if ((int32_t)(now - nextStats) >= 0) { nextStats = now + STATS_MS; stats(); }

  if (Serial.available()) {
    char c = Serial.read();
    switch (c) {
      case '0': case '1': case '2': case '3':
        traffic = c - '0';
        Serial.print(F("traffic ")); Serial.println(traffic);
        break;
      case 'm': menuChange(); break;
      case 'f':
        fight = !fight; nextFight = now;
        Serial.print(F("fight ")); Serial.println(fight ? F("on") : F("off"));
        break;
      case 'h': Serial.println(F("remote: holding test button 2 s"));
                startRemote(TEST_CODE, TEST_BITS, 2000, -1); break;
      case 't': Serial.println(F("remote: tapping test button"));
                startRemote(TEST_CODE, TEST_BITS, 0, 3); break;
      case 'x': Serial.println(F("remote: holding a different button 2 s"));
                startRemote(OTHER_CODE, TEST_BITS, 2000, -1); break;
      case 'e': eeCheck(); break;
      case 's': stats(); break;
      case '?': help(); break;
      default: break;
    }
  }
}
