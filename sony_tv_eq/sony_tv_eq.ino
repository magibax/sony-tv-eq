/*
  sony_tv_eq — switch on the hidden 5-band equaliser in the Sony KV-28LS35U's
  sound processor (Micronas MSP3411G, FE-2 chassis) and hold it on your
  hearing curve.

  Board:  Arduino Nano V3 (ATmega328P, 5 V) — or a Pro Mini. The Nano suits
          a 5 V bus; for a 3.3 V bus use a 3.3 V/8 MHz Pro Mini.
          MEASURE FIRST — see docs/WALKTHROUGH.md.
  Wires:  SDA -> A4, SCL -> A5, GND -> GND, TV 5 V -> 5V pin (Nano) or
          RAW (Pro Mini). Never TV 5 V and USB at the same time.
          Optional: TV's remote-control line (SIRCS) -> 10 k resistor -> D2.

  What it does
    1. Waits until the sound processor answers on the bus (TV switched on),
       then waits STARTUP_DELAY_MS more so the TV finishes its own setup.
    2. Every CHECK_INTERVAL_MS it reads back the tone registers. If the TV has
       put bass/treble back (channel change, menu, leaving standby), it writes
       bass = 0, treble = 0, the five band gains, then tone mode = equaliser.
    3. It only starts a transfer after the bus has been quiet for
       BUS_IDLE_US, and the ATmega's I2C hardware backs off if the TV's
       processor starts at the same instant (multi-master arbitration).

  Switching it on and off (the choice is remembered through power cuts)
    * Hold the remote button set in IR_TOGGLE_CODE for IR_HOLD_MS.
      With IR_TOGGLE_BITS = 0 (the default) the remote is not used; in
      listen-only mode every remote code is printed so you can pick one.
    * Or press a push-button between D4 and GND.
    The TV beeps once when the equaliser goes on, twice when it goes off.

  Pins
    D2         = remote-control line in (via 10 k), optional
    D4 to GND  = on/off push-button (momentary), optional
    D5 to GND  = listen only: never writes, just prints what it reads
    D13 LED    = on: equaliser held | slow blink: waiting for TV
                 fast blink: listen only | off: switched off
  Serial 115200 baud prints everything it reads and writes.

  Register facts (Micronas MSP 34x1G data sheet):
    device address 80h/84h/88h (8-bit write) = 0x40/0x42/0x44 (7-bit)
    write DSP:  [addr] 12h  reg_hi reg_lo  data_hi data_lo
    read DSP:   [addr] 13h  reg_hi reg_lo  [Sr][addr+1] data_hi data_lo
                (all DSP registers are readable via 13h)
    0x0020 tone mode: high byte 00h = bass/treble, FFh = equaliser
    0x0021..0x0025 equaliser bands: high byte = dB * 8 (signed), +-12 dB,
        one LSB is about 1/8 dB
        band 1 below 120 Hz, 2 = 500 Hz, 3 = 1.5 kHz, 4 = 5 kHz, 5 above 10 kHz
    0x0002 bass, 0x0003 treble: must be 0 while the equaliser is on
    0x0014 beeper: high byte volume (00 off .. 7F), low byte pitch (40h = 1 kHz)
    The equaliser sits after the virtualiser (Virtual Dolby) and AVC in the
    loudspeaker chain, so it works with them on. All registers return to
    their defaults whenever the chip powers up, e.g. leaving standby.

  Remote: Sony SIRCS. The receiver output idles high and goes low for each
  burst: a 2.4 ms start burst, then per bit 1.2 ms = 1 or 0.6 ms = 0,
  least significant bit first; 12, 15 or 20 bits; repeated every 45 ms
  while a button is held.
*/

#include <Wire.h>
#include <EEPROM.h>

// ------------------------------------------------------------------ settings
// Band gains in dB (1/8 dB steps), from tools/msp_bands.py (speaker curve,
// both ears averaged, highest band lowered to +6 dB for headroom).
// Range -12..+12.
//                         <120Hz   500Hz  1.5kHz  5kHz   >10kHz
const float EQ_DB[5]   = { -1.0,   -4.75,  3.0,   6.0,   2.75 };

// 7-bit addresses to try. Leave all three unless you know ADR_SEL.
const uint8_t CANDIDATE_ADDR[] = { 0x40, 0x42, 0x44 };

const uint32_t STARTUP_DELAY_MS  = 10000;  // after the MSP first answers
const uint32_t CHECK_INTERVAL_MS = 2000;   // how often to read back
const uint32_t BUS_IDLE_US       = 20000;  // quiet time before we talk
const uint32_t BUS_WAIT_MAX_MS   = 500;    // give up waiting for quiet after this
const uint32_t I2C_CLOCK_HZ      = 50000;  // slow and safe; MSP allows 1 MHz

// Remote toggle. Copy the code printed in listen-only mode, e.g.
//   "remote: 12-bit code 0x0A5"  ->  IR_TOGGLE_CODE 0x0A5, IR_TOGGLE_BITS 12
// Pick a button that does nothing harmful when held (a teletext colour key
// outside teletext, for example).
const uint32_t IR_TOGGLE_CODE = 0x000;
const uint8_t  IR_TOGGLE_BITS = 0;         // 0 = remote toggle off
const uint32_t IR_HOLD_MS     = 1500;      // hold this long to toggle

