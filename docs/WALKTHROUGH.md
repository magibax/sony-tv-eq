# Walkthrough: from the parts box to a corrected TV

This takes you from loose parts to a Sony KV-28LS35U whose speakers follow
your hearing curve. There are three stages:

| Stage | Where | What it proves | Time |
|---|---|---|---|
| **A. PC simulation** (optional) | This computer | The three sketches build and agree with each other | 5 min |
| **B. Bench test** | Breadboard, TV closed | The real code on real chips: the bus protocol, clashes with another master, the remote hold, beeps, standby | 1–2 h |
| **C. In the TV** | Inside the set | Your TV's bus, how Sony's software reacts, the sound | An evening, then a fitting session |

Do them in order. Stage B finds software problems while the TV is still
closed. Stage C then only has to answer questions about the TV itself.

## Contents

1. [What you need](#1-what-you-need)
2. [Safety](#2-safety)
3. [Set up the PC](#3-set-up-the-pc)
4. [Stage A: PC simulation](#4-stage-a-pc-simulation)
5. [Stage B: bench test](#5-stage-b-bench-test)
6. [Stage C: in the TV](#6-stage-c-in-the-tv)
7. [Tuning the sound](#7-tuning-the-sound)
8. [Troubleshooting](#8-troubleshooting)
9. [Removing it](#9-removing-it)

---

## 1. What you need

Everything except thin wire and tape is already in the Fancy Things Box or on
your bench.

### For the bench test

| Part | Use |
|---|---|
| Arduino Nano V3 clone (ATmega328P) | **Nano A**: the EQ board. This one goes into the TV later |
| A second Nano V3 clone | **Nano B**: stand-in for the sound chip (`bench/fake_msp`) |
| Arduino Mega 2560 clone | Stand-in for the TV's processor (`bench/fake_tv`). Any other 5 V Arduino works too |
| DS3231 clock module (ZS-042) | A third chip on the bus. It provides the bus pull-up resistors, and its 24C32 memory stands in for the TV's settings memory. **Take the coin cell out first** |
| Half-size breadboard and Dupont jumpers | Wiring |
| 10 kΩ resistor | Remote-control line, the same as in the TV |
| Tactile push-button | On/off button test |
| Active buzzer (optional) | Lets you hear the "TV beeps" on the bench |
| 2 mini-USB cables + the Mega's USB-B cable | Power and logs |

### For the TV

| Part | Use |
|---|---|
| Nano A (after the bench test) | The EQ board |
| CH341A programmer + SOIC-8 clip | Back up the TV's settings memory first |
| Multimeter | Bus voltage, power rails, continuity |
| 10 kΩ resistor, two 100–330 Ω resistors | Remote line; optional series resistors on the bus |
| 100 nF capacitor | Across the Nano's 5V and GND at the board |
| Yellow panel-mount push-button | On/off button in the back cover (optional if you use the remote) |
| Thin insulated wire, Kapton tape or a small plastic case, foam tape | Fitting |
| UV solder-mask syringe + UV LED | Optional: seals the solder joints on the TV board |
| Soldering iron, desoldering station | Wiring; removing IC004 if it has to be read on its own |
| A laptop running on battery | Programming and logs while the Nano is connected to the TV |

**Nice to have:** an 8-channel USB logic analyser (about £10) with PulseView.
It shows the bus and the remote line directly, which helps if anything goes
wrong. It's not in the box.

**Why a plain Nano and not a Maker Nano:** the Maker Nano has an LED and
buzzer on its I/O pins. They would load the TV's bus and remote lines.

**If the TV's bus turns out to be 3.3 V** (step C2): the 5 V Nano would only
just work. The service manual's block diagram shows a "+3.3V STBY" rail and a
"3.3V REG" on the A board, so this is a real possibility, not a remote one. Buy a 3.3 V/8 MHz Pro Mini (a few pounds) and a USB-serial adapter;
the sketch runs on it unchanged. The XIAO and Pico in the box are 3.3 V boards
too, but the sketch would need porting to them.

---

## 2. Safety

The bench test is all low voltage. Stage C is not.

- **The picture tube holds a dangerous charge** for a long time after the set
  is unplugged. Unplug it, then discharge the tube's anode (under the rubber
  cap on the tube) to the aquadag earth strap with an insulated probe
  before reaching in.
- **Part of the A board is at mains potential** when plugged in: the
  mains input, the bridge rectifier and the switch-mode transformer's
  primary side. Work only on the low-voltage side. Have the back off with
  the set plugged in only as long as a measurement needs.
- **Make every connection with the set unplugged.** Measure with it on;
  solder with it off.
- **Use a laptop on battery** while the Nano is connected to the TV by USB.
  A mains-earthed PC can make a ground loop through the TV's signal ground.
- **Never connect USB and the TV's 5 V wire at the same time.** USB is for
  testing; the TV's 5 V is for the finished fit.
- Check the ground you use is the isolated signal side: it should show
  continuity to the outer shell of a SCART or AV socket.

If you are unsure about any of this, have a TV technician fit the four
wires. You can still do stages A and B yourself.

---

## 3. Set up the PC

1. **Arduino IDE 2.** On Kubuntu, either the Flatpak
   (`flatpak install flathub cc.arduino.IDE2`) or the AppImage from
   arduino.cc.
2. **Serial port access.** Add yourself to the `dialout` group, then log out
   and in:

   ```bash
   sudo usermod -aG dialout $USER
   ```

3. **Stop brltty grabbing the Nanos.** The clones use a CH340 USB chip, which
   the braille-display service `brltty` claims on some Ubuntu releases:

   ```bash
   sudo apt remove brltty
   ```

4. **Board settings.**

   | Board | Tools → Board | Tools → Processor |
   |---|---|---|
   | Nano V3 clone | Arduino Nano | ATmega328P (Old Bootloader). If upload fails, try ATmega328P |
   | Mega 2560 clone | Arduino Mega or Mega 2560 | ATmega2560 |

5. **Which port is which.** Plug the boards in one at a time and note the new
   port each time (Tools → Port). Nanos show up as `/dev/ttyUSB0`,
   `/dev/ttyUSB1` and so on. The Mega shows up as `/dev/ttyACM0`, or as
   `/dev/ttyUSB…` if it has a CH340 chip. Label the cables.

6. **Three serial monitors.** Arduino IDE 2 has one Serial Monitor per
   window, so open each sketch in its own window (File → Open). Set every
   monitor to **115200 baud** and **Newline**. A terminal works too:

   ```bash
   picocom -b 115200 /dev/ttyUSB0
   ```

   Opening a serial monitor resets the board. That's normal.

---

## 4. Stage A: PC simulation

Optional, but it takes a minute and needs only `g++`:

```bash
tests/host_sim/run.sh
```

It builds the EQ sketch, the fake sound chip and the fake TV for the PC. It
connects them on a simulated bus and runs the same checks as the bench test.
The last line should read `ALL PASSED: 0 failure(s)` (28 checks).

What it does not cover: real bus timing, clock stretching and two masters
starting at once. Stage B covers those.

---

## 5. Stage B: bench test

### B1. Prepare the EQ sketch for the bench

The fake TV sends remote code `0xA5` (12 bits). In
`sony_tv_eq/sony_tv_eq.ino`, set:

```cpp
const uint32_t IR_TOGGLE_CODE = 0xA5;
const uint8_t  IR_TOGGLE_BITS = 12;
```

You will change these to your own remote's code in stage C.

### B2. Flash the three boards

| Board | Sketch |
|---|---|
| Nano A | `sony_tv_eq/sony_tv_eq.ino` |
| Nano B | `bench/fake_msp/fake_msp.ino` |
| Mega | `bench/fake_tv/fake_tv.ino` |

Flash each one **before** wiring them together.

### B3. Wire the bench

Unplug all USB cables while wiring.

![Bench wiring](bench-wiring.svg)

| From | To | Notes |
|---|---|---|
| GND of Nano A, Nano B, Mega, DS3231 | Breadboard ground rail | All grounds together |
| Nano A **A4**, Nano B **A4**, Mega **20**, DS3231 **SDA** | One breadboard row: **SDA** | |
| Nano A **A5**, Nano B **A5**, Mega **21**, DS3231 **SCL** | One breadboard row: **SCL** | |
| DS3231 **VCC** | Mega **5V** | Its on-board 4.7 kΩ resistors pull SDA and SCL up to 5 V |
| Mega **D7** | 10 kΩ → Nano A **D2** | Remote line, as in the TV |
| Nano A **D4** | Push-button → GND | On/off button |
| Nano A **D5** | Dupont wire → GND | Listen-only jumper. **Leave it off for now** |
| Nano B **D8** | Active buzzer + (− to GND) | Optional |

- **Coin cell out of the DS3231.** Its charging circuit can damage a
  non-rechargeable CR2032.
- **Don't link the boards' 5V pins together.** Each board is powered by its
  own USB cable; only the grounds are shared.
- **No DS3231?** Use two 4.7 kΩ resistors instead, from SDA to 5 V and from
  SCL to 5 V. The fake TV then reports
  `no memory chip at 0x57: EEPROM check skipped`, which is fine.

### B4. Power up and check each board

Plug in all three, open the three serial monitors, then press reset on Nano A
so it starts last.

| Monitor | You should see |
|---|---|
| Nano B (fake chip) | `fake_msp: bench stand-in for the MSP3411G at 0x40` and `TV on: chip answering` |
| Mega (fake TV) | `fake_tv: …`, then `EEPROM check ok (#1)` within a few seconds |
| Nano A (EQ) | `MSP answered at 0x40 (8-bit 0x80)`, `state -> SETTLING`, `read:` lines every 2 s, then after about 12–14 s `state -> RUNNING` and `equaliser written (#1)` |

At that point Nano A's LED goes solid, and Nano B prints eight writes ending
in `WR 0020 <- FF00  tone mode`. Type `s` in Nano B's monitor: the bands read
`-1.000 +… -4.750 +3.000 +6.000 +2.750 dB` and `warnings 0`.

### B5. Run the tests

Type each command in the monitor named, then press Enter.

| # | Do | In | Expect |
|---|---|---|---|
| 1 | `m` (TV menu change) | Mega | Nano B shows bass +3 dB and tone mode 0000. Within 2 s Nano A prints `equaliser written (#2)` and Nano B shows your bands again |
| 2 | `c` (channel change) | Nano B | A rewrite within 2 s |
| 3 | `o`, wait 5 s, `o` (standby and back) | Nano B | Nano A: `MSP stopped answering (TV off?)`, then after coming back `MSP answered…` and, about 12–14 s later, a rewrite |
| 4 | Fit the D5 jumper. `t` | Mega | Nano A: LED blinks fast; `remote: 12-bit code 0xA5` printed about 3 times |
| 5 | Still in listen-only: `c` | Nano B | Nano A shows `read:` lines marked `differs`, but writes **nothing** (Nano B prints no `WR` lines) |
| 6 | Remove the D5 jumper | — | A rewrite within 2 s |
| 7 | `h` (hold the remote button 2 s) | Mega | After about 1.5 s Nano A: `equaliser OFF (remote)`. Nano B: `WR 0020 <- 0000`, then `BEEP #1`, `BEEP #2` (the buzzer beeps twice). Nano A's LED goes off |
| 8 | `t` (short tap) | Mega | Nothing toggles |
| 9 | `x` (a different button, held) | Mega | Nothing toggles |
| 10 | `h` again | Mega | `equaliser ON (remote)`, one beep, your bands written |
| 11 | Press the push-button | — | Toggles, with two beeps for off and one for on |
| 12 | Switch it off with the button, then unplug Nano A and plug it back in | — | It starts with `equaliser is OFF`: the choice was remembered. Switch it back on |

### B6. The clash test (the important one)

This tests what worried us most: two masters on one bus.

1. In the Mega's monitor type `3` (near-miss traffic: the fake TV starts a
   transfer every 18–24 ms, right around the EQ board's 20 ms quiet
   window), then `f` (the fake TV rewrites the tone settings every 10 s).
2. Leave it running for **10 minutes**. During that time, do `h` a few times
   to check the remote still toggles.
3. Then type `s` in the Mega's and Nano B's monitors.

**Pass:**

- Mega: `EEPROM … 0 FAILED`. Retries are fine; they are clean, retried
  transfers.
- Nano B: `bad frames 0, warnings 0`.
- Nano A: one rewrite after each fight. An occasional
  `write failed, will retry` is fine.
- The remote hold still toggled every time.

**Fail:** any `EEPROM check FAILED`, any `BAD frame`, or a board that stops
responding. Stop there, save the three logs and report back. The TV must not
be connected until that is understood.

### B7. The busy-bus test

1. Mega: type `2` (heavy traffic: a transfer every 15 ms, so the bus is never
   quiet for 20 ms).
2. After about 2 s Nano A prints `MSP stopped answering (TV off?)` and keeps
   waiting.

This is the right behaviour: when it can't find a quiet moment, it backs off
rather than barging in. If the TV's own bus were this busy, the board would
simply do nothing.

3. Mega: type `1`. Nano A finds the chip again and rewrites about 12–14 s
   later. The Mega's EEPROM checks stay `ok` throughout.

### B8. Clock stretching (optional)

The real chip may hold the clock for up to 1 ms before answering a read.

1. In `bench/fake_msp/fake_msp.ino` set `STRETCH_US = 1000`, flash Nano B
   again, then repeat B4 and tests 1–3.
2. Everything should behave the same.

Set it back to 0 afterwards.

### B9. Bench test done

- Set `IR_TOGGLE_CODE` back to `0x000` and `IR_TOGGLE_BITS` back to `0` in
  the EQ sketch. You'll learn your real remote's code in the TV.
- Keep the logs from B6. If anything about the TV later looks odd, they show
  how the boards behaved when everything was known to be right.

---

## 6. Stage C: in the TV

### The TV's error log

The FE-2 chassis counts its own faults and keeps the counts in the settings
memory. Use this log to check that the Nano hasn't upset anything. It is the
"FE-2 Self Diagnostic Software" page of the service manual.

1. Switch the TV on at the main power switch and leave it in **standby**.
2. On the remote, press **i+** (on-screen display), **5**, **Vol−**, **TV**.
3. The error menu shows a count (0–255) for each code and the TV's working
   hours:

   | Code | Name | Meaning |
   |---|---|---|
   | E02 | OCP | Over-current protection |
   | E04 | VSYNC | No vertical sync |
   | E05 | IKR | IKR error at power-on |
   | **E06** | **IIC** | **Bus clock or data line held low at power-on** |
   | **E07** | **NVM** | **Settings memory (IC004) didn't answer at power-on** |
   | E08 | JUNGLE | Jungle controller |
   | **E09** | **TUNER** | **Tuner didn't answer at power-on** |
   | **E10** | **SOUNDP** | **Sound processor (the MSP3411G) error** |
   | E11 | 8V | Jungle controller 8 V error |

4. **Photograph or write down every count.** Pressing **80** on the remote
   clears them all, so only clear them after you've recorded them.

The four in bold are the ones the Nano could affect. Read the log:

- before the first connection (C5), to know what was there already;
- after the listen-only run (C5);
- after the live run (C7), and once after the final fit (C8).

If any of E06, E07, E09 or E10 has gone up since the last reading, stop and
disconnect the Nano.

The standby LED also flashes fault codes as they happen: count the flashes.
**6 flashes** means the bus lines were held low at power-on, which is what an
unpowered Nano on a live bus would do. 7, 9 and 10 flashes match E07, E09
and E10 above.

### C1. Back up the settings memory (IC004)

IC004 on the A board is the TV's settings EEPROM. It holds the factory
picture-geometry adjustments, which are tedious to redo. Save a copy before
anything else.

1. **Measure first.** With the TV on, measure IC004's pin 8 (supply) and
   pins 5 and 6 (SDA, SCL) to ground. The black CH341A puts 5 V on the data
   lines, so this decides how you read the chip:
   - **About 5 V:** use the clip as below.
   - **About 3.3 V:** don't clip a 5 V CH341A onto it. Read the chip out of
     circuit with the CH341A's 3.3 V modification, or use a 3.3 V
     programmer. Then follow the 3.3 V note in section 1 for the Nano too.

   Note the readings; C2 uses them.
2. Unplug the set and discharge the tube.
3. Find IC004 and note its exact marking (a 24Cxx-type I2C memory).
4. **Surface-mount (SOIC-8):** clip on the SOIC-8 clip (pin 1 to the red
   wire) with the CH341A unplugged from the PC, then plug it in.
   **Through-hole (DIP-8):** the clip won't fit. Either remove the chip with
   the desoldering station and read it in the CH341A's socket, or fit an
   8-pin socket while you're at it.
5. Read it **twice** and check the two files are identical. If reads
   differ, the clip is powering other chips on the board: read it out of
   circuit instead.
6. Keep the file somewhere safe, and a second copy somewhere else.

Most CH341A boards (the black ones) put 5 V on the data lines. That's fine
for a TV's 5 V memory chip, which is why step 1 measures first.

### C2. Find the bus and measure it

The TV's processor (IC001), the settings memory (IC004), the tuner and the
sound chip share the I2C bus. IC004 is the easiest place to connect. On a
standard 24Cxx, pin 4 = GND, pin 5 = SDA and pin 6 = SCL. Check this against
your chip's marking.

**Confirm the sound chip is on the same bus.** With the set unplugged, check
continuity from IC004's pins 5 and 6 to the sound chip (marked MSP3411G):

| MSP3411G pin | 64-pin DIP ("-PP") | 80-pin flat pack (PQFP) |
|---|---|---|
| I2C_DA (SDA) | 10 | 3 |
| I2C_CL (SCL) | 9 | 2 |
| ADR_SEL (address) | 6 | 79 |

Sony's `MSP3411G-PP` is most likely the 64-pin DIP. Count the pins on the
chip itself to be sure. If IC004's lines don't connect to it, tap at the
sound chip's own pins instead.

**Measure.** You did this at IC004 in C1. If you tap at the sound chip
instead, measure there too, with the TV **on**, before the Nano is ever
connected:

- **About 5 V:** the Nano is right. Carry on.
- **About 3.3 V:** stop. The service manual shows a 3.3 V standby rail and
  regulator, so this is a real possibility. See "If the TV's bus turns out
  to be 3.3 V" in section 1.

Then put the TV in **standby** and measure again. Note whether the bus stays
powered; C3 depends on it.

### C3. Choose the power source for later

The Nano must be powered whenever the bus is. An unpowered board on a live
bus drags it down through its input protection and could stop the TV
starting.

- **Bus dead in standby:** use the main 5 V rail, which switches with the
  TV. Find a 5 V point on the low-voltage side that reads 0 V in standby.
- **Bus alive in standby:** use the standby 5 V rail ("STBY 5V" on the
  schematic, running to the front board F2). Standby supplies are small;
  the Nano draws about 15–25 mA. Removing its power LED saves a few mA.

The TV's 5 V goes to the Nano's **5V pin**, not VIN (VIN needs about 7 V or
more). The sketch copes with either rail: it waits for the sound chip to
answer, then waits 10 s more before doing anything.

You only need to find the rail now. **Don't connect it until C8.** Until
then the Nano runs from the laptop's USB.

### C4. Wire the Nano for the listen-only run

Set unplugged. Keep the wires short, and twist SDA and SCL each with a ground
wire.

| Nano pin | Goes to | Notes |
|---|---|---|
| GND | IC004 pin 4 | Signal ground |
| A4 | IC004 pin 5 (SDA) | |
| A5 | IC004 pin 6 (SCL) | |
| D5 | GND, through a jumper | **Fitted = listen only.** Leave it fitted |
| D2 | Remote line, through 10 kΩ (C6) | Can wait until C6 |
| D4 | Push-button to GND | Optional |
| 5V | — | **Not yet.** USB powers it for now |

### C5. Listen-only run (writes nothing)

1. **Read the error log** (start of this section) and record the counts.
   Then unplug the set to connect the Nano as in C4.
2. Laptop on battery. Plug the Nano in by USB and open the Serial Monitor
   (115200).
3. Plug the TV in and switch it on. The log should show
   `MSP answered at 0x40 (8-bit 0x80)` (or 0x42/0x44), then `read:` lines.
4. Change channels, switch inputs, move bass and treble in the menu, and go
   to standby and back. Note which values change. `mode` is normally
   `0000`, and `bass`/`treble` follow the menu.
5. Watch the TV: it should behave exactly as normal.
6. Save the log.
7. Put the TV in standby and **read the error log again**. Compare it with
   step 1.

**Stop and disconnect** if:

- nothing answers (check the wiring, the bus voltage and the continuity from
  C2);
- the TV won't start, shows error E10 (sound processor) or loses picture
  settings;
- the standby LED flashes 6 times (bus held low at power-on);
- E06, E07, E09 or E10 in the error log went up.

What the log tells you:

- **Tone values change only when you touch the menu or change channel:** the
  ideal case.
- **They change every few seconds by themselves:** Sony's software refreshes
  them constantly. The EQ board would then rewrite constantly. Report back
  with the log before going live.

### C6. Learn your remote's code

1. Set unplugged. Find the line marked **SIRCS**: it runs from the IR
   receiver on the front board (F2) to the A board, at connector **CN405,
   pin 7**.
2. With the TV on, confirm it with the meter: it sits at about 5 V and dips
   while you press remote buttons. Check it idles at the same voltage as the
   bus.
3. Set unplugged again. Solder a wire from that pin, through a **10 kΩ**
   resistor (fitted at the TV end), to the Nano's **D2**.
4. Back in listen-only mode, press buttons on your remote. Each prints a line
   like `remote: 12-bit code 0xA5`.
5. Choose a button:
   - **Best:** a key your remote has that this TV ignores. Third-party
     remotes often have spare keys that still send Sony codes. If nothing
     happens on screen when you press it, it's ideal.
   - **Next best:** a teletext colour key, used outside teletext.
   - **Avoid** volume, channel, power and number keys.
6. **Hold** the key and watch the log. The same code should repeat steadily
   for as long as you hold it; the hold timer counts those repeats.
7. Put the code and bit count into the sketch, then flash it again:

   ```cpp
   const uint32_t IR_TOGGLE_CODE = 0xA5;   // your code
   const uint8_t  IR_TOGGLE_BITS = 12;     // 12, 15 or 20, as printed
   ```

**With a third-party remote:**

- **It must repeat while held.** If holding a key prints only one code,
  hold-to-toggle can't work with that key. Try another key, or use the
  push-button.
- **Its code set can change.** If the remote is reprogrammed, or loses its
  setting when the batteries are changed, the key may send a different code.
  If the toggle stops working, check the log again.

### C7. Live run

1. Set the TV's own bass and treble to the middle. Dolby Virtual can stay
   on, because the equaliser comes after it in the chip. Try it both ways,
   since virtualisers can blur speech.
2. Remove the D5 jumper. Within about 2 s the log shows
   `equaliser written (#1)` and the Nano's LED goes solid.
3. Listen to speech-heavy programmes. Hold the remote button to compare: one
   beep means the correction is on, two beeps mean it's off.
4. Leave it running for an evening with the log open:
   - **One rewrite after each channel change or power-on** is normal.
   - **A rewrite every 2 seconds** means Sony's software keeps fighting it.
     Stop and look at the log.
   - **An occasional `write failed, will retry`** is normal.
   - **Picture settings unchanged and no E10:** good.
5. Read the error log again. E06, E07, E09 and E10 should be where they
   were after C5.

### C8. Fit it

1. Unplug the set and discharge the tube.
2. **Unplug the USB cable for good.** Connect the Nano's **5V** pin to the
   rail chosen in C3, with a 100 nF capacitor from 5V to GND at the Nano.
3. Optionally desolder the Nano's power LED (saves a few mA on a standby
   rail).
4. Optional: seal the solder joints on the TV board with a thin coat of the
   UV solder mask, then cure it with a UV LED for a minute or two. Keep the
   mask off the chip legs you might need to rework.
5. Wrap the Nano in Kapton tape, or put it in a small plastic case. Fix it
   with foam tape on the **low-voltage side** of the A board, away from the
   flyback transformer, the tube neck and the heatsinks.
6. Keep the bus wires short and twisted with ground. If arcing ever upsets
   the board (it stops working or behaves oddly after a crackle from the
   tube), add 100–330 Ω in series with SDA and SCL at the Nano.
7. If you fitted the push-button, mount it through a hole in the back
   cover.
8. Reassemble. Switch on and wait about 15 s. Then check the remote hold
   gives one or two beeps, and that the sound changes.
9. After a day or two of normal use, read the error log once more.

---

## 7. Tuning the sound

The five bands are broad and overlap, so the starting values are a first
guess:

| Band | Below 120 Hz | 500 Hz | 1.5 kHz | 5 kHz | Above 10 kHz |
|---|---|---|---|---|---|
| Gain (dB) | −1 | −4.75 | +3 | +6 | +2.75 |

- **To change them,** edit `tools/msp_bands.py` (the audiogram, or
  `MAX_BAND`), run it, and paste the `EQ_DB` line it prints into the sketch.
  You can also edit `EQ_DB` directly, in steps of 0.125 dB.
- **Harsh or distorted when loud:** lower `MAX_BAND`. The chip can clip
  whenever a band's boost plus the volume comes to more than 0 dB.
- **Speech still muffled:** raise the 5 kHz band a little, or lower the 500
  Hz band further.
- **Beep too quiet or too loud:** change `BEEP_VOLUME` (00–7F); 0 = silent.

After each change, flash the Nano by USB with the TV's 5 V wire
**disconnected**, or run it on the bench first.

---

## 8. Troubleshooting

| Symptom | Likely cause | What to do |
|---|---|---|
| Upload fails | Wrong processor setting, or `brltty` | Try the other ATmega328P processor setting; remove `brltty`; check `dialout` |
| Bench: Nano A never prints `MSP answered` | SDA/SCL swapped, no pull-ups, or Nano B not running | Check A4/A5, the DS3231's VCC, Nano B's monitor |
| Bench: `EEPROM check FAILED` | A corrupted transfer on the bus | Stop. Save the logs and report back before going near the TV |
| Bench: hold doesn't toggle | Code not set to 0xA5/12, or the 10 kΩ / D7–D2 wire is missing | See B1 and B3 |
| TV: no `MSP answered` | Wrong tap point, bus not shared with the sound chip, or another address | Recheck continuity to the MSP3411G (C2); tap at the chip instead; a logic analyser shows the address |
| TV won't start, shows E10, or the standby LED flashes 6 times | The Nano loads the bus, or the TV dislikes a second device | Disconnect at once. Read the error log (start of section 6). Check the Nano is powered whenever the bus is |
| E06, E07, E09 or E10 count went up | The bus was disturbed at power-on | Disconnect. Record the counts before clearing them with **80**, and report back with the Nano log |
| Picture settings lost | Settings memory disturbed | Restore IC004 from the C1 backup with the CH341A |
| A rewrite every 2 s | Sony's software keeps resetting the tone settings | Send the log; the sketch may need to keep out of the TV's way differently |
| `write failed` now and then | The TV's processor talked at the same moment | Normal if occasional; it retries next cycle |
| No remote codes printed | Wrong line, missing 10 kΩ, or a non-Sony protocol | Check CN405 pin 7 dips when keys are pressed |
| Hold doesn't toggle | Remote doesn't repeat, or wrong code/bit count | Watch the log while holding (C6) |
| No beep | `BEEP_VOLUME` too low, or the TV muted | Raise `BEEP_VOLUME` |
| Works, but helps too little | 5 broad bands and small speakers | Tune by ear (section 7). Fallbacks: route the TV's audio through the PC's EasyEffects presets, or fit a 10-band DSP board between the sound chip and the amplifier (C1207/C1210) |

The rear phono outputs are never corrected; only the speakers and the
headphone socket are.

---

## 9. Removing it

Unplug the set, discharge the tube, and unsolder the wires. The sound chip
resets every register when it powers up, so the TV is back to normal at the
next switch-on. Nothing is stored in the TV itself.
