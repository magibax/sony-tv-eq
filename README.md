# Sony KV-28LS35U hearing EQ (MSP3411G equaliser holder)

A small Arduino board inside the TV that switches on the 5-band graphic
equaliser built into the TV's sound processor and keeps it set to your hearing
curve. No audio wires are cut. The correction applies to the TV speakers,
the headphone socket and every input, and the remote's volume works as before.

**Start here: [docs/WALKTHROUGH.md](docs/WALKTHROUGH.md)**, the full
build guide from the parts box to the fitted board, with a bench test before
the TV is opened.

| File | What it is |
|---|---|
| `sony_tv_eq/sony_tv_eq.ino` | The Arduino sketch for the board in the TV |
| `docs/WALKTHROUGH.md` | Step-by-step guide: PC simulation, bench test, fitting |
| `bench/fake_msp/fake_msp.ino` | Bench stand-in for the TV's sound chip (a second Nano) |
| `bench/fake_tv/fake_tv.ino` | Bench stand-in for the TV's processor (the Mega): bus traffic, settings-memory checks, menu changes, remote frames |
| `tests/host_sim/run.sh` | Runs all three sketches together on a PC (needs only `g++`) |
| `tools/msp_bands.py` | Turns the audiogram into the five band gains (standard library only) |
| `tools/serlog.py` | Logs a board's serial output with timestamps and passes commands to it (standard library only) |
| `tools/run_b6.sh` | Runs the 10-minute bench clash test (B6) unattended |
| `tools/ic004_read/ic004_read.ino` | Read-only backup of the TV's settings memory (IC004) through the level converter |
| `tools/ic004_dump.py` | Turns the backup log into `.bin` files and checks the two reads match (standard library only) |
| `bench/results/2026-11-25/` | Bench test logs, results and a photo of the wiring |
| `tv/ERROR_LOG.md` | The TV's error-log readings and bus voltage measurements |

## Progress

| Date | Step | Result |
|---|---|---|
| 2026-11-25 | Stage A, PC simulation | All 28 checks pass |
| 2026-11-25 | Stage B, bench test (B4–B7) | **Passed** on real hardware. 10-minute clash test: 0 corrupted settings-memory transfers, 0 bad frames, the remote toggled every time. See `bench/results/2026-11-25/RESULTS.md` |
| 2026-11-25 | TV error log before any work | E06/E07/E10 = 0, E09 = 1 (`tv/ERROR_LOG.md`) |
| 2026-11-26 | Opened the TV, found the chips | Sound chip: MSP 3411G, IC201, 64-pin DIP. Settings memory: IC004, M24C08 (SOIC-8), on the **underside** of the A board below the audio amplifier, reachable through a window in the chassis frame in the service position |
| 2026-11-26 | C1: measured IC004 | **The bus is 3.3 V, not 5 V**, and stays powered in standby (TV on: 3.7 V supply, 3.1 V average on the busy data lines; standby: 3.2 V on all four). Error log unchanged afterwards |
| 2026-11-29 (planned) | C1: IC004 backup | Parts arrive. Solder a BSS138 converter, rehearse on the bench, meter-check the logic analyser's inputs, then read IC004 twice through the Nano and converter with `tools/ic004_read` (read-only). Walkthrough C1a–C1d |

## Test status: read this first

- **Bench test passed on real hardware (2026-11-25).** All three sketches
  build with arduino-cli (arduino:avr 1.8.8) and ran on two Nano clones and a
  Mega. Every B4–B7 check passed, including the 10-minute clash test (B6):
  the fake TV's settings-memory checks never failed, the fake sound chip saw
  no bad frames, and the remote hold toggled every time. Clock stretching
  (B8) was not run. The PC simulation (`tests/host_sim/run.sh`, 28 checks)
  also passes.
- **Found by the simulation and fixed:** the remote hold was timed in the
  main loop, which pauses while it waits for a quiet bus. A busy bus could
  make a hold restart and miss its toggle. The hold is now timed in the
  remote's interrupt.
