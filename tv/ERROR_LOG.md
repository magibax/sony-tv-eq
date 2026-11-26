# TV error log readings (FE-2 self diagnostic)

Read in standby with i+, 5, Vol−, TV. Watch E06, E07, E09, E10: if any goes
up after the Nano is connected, stop and disconnect it.

| When | E02 OCP | E03 OVP | E04 VSYNC | E05 IKR | E06 IIC | E07 NVM | E08 JUNGLE | E09 TUNER | E10 SOUNDP | E11 8V | Hours |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 2026-11-25, before any work | 4 | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 0 | 2 | 10368 h 5 min |
| 2026-11-26, after opening, measuring and reassembling (no Nano connected) | 4 | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 0 | 2 | (as reported: all unchanged) |

# IC004 (M24C08) leg voltages, TV on, 2026-11-26

Measured to tuner/SCART ground with a Fluke 101, as seen from the underside
in the service position (label "IC004" to the left of the chip):

- Top edge, left to right: 0, 0, 0, 0 V (address pins and GND)
- Bottom edge, left to right: 3.7, 3.7, 3.1, 3.1 V (VCC/WP steady; SDA/SCL
  read lower because the meter averages the bus traffic)

The bus runs at about 3.3–3.7 V, not 5 V. So: no 5 V CH341A clipped on in
circuit, and the 5 V Nano needs a level shifter (or a 3.3 V board).

Same four bottom-edge legs with the TV in standby (2026-11-26): all about
3.2 V. The bus rests at ~3.3 V and stays powered in standby, so the Nano must
be powered in standby too (C3), and it needs the level converter.
