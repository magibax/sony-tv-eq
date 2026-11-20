/*
  sony_tv_eq — switch on the hidden 5-band equaliser in the Sony KV-28LS35U's
  sound processor (Micronas MSP3411G, FE-2 chassis) and hold it on your
  hearing curve.

  Board:  Arduino Pro Mini / Nano (ATmega328P). Use the 5 V board if the TV's
          I2C bus idles at 5 V, the 3.3 V board if it idles at 3.3 V.
          MEASURE FIRST — see README.md.
  Wires:  SDA -> A4, SCL -> A5, GND -> GND, power -> RAW (or 5V).

  What it does
    1. Waits until the sound processor answers on the bus (TV switched on),
       then waits STARTUP_DELAY_MS more so the TV finishes its own setup.
    2. Every CHECK_INTERVAL_MS it reads back the tone registers. If the TV has
       put bass/treble back (channel change, menu, power cycle), it writes
       bass = 0, treble = 0, the five band gains, then tone mode = equaliser.
    3. It only starts a transfer after the bus has been quiet for
       BUS_IDLE_US, and the ATmega's I2C hardware backs off if the TV's
       processor starts at the same instant (multi-master arbitration).

  Pins
    D2 to GND  = bypass: equaliser off, TV's normal bass/treble mode
    D3 to GND  = listen only: never writes, just prints what it reads
    D13 LED    = on: equaliser held | slow blink: waiting for TV
                 fast blink: listen only | off: bypass
  Serial 115200 baud prints everything it reads and writes.

  Register facts (MSP 34x0G data sheet, Micronas; the 34x1G is the same
  family with Virtual Dolby added — confirm with listen-only mode first):
    device address 80h/84h/88h (8-bit write) = 0x40/0x42/0x44 (7-bit)
    write DSP:  [addr] 12h  reg_hi reg_lo  data_hi data_lo
    read DSP:   [addr] 13h  reg_hi reg_lo  [Sr][addr+1] data_hi data_lo
    0x0020 tone mode: high byte 00h = bass/treble, FFh = equaliser
    0x0021..0x0025 equaliser bands: high byte = dB * 8 (signed), +-12 dB
        band 1 below 120 Hz, 2 = 500 Hz, 3 = 1.5 kHz, 4 = 5 kHz, 5 above 10 kHz
    0x0002 bass, 0x0003 treble: must be 0 while the equaliser is on
*/

#include <Wire.h>

// ------------------------------------------------------------------ settings
// Band gains in whole dB, from tools/msp_bands.py (speaker curve, both ears
// averaged, highest band lowered to +6 dB for headroom). Range -12..+12.
//                          <120Hz  500Hz  1.5kHz  5kHz  >10kHz
const int8_t EQ_DB[5]   = {   -1,    -5,     3,     6,     3   };

// 7-bit addresses to try. Leave all three unless you know ADR_SEL.
const uint8_t CANDIDATE_ADDR[] = { 0x40, 0x42, 0x44 };

const uint32_t STARTUP_DELAY_MS  = 10000;  // after the MSP first answers
const uint32_t CHECK_INTERVAL_MS = 2000;   // how often to read back
const uint32_t BUS_IDLE_US       = 20000;  // quiet time before we talk
const uint32_t BUS_WAIT_MAX_MS   = 500;    // give up waiting for quiet after this
const uint32_t I2C_CLOCK_HZ      = 50000;  // slow and safe; MSP allows 1 MHz

const uint8_t PIN_BYPASS = 2;
const uint8_t PIN_LISTEN = 3;
const uint8_t PIN_LED    = LED_BUILTIN;

// ------------------------------------------------------------------ registers
const uint8_t  SUB_WR_DSP = 0x12;
const uint8_t  SUB_RD_DSP = 0x13;
const uint16_t REG_BASS   = 0x0002;
const uint16_t REG_TREBLE = 0x0003;
const uint16_t REG_MODE   = 0x0020;
const uint16_t REG_BAND1  = 0x0021;
const uint8_t  MODE_BASS_TREBLE = 0x00;
const uint8_t  MODE_EQUALISER   = 0xFF;

