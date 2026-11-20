#!/usr/bin/env python3
"""Turn the audiogram into the five MSP3411G equaliser band gains.

Same method as docs/make_presets.py (the EasyEffects / Equalizer APO presets):
  boost(f) = threshold(f) / 2 - 7.5 dB   (half-gain rule, common offset)
  speakers: both ears averaged, boost capped at +12 dB
  below 250 Hz / above 8 kHz: hold the nearest measured value
Then, for the TV:
  * the curve is sampled at the MSP band centres (log-frequency interpolation)
  * all bands are shifted down so the largest is MAX_BAND dB, which leaves
    headroom inside the sound chip; turn the TV volume up to make it back
  * rounded to the chip's 1/8 dB step and clamped to -12..+12 dB

Prints the line to paste into sony_tv_eq.ino. Standard library only.
"""
import math

FREQS = [250, 500, 1000, 2000, 3000, 4000, 6000, 8000]
LEFT  = [25, 20, 30, 35, 30, 45, 45, 35]     # dB HL, from the audiogram
RIGHT = [25, 15, 30, 35, 35, 40, 50, 30]
OFFSET = 7.5
SPEAKER_CAP = 12.0
MAX_BAND = 6.0       # dB; largest band after the shift

# Band 1 is a shelf "below 120 Hz" and band 5 a shelf "above 10 kHz".
BANDS = [("<120 Hz", 120), ("500 Hz", 500), ("1.5 kHz", 1500),
         ("5 kHz", 5000), (">10 kHz", 10000)]

def threshold_at(f, thr):
    if f <= FREQS[0]:
        return thr[0]
    if f >= FREQS[-1]:
        return thr[-1]
    for (f0, t0), (f1, t1) in zip(zip(FREQS, thr), zip(FREQS[1:], thr[1:])):
        if f0 <= f <= f1:
            x = math.log(f / f0) / math.log(f1 / f0)
            return t0 + x * (t1 - t0)

def main():
    avg = [(l + r) / 2 for l, r in zip(LEFT, RIGHT)]
    raw = [min(threshold_at(f, avg) / 2 - OFFSET, SPEAKER_CAP) for _, f in BANDS]
    shift = MAX_BAND - max(raw)
    # The chip takes 1/8 dB steps (one register LSB).
    final = [max(-12.0, min(12.0, round((g + shift) * 8) / 8)) for g in raw]

    print("%-9s %8s %8s %7s %6s" % ("band", "thresh", "boost", "set", "byte"))
    for (name, f), g, s in zip(BANDS, raw, final):
        print("%-9s %7.1f  %+7.2f  %+7.3f   %02X" %
              (name, threshold_at(f, avg), g, s, int(round(s * 8)) & 0xFF))
    print("\nshift applied: %+.2f dB" % shift)
    print("\nconst float EQ_DB[5]   = { %s };" %
          ", ".join("%g" % s for s in final))

if __name__ == "__main__":
    main()
