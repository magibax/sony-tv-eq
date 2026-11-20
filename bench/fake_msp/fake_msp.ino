/*
  fake_msp — bench stand-in for the TV's sound chip (Micronas MSP3411G).

  Runs on a spare Arduino Nano (ATmega328P). It answers on the I2C bus at the
  sound chip's address and speaks the same DSP read/write protocol, so the
  real sony_tv_eq sketch can be tested on real hardware before the TV is
  opened. It prints every register the EQ board writes, counts beeps, and
  warns about anything the real chip would not like.

  Wiring (see docs/WALKTHROUGH.md, "Bench test"):
    A4 = SDA, A5 = SCL, GND to the shared bench ground.
    Optional: active buzzer + to D8, - to GND (sounds while the EQ board
    "beeps"). The on-board LED lights during a beep too.

  Serial monitor at 115200 baud. Type a letter and press Enter:
    s  show the tone registers
    c  "channel change": the TV puts its own tone settings back
       (tone mode = bass/treble, bass +3 dB, treble +1 dB)
    o  TV to standby / back on. In standby the chip stops answering; on
       the way back every register returns to its default (all zero),
       exactly as the real chip does after power-up
    h  help

  Protocol (MSP 34x1G data sheet):
    write:  [40h W] 12h reg_hi reg_lo data_hi data_lo [P]
    read:   [40h W] 13h reg_hi reg_lo [Sr] [40h R] data_hi data_lo [P]
*/

#include <Wire.h>

// ------------------------------------------------------------------ settings
const uint8_t  MSP_ADDR   = 0x40;    // 7-bit; 80h in 8-bit notation
// The real chip may hold the clock low for up to 1 ms before answering a
// read. Set to 1000 to check the EQ board copes; 0 = answer at once.
const uint16_t STRETCH_US = 0;
const uint8_t  PIN_BEEP   = 8;       // optional active buzzer
const uint8_t  PIN_LED    = LED_BUILTIN;

// ------------------------------------------------------------------ registers
const uint8_t  SUB_WR_DSP = 0x12, SUB_RD_DSP = 0x13;
const uint16_t N_REGS     = 0x60;    // DSP registers 0000h..005Fh
const uint16_t REG_BASS = 0x0002, REG_TREBLE = 0x0003, REG_BEEPER = 0x0014;
const uint16_t REG_MODE = 0x0020, REG_BAND1 = 0x0021;

volatile uint16_t regs[N_REGS];
volatile uint16_t readReg = 0;
volatile bool     online = false;

// Events are queued in the I2C interrupt and printed from loop().
const uint8_t EV_WRITE = 1, EV_BAD = 2, EV_READ_UNKNOWN = 3;
const uint8_t QLEN = 32;
volatile uint8_t  qKind[QLEN];
volatile uint16_t qReg[QLEN], qVal[QLEN];
volatile uint8_t  qHead = 0, qTail = 0;
volatile uint16_t qDropped = 0;
volatile uint32_t nWrites = 0, nReads = 0, nBad = 0;

uint32_t nBeeps = 0, nWarnings = 0;
uint32_t beepOffAt = 0;

void push(uint8_t kind, uint16_t reg, uint16_t val) {
  uint8_t next = (qHead + 1) % QLEN;
  if (next == qTail) { qDropped++; return; }
  qKind[qHead] = kind; qReg[qHead] = reg; qVal[qHead] = val;
  qHead = next;
}

// Called at the end of each write from the master (stop or repeated start).
void onReceive(int n) {
  uint8_t b[6];
  uint8_t k = 0;
  while (Wire.available()) {
    uint8_t x = Wire.read();
    if (k < sizeof(b)) b[k] = x;
    k++;
  }
  if (k == 5 && b[0] == SUB_WR_DSP) {
    uint16_t reg = ((uint16_t)b[1] << 8) | b[2];
    uint16_t val = ((uint16_t)b[3] << 8) | b[4];
    if (reg < N_REGS) regs[reg] = val;
    nWrites++;
    push(EV_WRITE, reg, val);
  } else if (k == 3 && b[0] == SUB_RD_DSP) {
    readReg = ((uint16_t)b[1] << 8) | b[2];     // data follows on the read
    if (readReg >= N_REGS) push(EV_READ_UNKNOWN, readReg, 0);
  } else {
    nBad++;
    push(EV_BAD, k, k ? b[0] : 0);              // length, first byte
  }
}

