# Sony KV-28LS35U hearing EQ (MSP3411G equaliser holder)

A small Arduino board inside the TV that switches on the 5-band graphic
equaliser built into the TV's sound processor and keeps it set to your hearing
curve. No audio wires are cut. The correction applies to the TV speakers,
the headphone socket and every input, and the remote's volume works as before.

| File | What it is |
|---|---|
| `sony_tv_eq/sony_tv_eq.ino` | The Arduino sketch |
| `tools/msp_bands.py` | Turns the audiogram into the five band gains (standard library only) |

## Test status: read this first

- **Not yet run on real hardware.** The sketch was compiled with a desktop
  compiler against stand-in Arduino headers, then run against a simulated
  sound chip. The simulation covered: TV switching on, the TV putting bass and
  treble back, the bypass switch, listen-only mode and the TV switching off.
  It has not been built with the real Arduino toolchain or connected to the TV.
- **Register details come from the MSP 34x0G data sheet**, a sister chip. The
  34x1G data sheet could not be downloaded. Both families list the same
  5-band equaliser, but check with listen-only mode (step 4) before writing
  anything.
- **The TV's I2C bus voltage and the sound chip's address pin are unknown.**
  The sketch finds the address itself. You must measure the bus voltage.

## Your bands

| Band | Below 120 Hz | 500 Hz | 1.5 kHz | 5 kHz | Above 10 kHz |
|---|---|---|---|---|---|
| Gain (dB) | −1 | −5 | +3 | +6 | +3 |

Method: the same half-gain rule as the PC presets, averaged over both ears and
capped at +12 dB. Everything is then lowered by 6 dB so the largest band is
+6 dB. That headroom stops loud scenes clipping inside the chip, so you'll use
a little more volume than before. These five bands are broad and overlap, so
treat the values as a starting point and adjust by ear. To change them, edit
`tools/msp_bands.py` (`MAX_BAND`, or the audiogram), run it and paste the
`EQ_DB` line into the sketch.

## Parts

- Arduino Pro Mini (ATmega328P), **5 V/16 MHz or 3.3 V/8 MHz to match the
  bus voltage** (step 2). Remove its power LED to save standby current.
- USB-serial adapter (FTDI or CP2102) to program it and read its messages.
- Thin wire, heat-shrink, a small plastic box or Kapton tape, and double-sided foam tape.
- Optional: two small switches, for bypass (D2) and listen-only (D3).
- Recommended: a cheap 8-channel USB logic analyser and PulseView, to watch the bus.

## Safety

The picture tube keeps a dangerous high-voltage charge after the set is
unplugged, and part of the A board (the power supply primary) is at mains
potential when plugged in. Unplug the set and discharge the tube's anode
before reaching in. Do every measurement on the low-voltage side of the A
board, with the set's back off only as long as needed. If you are not sure how to
do this safely, have a TV technician fit the four wires.

## Steps

### 1. Back up the settings memory

IC004 on the A board is the TV's settings EEPROM (I2C). It holds the factory
picture-geometry adjustments, which are tedious to redo. Read it with a
CH341A programmer and an SOIC/DIP clip and save the file before going further.

### 2. Find the bus and measure it

The TV's processor (IC001), the settings memory (IC004), the tuner and the
sound processor share one I2C bus (SDA/SCL). IC004 is the easiest place to
connect. On a standard 24Cxx memory chip, pin 4 is GND, pin 5 is SDA and
pin 6 is SCL. Check this against the part on your board.

With the TV **on**, measure SDA and SCL to ground with a meter:

- **About 5 V:** use the 5 V Pro Mini.
- **About 3.3 V:** use the 3.3 V Pro Mini.

Also measure with the TV in **standby**. This tells you whether the bus stays
powered.

### 3. Choose the power source

Power the board from a supply that is on whenever the bus pull-ups are. An
unpowered Arduino connected to a live bus would drag the bus down through its
input protection and could stop the TV starting.

- If the bus stays up in standby, use the standby 5 V rail. On the schematic
  it runs to the front-panel board (F2) as "STBY 5V"; find it with a meter.
  Feed it to the Pro Mini's RAW pin.
- If the bus is dead in standby, use the main 5 V rail. It switches on and off
  with the TV.

The sketch handles both cases: it waits for the sound chip to answer, then
waits 10 s more before doing anything.

### 4. Listen-only run (writes nothing)

1. Flash the sketch. Connect D3 to GND (listen-only).
2. Connect GND, SDA (A4) and SCL (A5) to the bus. Connect power as in step 3,
   and the USB-serial adapter for its messages (115200 baud).
3. Switch the TV on. You should see:
   `MSP answered at 0x40 (8-bit 0x80)`, followed by `read:` lines.
4. Change channels, switch inputs, change bass and treble in the menu, and go
   to standby and back. Note which registers the TV changes. `mode` is
   normally `0000` (bass/treble). The `bass` and `treble` values follow the
   menu.

Stop and investigate if:

- **Nothing answers:** check the wiring and the bus voltage. The address may be
  something else; a logic analyser will show it.
- **The TV misbehaves while the board is connected:** for example it won't
  start, shows error E10 (sound processor) or loses picture settings. Disconnect
  the board.

### 5. Live run

1. Set the TV's own treble and bass to the middle. Switch Dolby Virtual off;
   its interaction with the equaliser is unknown.
2. Remove the D3 jumper. Within about 2 s the sketch writes the equaliser.
   The LED goes solid and the log shows `equaliser written (#1)`.
3. Listen. Speech should sound clearer and brighter. D2 to GND is bypass,
   for comparing with and without.
4. Leave it running for an evening of normal use with the log open. A
   rewrite after each channel change or power-on is normal. A rewrite every
   2 s means the TV keeps fighting it; report back with the log.

### 6. Fit it

Wrap the board in heat-shrink or Kapton tape. Mount it with foam tape on the
low-voltage side of the A board, away from the flyback transformer, the tube
neck and the heatsinks. Keep the bus wires short and twisted together with the
ground wire. A bypass switch reachable from the back panel is handy.

## How it works

- Every 2 seconds it reads the tone registers back from the sound chip. If
  anything differs from your settings, it writes bass = 0, treble = 0, the
  five band gains, then tone mode = equaliser. The data sheet says bass and
  treble must be zero while the equaliser is on.
- **Avoiding clashes with the TV's processor:** before every transfer it waits
  until both bus lines have been quiet for 20 ms, and it runs the bus at
  50 kHz. If the TV's processor starts at the same instant, the ATmega's I2C
  hardware detects the clash and backs off; the sketch retries next cycle.
  The remaining risk is a TV processor that doesn't handle such a clash. The
  settings memory has a write-protect pin, which limits the damage, and the
  step 1 backup covers the rest.
- **What it never touches:** volume, balance, inputs and the control/reset
  register. Reading the control register would clear the reset flag the TV
  uses to detect sound-processor faults.

## Register reference (MSP 34x0G data sheet)

| What | Value |
|---|---|
| Device address (8-bit) | 80h / 84h / 88h, set by the ADR_SEL pin |
| DSP write | `addr 12h reg_hi reg_lo data_hi data_lo` |
| DSP read | `addr 13h reg_hi reg_lo`, repeated start, `addr+1`, read 2 bytes |
| Clock stretching | up to 1 ms, or 1.8 ms on an internal error |
| 0020h tone mode | high byte 00h = bass/treble, FFh = equaliser |
| 0021h–0025h EQ bands | high byte = dB × 8, signed (60h = +12, 08h = +1, F8h = −1, A0h = −12) |
| 0002h bass / 0003h treble | same format; must be 0 while the equaliser is on |
