# Bench test, 2026-11-25

Run on Darryl's Linux desktop with arduino-cli 1.1.1 (arduino:avr 1.8.8):
Nano A = sony_tv_eq (IR_TOGGLE_CODE 0xA5 / 12 bits for the bench),
Nano B = bench/fake_msp, Mega = bench/fake_tv, DS3231 memory at 0x57.
Logs captured with tools/serlog.py; `~~~` lines mark each test.

| Test | Result |
|---|---|
| Stage A PC simulation | ALL PASSED, 0 failures |
| B4 power-up | Pass: MSP found at 0x40, RUNNING, equaliser written, bands match, warnings 0 |
| B5 1–3 (menu change, channel change, standby) | Pass: rewrite within 2 s; after standby, rewrite about 14 s later |
| B5 4–6 (listen-only) | Pass: code 0xA5 printed 3 times, nothing written, rewrite after jumper removed |
| B5 7–10 (remote hold, tap, other key) | Pass: hold toggles with 2/1 beeps, tap and other key ignored |
| B5 11–12 (button, remembered state) | Pass: button toggles; came back "equaliser is OFF" after unplugging |
| B6 clash test, 10 min, traffic 3 + fight | **Pass**: Mega EEPROM 0 FAILED, 0 retries; Nano B bad frames 0, warnings 0; all 4 remote holds toggled; 10 "write failed, will retry" on Nano A, each followed by a rewrite |
| B7 busy bus | Pass: Nano A backed off on traffic 2 and resumed on traffic 1; EEPROM stayed ok |
| B8 clock stretching | Not run (optional) |

Notes:
- The Mega's general bus counter showed 4 failed transfers over the whole
  session (1 while Nano A was being replugged, 3 during B6). These are
  clean failures of its filler traffic, not data corruption: every EEPROM
  read-back matched.
- Early in the session the two Nanos were on swapped USB sockets, so the EQ
  sketch was on the board without the D2/D4 wires and the remote did
  nothing. Reflashing the two Nanos the other way round fixed it; those
  logs are not kept here.
- B9: the source keeps IR_TOGGLE_CODE 0x000 / 0 bits; set the real remote's
  code in stage C6.

bench-photo.webp: the bench as wired for this run (after the Nano swap).