// Confirmation beep. Raise BEEP_VOLUME if you can't hear it, 0 = no beep.
const uint8_t  BEEP_VOLUME = 0x20;         // 00..7F
const uint8_t  BEEP_PITCH  = 0x40;         // 40h = 1 kHz

const uint8_t PIN_IR     = 2;              // INT0
const uint8_t PIN_BUTTON = 4;
const uint8_t PIN_LISTEN = 5;
const uint8_t PIN_LED    = LED_BUILTIN;

// ------------------------------------------------------------------ registers
const uint8_t  SUB_WR_DSP = 0x12;
const uint8_t  SUB_RD_DSP = 0x13;
const uint16_t REG_BASS   = 0x0002;
const uint16_t REG_TREBLE = 0x0003;
const uint16_t REG_BEEPER = 0x0014;
const uint16_t REG_MODE   = 0x0020;
const uint16_t REG_BAND1  = 0x0021;
const uint8_t  MODE_BASS_TREBLE = 0x00;
const uint8_t  MODE_EQUALISER   = 0xFF;

const int     EE_MAGIC_ADDR = 0, EE_STATE_ADDR = 1;
const uint8_t EE_MAGIC      = 0xE7;

// ------------------------------------------------------------------ state
enum State { WAIT_MSP, SETTLING, RUNNING };
State    state = WAIT_MSP;
uint8_t  mspAddr = 0;
uint32_t stateSince = 0;
uint32_t lastCheck = 0;
uint32_t rewrites = 0;
bool     eqEnabled = true;
bool     beepPending = false;

// ------------------------------------------------------------------ remote
// Frames are decoded, and the toggle button's hold is timed, inside the
// interrupt. loop() can be busy for a few hundred ms while it waits for a
// quiet bus, and the hold must not depend on that.
const uint32_t IR_GAP_US = 250000;                 // longer gap = new press

volatile uint32_t irFallUs = 0, irLastEdgeUs = 0;
volatile uint32_t irBits = 0;
volatile uint8_t  irCount = 0;
volatile bool     irInFrame = false;
volatile uint32_t irLastCode = 0;                  // last complete frame
volatile uint8_t  irLastBits = 0;
volatile bool     irNew = false;
volatile uint32_t irHoldStartUs = 0, irHoldLastUs = 0;   // toggle button
volatile uint16_t irPressId = 0;                   // +1 for each new press

// The frame in progress is complete (next start burst, or 3 ms of silence).
void irFrameDone(uint32_t t) {
  irInFrame = false;
  if (irCount != 12 && irCount != 15 && irCount != 20) return;
  irLastCode = irBits; irLastBits = irCount; irNew = true;
  if (IR_TOGGLE_BITS != 0 && irCount == IR_TOGGLE_BITS && irBits == IR_TOGGLE_CODE) {
    if (irPressId == 0 || t - irHoldLastUs > IR_GAP_US) { irHoldStartUs = t; irPressId++; }
    irHoldLastUs = t;
  }
}

// Called on every edge of the remote line. 'low' = burst present.
void irEdge(bool low, uint32_t t) {
  irLastEdgeUs = t;
  if (low) { irFallUs = t; return; }
  uint32_t w = t - irFallUs;                       // burst length
  if (w >= 2000 && w <= 2900) {                    // start burst
    if (irInFrame) irFrameDone(t);                 // previous frame ended
    irInFrame = true; irBits = 0; irCount = 0;
  } else if (irInFrame && irCount < 20 && w >= 400 && w <= 1500) {
    if (w >= 900) irBits |= (1UL << irCount);
    irCount++;
  } else {
    irInFrame = false;                             // noise
  }
}

void irIsr() { irEdge(digitalRead(PIN_IR) == LOW, micros()); }

// Returns true and fills code/bits when a new complete frame is waiting.
// (While loop() is busy only the newest frame is kept, which is fine for
// printing codes; the hold timing above sees every frame.)
bool irTakeFrame(uint32_t &code, uint8_t &bits) {
  bool got = false;
  noInterrupts();
  uint32_t now = micros();
  if (irInFrame && now - irLastEdgeUs > 3000) irFrameDone(now);
  if (irNew) { code = irLastCode; bits = irLastBits; irNew = false; got = true; }
  interrupts();
  return got;
}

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

// dB -> register high byte: dB * 8, rounded, clamped to -12..+12 dB.
uint8_t dbToByte(float db) {
  long eighths = lround(db * 8.0f);
  if (eighths > 96)  eighths = 96;    // 60h = +12 dB
  if (eighths < -96) eighths = -96;   // A0h = -12 dB
  return (uint8_t)(int8_t)eighths;
}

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
  Serial.println(F("switched off: tone mode set to bass/treble"));
  return true;
}