// ------------------------------------------------------------------ state
enum State { WAIT_MSP, SETTLING, RUNNING };
State    state = WAIT_MSP;
uint8_t  mspAddr = 0;
uint32_t stateSince = 0;
uint32_t lastCheck = 0;
uint32_t rewrites = 0;

// ------------------------------------------------------------------ helpers
static inline bool busLinesHigh() {
#if defined(__AVR_ATmega328P__) || defined(__AVR_ATmega168__)
  return (PINC & 0x30) == 0x30;            // PC4 = SDA (A4), PC5 = SCL (A5)
#else
  return digitalRead(SDA) && digitalRead(SCL);
#endif
}

// True once SDA and SCL have both stayed high for BUS_IDLE_US.
bool waitBusIdle() {
  uint32_t t0 = millis();
  uint32_t quietFrom = micros();
  while (millis() - t0 < BUS_WAIT_MAX_MS) {
    if (!busLinesHigh()) quietFrom = micros();
    else if (micros() - quietFrom >= BUS_IDLE_US) return true;
  }
  return false;
}

int8_t clampDb(int8_t db) { return db > 12 ? 12 : (db < -12 ? -12 : db); }
uint8_t dbToByte(int8_t db) { return (uint8_t)(int8_t)(clampDb(db) * 8); }

bool dspRead(uint8_t addr, uint16_t reg, uint16_t &value) {
  if (!waitBusIdle()) return false;
  Wire.beginTransmission(addr);
  Wire.write(SUB_RD_DSP);
  Wire.write(reg >> 8);
  Wire.write(reg & 0xFF);
  // Repeated start, no stop. On a NACK or lost arbitration the Wire library
  // has already released the bus, so just report failure.
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(addr, (uint8_t)2) != 2) return false;
  uint8_t hi = Wire.read();
  uint8_t lo = Wire.read();
  value = ((uint16_t)hi << 8) | lo;
  return true;
}

bool dspWrite(uint8_t addr, uint16_t reg, uint8_t hi, uint8_t lo = 0x00) {
  if (!waitBusIdle()) return false;
  Wire.beginTransmission(addr);
  Wire.write(SUB_WR_DSP);
  Wire.write(reg >> 8);
  Wire.write(reg & 0xFF);
  Wire.write(hi);
  Wire.write(lo);
  return Wire.endTransmission(true) == 0;
}

void printHex(uint16_t v) {
  if (v < 0x1000) Serial.print('0');
  if (v < 0x100)  Serial.print('0');
  if (v < 0x10)   Serial.print('0');
  Serial.print(v, HEX);
}

void enterState(State s) {
  state = s;
  stateSince = millis();
  static const char *names[] = { "WAIT_MSP", "SETTLING", "RUNNING" };
  Serial.print(F("state -> ")); Serial.println(names[s]);
}

// Try each candidate address with a harmless DSP read.
bool findMsp() {
  for (uint8_t i = 0; i < sizeof(CANDIDATE_ADDR); i++) {
    uint16_t v;
    if (dspRead(CANDIDATE_ADDR[i], REG_MODE, v)) {
      mspAddr = CANDIDATE_ADDR[i];
      Serial.print(F("MSP answered at 0x")); Serial.print(mspAddr, HEX);
      Serial.print(F(" (8-bit 0x")); Serial.print(mspAddr << 1, HEX);
      Serial.print(F("), tone mode = ")); printHex(v); Serial.println();
      return true;
    }
  }
  return false;
}

// Read the tone registers. Returns false if the MSP stopped answering.
// 'matches' says whether everything is already as we want it.
bool readTone(bool wantEq, bool &matches, bool verbose) {
  uint16_t mode, bass, treble, band[5];
  if (!dspRead(mspAddr, REG_MODE, mode))     return false;
  if (!dspRead(mspAddr, REG_BASS, bass))     return false;
  if (!dspRead(mspAddr, REG_TREBLE, treble)) return false;
  for (uint8_t i = 0; i < 5; i++)
    if (!dspRead(mspAddr, REG_BAND1 + i, band[i])) return false;

  if (wantEq) {
    matches = (mode >> 8) == MODE_EQUALISER && (bass >> 8) == 0 && (treble >> 8) == 0;
    for (uint8_t i = 0; i < 5; i++)
      if ((band[i] >> 8) != dbToByte(EQ_DB[i])) matches = false;
  } else {
    matches = (mode >> 8) == MODE_BASS_TREBLE;
  }

  if (verbose || !matches) {
    Serial.print(F("read: mode ")); printHex(mode);
    Serial.print(F(" bass "));      printHex(bass);
    Serial.print(F(" treble "));    printHex(treble);
    Serial.print(F(" bands"));
    for (uint8_t i = 0; i < 5; i++) { Serial.print(' '); printHex(band[i]); }
    Serial.println(matches ? F("  ok") : F("  differs"));
  }
  return true;
}