// Called when the master reads after a repeated start.
void onRequest() {
  if (STRETCH_US) delayMicroseconds(STRETCH_US);
  uint16_t v = readReg < N_REGS ? regs[readReg] : 0;
  uint8_t out[2] = { (uint8_t)(v >> 8), (uint8_t)(v & 0xFF) };
  Wire.write(out, 2);
  nReads++;
}

// ------------------------------------------------------------------ helpers
void printHex4(uint16_t v) {
  if (v < 0x1000) Serial.print('0');
  if (v < 0x100)  Serial.print('0');
  if (v < 0x10)   Serial.print('0');
  Serial.print(v, HEX);
}

// High byte as dB: signed, 1/8 dB per step.
void printDb(uint16_t v) {
  float db = (int8_t)(v >> 8) / 8.0f;
  if (db >= 0) Serial.print('+');
  Serial.print(db, 3);
  Serial.print(F(" dB"));
}

const __FlashStringHelper *regName(uint16_t reg) {
  switch (reg) {
    case 0x0000: return F("volume");
    case 0x0001: return F("balance");
    case REG_BASS:   return F("bass");
    case REG_TREBLE: return F("treble");
    case REG_BEEPER: return F("beeper");
    case REG_MODE:   return F("tone mode");
    case 0x0021: return F("band 1 (<120 Hz)");
    case 0x0022: return F("band 2 (500 Hz)");
    case 0x0023: return F("band 3 (1.5 kHz)");
    case 0x0024: return F("band 4 (5 kHz)");
    case 0x0025: return F("band 5 (>10 kHz)");
    default:     return F("other");
  }
}

void warn(const __FlashStringHelper *msg) {
  nWarnings++;
  Serial.print(F("WARNING: ")); Serial.println(msg);
}

// The register set the EQ board (and the fake TV) is allowed to write.
bool expectedReg(uint16_t reg) {
  return reg == REG_BASS || reg == REG_TREBLE || reg == REG_BEEPER ||
         (reg >= REG_MODE && reg <= REG_BAND1 + 4);
}

void showTone() {
  noInterrupts();
  uint16_t mode = regs[REG_MODE], bass = regs[REG_BASS], treble = regs[REG_TREBLE];
  uint16_t band[5];
  for (uint8_t i = 0; i < 5; i++) band[i] = regs[REG_BAND1 + i];
  interrupts();
  Serial.print(F("tone mode ")); printHex4(mode);
  Serial.println((mode >> 8) == 0xFF ? F(" (equaliser)") : F(" (bass/treble)"));
  Serial.print(F("  bass ")); printDb(bass);
  Serial.print(F("  treble ")); printDb(treble); Serial.println();
  Serial.print(F("  bands"));
  for (uint8_t i = 0; i < 5; i++) { Serial.print(' '); printDb(band[i]); }
  Serial.println();
  Serial.print(F("  writes ")); Serial.print(nWrites);
  Serial.print(F(", reads ")); Serial.print(nReads);
  Serial.print(F(", bad frames ")); Serial.print(nBad);
  Serial.print(F(", beeps ")); Serial.print(nBeeps);
  Serial.print(F(", warnings ")); Serial.println(nWarnings);
}

void resetRegisters() {
  noInterrupts();
  for (uint16_t i = 0; i < N_REGS; i++) regs[i] = 0;
  interrupts();
}