- **Register details are checked against the MSP 34x1G data sheet** (Micronas,
  the family the TV's MSP3411G belongs to). Addresses, the bus protocol, the
  tone-mode switch, the band registers and their format all match the sketch.
  The equaliser sits after the Virtual Dolby virtualiser in the chip's
  loudspeaker chain, so the two can run together.
- **Still unknown until tried on the TV:** how often Sony's software rewrites the
  sound registers, and whether it minds a second device on the bus. Do the
  listen-only run (walkthrough C5) before writing anything.
- **The TV's I2C bus is 3.3 V** (measured at IC004, 2026-11-26). The 5 V
  Nano must not connect to it directly: it goes through a BSS138 level
  converter. The sound chip's address pin is still unknown; the sketch finds
  the address itself.

## Will it work? What could still stop it

| Risk | Status | How you'll find out |
|---|---|---|
| Wrong register map | **Resolved.** Matches the MSP 34x1G data sheet | — |
| Clash with Virtual Dolby | **Resolved.** The equaliser runs after the virtualiser | — |
| Registers can't be read back | **Resolved.** The data sheet says all DSP registers are readable | — |
| Settings lost after standby | **Handled.** The chip resets on power-up; the sketch rewrites | Log shows one rewrite per power-on |
| Sound chip on a different bus from IC004 | Open | Continuity check, walkthrough C2 |
| Wrong bus voltage for the board | **Measured: 3.3 V**, powered in standby. Handled with a BSS138 level converter between the Nano and the bus | — |
| Sony's software keeps rewriting the tone settings | Open | Listen-only, then live log (walkthrough C5, C7) |
| TV treats changes as a fault (error E10, resets) | Open | E10 = SOUNDP in the service error log; read the log before and after each run (walkthrough section 6, C5, C7) |
| Bus never quiet, or the TV's processor mishandles a clash | Bench: **passed** (B6–B7). TV: open, low | Log shows `write failed`; IC004 backup covers the worst case |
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
  short press does nothing, so the button still works normally. The hold is
  timed from the remote's own repeats, so it works even while the board is
  busy on the bus. This needs one more wire, from the TV's remote-control
  line to D2 through a 10 kΩ resistor:
  1. The line is marked **SIRCS** on the schematic. It runs from the IR
     receiver on the front board (F2) to the A board, on connector CN405,
     pin 7. Confirm it with a meter or logic analyser: it idles high and
     flickers low while you press remote buttons. Check it is the same
     voltage as the bus.
  2. In listen-only mode (walkthrough C6), press the button you want to use. The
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

All from the parts box apart from thin wire and tape; the walkthrough has
the full list.

- **Arduino Nano V3 clone** (ATmega328P, 5 V) for the TV. Its USB socket
  replaces a separate USB-serial adapter.
- **4-channel BSS138 bidirectional level converter**, because this TV's bus
  is 3.3 V: HV side to the Nano's 5 V, LV side to the TV's 3.3 V (IC004's
  supply pin), channels for SDA, SCL and the remote line.
- For the bench test: a second Nano, the Mega 2560 and the DS3231 module.
- SOIC-8 clip, to tap IC004's pins. The black CH341A puts 5 V on the data
  lines, so it is **not** used on this TV's 3.3 V memory chip in circuit.
- A push-button for on/off (D4), a jumper for listen-only (D5), and a 10 kΩ
  resistor for the remote line (D2).
- Recommended: a cheap 8-channel USB logic analyser and PulseView.

## Safety

The picture tube keeps a dangerous high-voltage charge after the set is
unplugged, and part of the A board (the power supply primary) is at mains
potential when plugged in. Unplug the set and discharge the tube's anode
before reaching in. Use a laptop on battery while the Nano is connected to
the TV by USB, and never connect USB and the TV's 5 V at the same time. If you
are not sure how to do this safely, have a TV technician fit the wires.

## Steps (in brief)

The [walkthrough](docs/WALKTHROUGH.md) has each step in full.

1. **PC simulation** (optional): `tests/host_sim/run.sh`.
2. **Bench test**: Nano A runs this sketch, Nano B pretends to be the sound
   chip, the Mega pretends to be the TV. Covers bus clashes, a busy bus,
   clock stretching, standby, the remote hold and the button.
3. **Measure the bus at IC004** (done: 3.3 V, powered in standby), then
   **back up IC004** (the TV's settings memory): solder the level converter,
   rehearse on the bench, then read IC004 twice with the Nano running
   `tools/ic004_read` through the converter, TV in standby. Not with the
   black CH341A: it drives 5 V onto the bus. Power rule: Nano's USB in
   before the TV's plug; TV's plug out before the Nano's USB.
4. **Check the sound chip shares the bus**: continuity from IC004 to the
   MSP3411G's SDA/SCL pins (IC201 pins 10 and 9).
5. **Listen-only run**, with the TV's error log read before and after
   (standby, then i+ 5 Vol− TV on the remote; 80 clears it) (D5 jumper fitted, USB power from a laptop on
   battery): the board reads and prints, writes nothing.
6. **Learn the remote code** on the SIRCS line (CN405 pin 7, through 10 kΩ to
   D2).
7. **Live run**: remove the jumper, listen, watch the log for an evening.
8. **Fit it**: USB off, the TV's standby 5 V to the Nano's 5V pin (the bus
   stays up in standby, so the Nano must too), insulate and mount on the
   low-voltage side.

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
  IC004 backup (walkthrough C1) covers the rest.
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
