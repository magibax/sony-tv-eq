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
  treble back, the on/off button and its beeps, decoding the remote and the
  hold-to-toggle (a short tap must not toggle), listen-only mode and the TV
  switching off. It has not been built with the real Arduino toolchain or
  connected to the TV.
- **Register details are checked against the MSP 34x1G data sheet** (Micronas,
  the family the TV's MSP3411G belongs to). Addresses, the bus protocol, the
  tone-mode switch, the band registers and their format all match the sketch.
  The equaliser sits after the Virtual Dolby virtualiser in the chip's
  loudspeaker chain, so the two can run together.
- **Still unknown until tried on the TV:** how often Sony's software rewrites the
  sound registers, and whether it minds a second device on the bus. Do the
  listen-only run (step 4) before writing anything.
- **The TV's I2C bus voltage and the sound chip's address pin are unknown.**
  The sketch finds the address itself. You must measure the bus voltage.

## Will it work? What could still stop it

| Risk | Status | How you'll find out |
|---|---|---|
| Wrong register map | **Resolved.** Matches the MSP 34x1G data sheet | — |
| Clash with Virtual Dolby | **Resolved.** The equaliser runs after the virtualiser | — |
| Registers can't be read back | **Resolved.** The data sheet says all DSP registers are readable | — |
| Settings lost after standby | **Handled.** The chip resets on power-up; the sketch rewrites | Log shows one rewrite per power-on |
| Sound chip on a different bus from IC004 | Open | Continuity check, step 2 |
| Wrong bus voltage for the board | Open | Meter, step 2 |
| Sony's software keeps rewriting the tone settings | Open | Listen-only, then live log (steps 4–5) |
| TV treats changes as a fault (error E10, resets) | Open | Steps 4–5 |
| Bus never quiet, or the TV's processor mishandles a clash | Open, low | Log shows `write failed`; IC004 backup covers the worst case |
| Spikes from tube arcing upset the board | Open, low | Short twisted wires; 100–330 Ω in series with SDA/SCL if needed |
| Works but helps too little (5 broad bands, small speakers, clipping limits) | Open | Listening; tune bands and `MAX_BAND` |
| Rear phono outputs uncorrected | Expected | Only the speakers and the headphone socket are corrected |

If the open risks rule this out, a DSP board between the sound chip and the
amplifier (C1207/C1210 on the A board) gives a closer 10-band match without
touching the bus.

## Switching it on and off

Each change is confirmed by the TV beeping through its speakers: **one beep =
on, two beeps = off.** The choice is saved on the board, so it survives
standby and power cuts.

- **Push-button (simplest).** A momentary button between D4 and GND, mounted
  where you can reach it, for example in a spare hole in the back cover.
  Each press toggles.
- **The TV remote (most convenient).** Hold one chosen button for 1.5 s. A
  short press does nothing, so the button still works normally. This needs
  one more wire, from the TV's remote-control line to D2 through a 10 kΩ
  resistor:
  1. The line is marked **SIRCS** on the schematic. It runs from the IR
     receiver on the front board (F2) to the A board, on connector CN405,
     pin 7. Confirm it with a meter or logic analyser: it idles high and
     flickers low while you press remote buttons. Check it is the same
     voltage as the bus.
  2. In listen-only mode (step 4), press the button you want to use. The
     log prints e.g. `remote: 12-bit code 0xA5`.
  3. Put that into the sketch (`IR_TOGGLE_CODE 0xA5`, `IR_TOGGLE_BITS 12`)
     and flash it again.
  Pick a button that is harmless to hold, such as a teletext colour key
  when you're not in teletext.
- **Beep loudness:** change `BEEP_VOLUME` (00–7F), or set it to 0 for no beep.
- **"Off" means the TV's normal sound.** Bass and treble come back flat. They
  return to your menu settings the next time you adjust them in the menu.

## Your bands

| Band | Below 120 Hz | 500 Hz | 1.5 kHz | 5 kHz | Above 10 kHz |
|---|---|---|---|---|---|
| Gain (dB) | −1 | −4.75 | +3 | +6 | +2.75 |

Method: the same half-gain rule as the PC presets, averaged over both ears and
capped at +12 dB. Everything is then lowered by 6 dB so the largest band is
+6 dB, and rounded to the chip's 1/8 dB step. The data sheet warns that band
boosts can clip inside the chip whenever boost plus volume comes to more than
0 dB. The 6 dB headroom is there for loud scenes, so you'll use a little more
volume than before. If loud scenes sound harsh at high volume, lower
`MAX_BAND`. These five bands are broad and overlap, so
treat the values as a starting point and adjust by ear. To change them, edit
`tools/msp_bands.py` (`MAX_BAND`, or the audiogram), run it and paste the
`EQ_DB` line into the sketch.

## Parts

- Arduino Pro Mini (ATmega328P), **5 V/16 MHz or 3.3 V/8 MHz to match the
  bus voltage** (step 2). Remove its power LED to save standby current.
- USB-serial adapter (FTDI or CP2102) to program it and read its messages.
- Thin wire, heat-shrink, a small plastic box or Kapton tape, and double-sided foam tape.
- A momentary push-button for on/off (D4), and a jumper or small switch for
  listen-only (D5).
- Optional, for the remote toggle: one more wire and a 10 kΩ resistor (D2).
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
sound processor sit on I2C (SDA/SCL). IC004 is the easiest place to connect.
On a standard 24Cxx memory chip, pin 4 is GND, pin 5 is SDA and pin 6 is SCL.
Check this against the part on your board.

**Then confirm the sound chip is on that same bus.** The TV's processor may
have more than one bus. With the set unplugged, check continuity from your
tap points to the sound chip (IC on the A board marked MSP3411G):

| MSP3411G pin | 64-pin DIP ("-PP") | 80-pin flat pack (PQFP) |
|---|---|---|
| I2C_DA (SDA) | 10 | 3 |
| I2C_CL (SCL) | 9 | 2 |
| ADR_SEL (address) | 6 | 79 |

Sony's part number `MSP3411G-PP` is most likely the 64-pin DIP. Count pins
on the chip itself to be sure. If SDA/SCL don't connect to IC004, tap at the
sound chip's pins instead.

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

1. Flash the sketch. Connect D5 to GND (listen-only).
2. Connect GND, SDA (A4) and SCL (A5) to the bus. Connect power as in step 3,
   and the USB-serial adapter for its messages (115200 baud).
3. Switch the TV on. You should see:
   `MSP answered at 0x40 (8-bit 0x80)`, followed by `read:` lines.
4. Change channels, switch inputs, change bass and treble in the menu, and go
   to standby and back. Note which registers the TV changes. `mode` is
   normally `0000` (bass/treble). The `bass` and `treble` values follow the
   menu.
5. If you wired the remote line, press the button you want for on/off and
   note the `remote:` code (see "Switching it on and off").

Stop and investigate if:

- **Nothing answers:** check the wiring and the bus voltage. The address may be
  something else; a logic analyser will show it.
- **The TV misbehaves while the board is connected:** for example it won't
  start, shows error E10 (sound processor) or loses picture settings. Disconnect
  the board.

### 5. Live run

1. Set the TV's own treble and bass to the middle. Dolby Virtual can stay on,
   because the equaliser works after it. Try it both ways: virtualisers can
   make speech less clear.
2. Remove the D5 jumper. Within about 2 s the sketch writes the equaliser.
   The LED goes solid and the log shows `equaliser written (#1)`.
3. Listen. Speech should sound clearer and brighter. Press the D4 button (or
   hold the remote button) to compare with and without.
4. Leave it running for an evening of normal use with the log open. A
   rewrite after each channel change or power-on is normal. A rewrite every
   2 s means the TV keeps fighting it; report back with the log.

### 6. Fit it

Wrap the board in heat-shrink or Kapton tape. Mount it with foam tape on the
low-voltage side of the A board, away from the flyback transformer, the tube
neck and the heatsinks. Keep the bus wires short and twisted together with the
ground wire. Mount the on/off button where you can reach it with the back
cover on.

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

- **After standby:** the chip resets every register to its default when it
  powers up, so the equaliser has to be written again each time the TV comes
  out of standby. The sketch does this automatically.

## Register reference (MSP 34x1G data sheet)

| What | Value |
|---|---|
| Device address (8-bit) | 80h / 84h / 88h, set by the ADR_SEL pin |
| DSP write | `addr 12h reg_hi reg_lo data_hi data_lo` |
| DSP read | `addr 13h reg_hi reg_lo`, repeated start, `addr+1`, read 2 bytes |
| Clock stretching | up to 1 ms, or 1.8 ms on an internal error |
| 0020h tone mode | high byte 00h = bass/treble, FFh = equaliser |
| 0021h–0025h EQ bands | high byte = dB × 8, signed (60h = +12, 08h = +1, F8h = −1, A0h = −12); one step ≈ 1/8 dB |
| Read-back | all DSP registers readable via subaddress 13h |
| Virtual Dolby | 0048h on/off, 0049h–004Bh settings; runs before the equaliser |
| 0002h bass / 0003h treble | same format; must be 0 while the equaliser is on |