void goOnline() {
  resetRegisters();                 // the real chip powers up with defaults
  Wire.begin(MSP_ADDR);
  Wire.onReceive(onReceive);
  Wire.onRequest(onRequest);
  digitalWrite(SDA, LOW);           // no internal pull-ups: use the bench's
  digitalWrite(SCL, LOW);
  online = true;
  Serial.println(F("TV on: chip answering, all registers at defaults"));
}

void goOffline() {
  Wire.end();
  online = false;
  Serial.println(F("TV in standby: chip not answering"));
}

void help() {
  Serial.println(F("commands: s = show, c = channel change, o = standby on/off, h = help"));
}

// ------------------------------------------------------------------ main
void setup() {
  pinMode(PIN_BEEP, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  Serial.begin(115200);
  Serial.println(F("fake_msp: bench stand-in for the MSP3411G at 0x40"));
  help();
  goOnline();
}

void printEvent(uint8_t kind, uint16_t reg, uint16_t val) {
  if (kind == EV_BAD) {
    Serial.print(F("BAD frame: ")); Serial.print(reg);
    Serial.print(F(" bytes, first ")); printHex4(val); Serial.println();
    warn(F("frame the real chip would not understand"));
    return;
  }
  if (kind == EV_READ_UNKNOWN) {
    Serial.print(F("read of register ")); printHex4(reg);
    Serial.println(F(" (outside the emulated range, answered 0000)"));
    return;
  }
  // A write.
  Serial.print(F("WR ")); printHex4(reg); Serial.print(F(" <- ")); printHex4(val);
  Serial.print(F("  ")); Serial.print(regName(reg));
  if (reg == REG_BASS || reg == REG_TREBLE || (reg >= REG_BAND1 && reg <= REG_BAND1 + 4)) {
    Serial.print(F(" ")); printDb(val);
  }
  Serial.println();

  if (!expectedReg(reg)) warn(F("write to a register the EQ board should never touch"));
  if (reg == REG_BEEPER && (val >> 8) != 0) {
    nBeeps++;
    Serial.print(F("BEEP #")); Serial.println(nBeeps);
    digitalWrite(PIN_BEEP, HIGH);
    digitalWrite(PIN_LED, HIGH);
    beepOffAt = millis() + 120;
  }
  if (reg == REG_MODE) {
    noInterrupts();
    bool eqOn = (regs[REG_MODE] >> 8) == 0xFF;
    bool toneSet = (regs[REG_BASS] >> 8) != 0 || (regs[REG_TREBLE] >> 8) != 0;
    interrupts();
    if (eqOn && toneSet) warn(F("equaliser switched on while bass/treble are not zero"));
  }
}

void loop() {
  // Print what the I2C interrupt queued.
  while (qTail != qHead) {
    noInterrupts();
    uint8_t kind = qKind[qTail];
    uint16_t reg = qReg[qTail], val = qVal[qTail];
    qTail = (qTail + 1) % QLEN;
    interrupts();
    printEvent(kind, reg, val);
  }
  if (qDropped) {
    Serial.print(F("(")); Serial.print(qDropped); Serial.println(F(" events not printed: too many at once)"));
    qDropped = 0;
  }

  if (beepOffAt && (int32_t)(millis() - beepOffAt) >= 0) {
    beepOffAt = 0;
    digitalWrite(PIN_BEEP, LOW);
    digitalWrite(PIN_LED, LOW);
  }

  if (Serial.available()) {
    char c = Serial.read();
    switch (c) {
      case 's': showTone(); break;
      case 'c':
        noInterrupts();
        regs[REG_MODE] = 0x0000;
        regs[REG_BASS] = 0x1800;           // +3 dB
        regs[REG_TREBLE] = 0x0800;         // +1 dB
        interrupts();
        Serial.println(F("channel change: tone back to bass/treble, bass +3 dB, treble +1 dB"));
        break;
      case 'o': if (online) goOffline(); else goOnline(); break;
      case 'h': case '?': help(); break;
      default: break;                      // ignore newlines etc.
    }
  }
}