// One beep = on, two = off. Always ends with the beeper off.
void beep(uint8_t count) {
  if (BEEP_VOLUME == 0) return;
  for (uint8_t i = 0; i < count; i++) {
    dspWrite(mspAddr, REG_BEEPER, BEEP_VOLUME, BEEP_PITCH);
    delay(120);
    dspWrite(mspAddr, REG_BEEPER, 0x00, 0x00);
    if (i + 1 < count) delay(120);
  }
}

void setEnabled(bool on, const __FlashStringHelper *why) {
  eqEnabled = on;
  EEPROM.update(EE_MAGIC_ADDR, EE_MAGIC);
  EEPROM.update(EE_STATE_ADDR, on ? 1 : 0);
  Serial.print(F("equaliser ")); Serial.print(on ? F("ON") : F("OFF"));
  Serial.print(F(" (")); Serial.print(why); Serial.println(')');
  beepPending = (state == RUNNING);           // no beep if the TV is off
  lastCheck = millis() - CHECK_INTERVAL_MS;   // act on it straight away
}

void pollButton() {
  static bool lastRaw = HIGH, stable = HIGH;
  static uint32_t changedAt = 0;
  bool raw = digitalRead(PIN_BUTTON);
  if (raw != lastRaw) { lastRaw = raw; changedAt = millis(); }
  if (millis() - changedAt > 40 && raw != stable) {
    stable = raw;
    if (stable == LOW) setEnabled(!eqEnabled, F("button"));
  }
}

void pollRemote(bool listen) {
  static uint16_t firedPress = 0;                 // press that already toggled
  uint32_t code; uint8_t bits;

  if (irTakeFrame(code, bits) && listen) {
    Serial.print(F("remote: ")); Serial.print(bits);
    Serial.print(F("-bit code 0x")); Serial.println(code, HEX);
  }

  // One toggle per press, once the frames show it held for IR_HOLD_MS.
  noInterrupts();
  uint16_t press = irPressId;
  uint32_t held = irHoldLastUs - irHoldStartUs;
  interrupts();
  if (press != 0 && press != firedPress && held >= IR_HOLD_MS * 1000UL) {
    firedPress = press;
    setEnabled(!eqEnabled, F("remote"));
  }
}

void updateLed(bool listen) {
  uint32_t t = millis();
  bool on;
  if (state != RUNNING)  on = (t / 1000) % 2;   // slow blink: waiting
  else if (listen)       on = (t / 150) % 2;    // fast blink: listen only
  else                   on = eqEnabled;
  digitalWrite(PIN_LED, on);
}

// ------------------------------------------------------------------ main
void setup() {
  pinMode(PIN_IR, INPUT);                  // driven by the TV's IR receiver
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(PIN_LISTEN, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
  Serial.begin(115200);

  if (EEPROM.read(EE_MAGIC_ADDR) == EE_MAGIC)
    eqEnabled = EEPROM.read(EE_STATE_ADDR) != 0;

  Wire.begin();
  // Turn OFF the ATmega's internal pull-ups: the TV already has its own, and
  // ours would pull a 3.3 V bus up to 5 V.
  digitalWrite(SDA, LOW);
  digitalWrite(SCL, LOW);
  Wire.setClock(I2C_CLOCK_HZ);
#if defined(WIRE_HAS_TIMEOUT)
  Wire.setWireTimeout(25000, true);   // MSP may stretch the clock up to 1.8 ms
#endif
  attachInterrupt(digitalPinToInterrupt(PIN_IR), irIsr, CHANGE);

  Serial.println(F("sony_tv_eq: MSP3411G equaliser holder"));
  Serial.print(F("bands (dB):"));
  for (uint8_t i = 0; i < 5; i++) { Serial.print(' '); Serial.print(EQ_DB[i], 3); }
  Serial.println();
  Serial.print(F("equaliser is ")); Serial.println(eqEnabled ? F("ON") : F("OFF"));
  enterState(WAIT_MSP);
}

void loop() {
  bool listen = digitalRead(PIN_LISTEN) == LOW;
  pollButton();
  pollRemote(listen);
  updateLed(listen);

  uint32_t now = millis();
  if (now - lastCheck < (state == WAIT_MSP ? 1000UL : CHECK_INTERVAL_MS)) return;
  lastCheck = now;

  switch (state) {
    case WAIT_MSP:
      if (findMsp()) enterState(SETTLING);
      break;

    case SETTLING: {
      bool m;
      if (!readTone(eqEnabled, m, true)) { enterState(WAIT_MSP); break; }
      if (now - stateSince >= STARTUP_DELAY_MS) enterState(RUNNING);
      break;
    }

    case RUNNING: {
      bool matches;
      if (!readTone(eqEnabled, matches, listen)) {
        Serial.println(F("MSP stopped answering (TV off?)"));
        enterState(WAIT_MSP);
        break;
      }
      if (!matches && !listen) {
        if (!(eqEnabled ? applyEq() : applyBypass()))
          Serial.println(F("write failed, will retry"));
      }
      if (beepPending) {
        beepPending = false;
        if (!listen) beep(eqEnabled ? 1 : 2);
      }
      break;
    }
  }
}