bool applyEq() {
  // Bass and treble must be zero while the equaliser is on (data sheet).
  if (!dspWrite(mspAddr, REG_BASS, 0x00))   return false;
  if (!dspWrite(mspAddr, REG_TREBLE, 0x00)) return false;
  for (uint8_t i = 0; i < 5; i++)
    if (!dspWrite(mspAddr, REG_BAND1 + i, dbToByte(EQ_DB[i]))) return false;
  if (!dspWrite(mspAddr, REG_MODE, MODE_EQUALISER)) return false;
  rewrites++;
  Serial.print(F("equaliser written (#")); Serial.print(rewrites); Serial.println(')');
  return true;
}

bool applyBypass() {
  // Back to bass/treble mode. Bass/treble stay at 0 until you touch them in
  // the TV's sound menu, which makes the TV send its own values again.
  if (!dspWrite(mspAddr, REG_MODE, MODE_BASS_TREBLE)) return false;
  Serial.println(F("bypass: tone mode set to bass/treble"));
  return true;
}

void updateLed(bool bypass, bool listen) {
  uint32_t t = millis();
  bool on;
  if (state != RUNNING)  on = (t / 1000) % 2;   // slow blink: waiting
  else if (listen)       on = (t / 150) % 2;    // fast blink: listen only
  else if (bypass)       on = false;
  else                   on = true;
  digitalWrite(PIN_LED, on);
}

// ------------------------------------------------------------------ main
void setup() {
  pinMode(PIN_BYPASS, INPUT_PULLUP);
  pinMode(PIN_LISTEN, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
  Serial.begin(115200);

  Wire.begin();
  // Turn OFF the ATmega's internal pull-ups: the TV already has its own, and
  // ours would pull a 3.3 V bus up to 5 V.
  digitalWrite(SDA, LOW);
  digitalWrite(SCL, LOW);
  Wire.setClock(I2C_CLOCK_HZ);
#if defined(WIRE_HAS_TIMEOUT)
  Wire.setWireTimeout(25000, true);   // MSP may stretch the clock up to 1.8 ms
#endif

  Serial.println(F("sony_tv_eq: MSP3411G equaliser holder"));
  Serial.print(F("bands (dB):"));
  for (uint8_t i = 0; i < 5; i++) { Serial.print(' '); Serial.print(EQ_DB[i]); }
  Serial.println();
  enterState(WAIT_MSP);
}

void loop() {
  bool bypass = digitalRead(PIN_BYPASS) == LOW;
  bool listen = digitalRead(PIN_LISTEN) == LOW;
  updateLed(bypass, listen);

  uint32_t now = millis();
  if (now - lastCheck < (state == WAIT_MSP ? 1000UL : CHECK_INTERVAL_MS)) return;
  lastCheck = now;

  switch (state) {
    case WAIT_MSP:
      if (findMsp()) enterState(SETTLING);
      break;

    case SETTLING: {
      bool m;
      if (!readTone(!bypass, m, true)) { enterState(WAIT_MSP); break; }
      if (now - stateSince >= STARTUP_DELAY_MS) enterState(RUNNING);
      break;
    }

    case RUNNING: {
      bool matches;
      if (!readTone(!bypass, matches, listen)) {
        Serial.println(F("MSP stopped answering (TV off?)"));
        enterState(WAIT_MSP);
        break;
      }
      if (matches || listen) break;
      if (!(bypass ? applyBypass() : applyEq()))
        Serial.println(F("write failed, will retry"));
      break;
    }
  }
}
