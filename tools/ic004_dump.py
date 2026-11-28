#!/usr/bin/env python3
"""Turn an ic004_read serial log into .bin files and check the reads match.

    tools/ic004_dump.py logs/ic004.log tv/ic004/2026-11-29

Writes <prefix>_read1.bin, <prefix>_read2.bin, ... (one per complete read in
the log), checks each against the CRC32 the Nano printed, and says whether
every read is identical. Exit code 0 only if there are at least two complete
reads, every CRC matches and all reads are the same.

Standard library only.
"""
import re, sys, zlib

SIZE, CHUNK = 1024, 16
LINE = re.compile(r"@([0-9A-F]{3})((?: [0-9A-F]{2}){16})\s*$")
CRC = re.compile(r"crc32 ([0-9A-F]{8}) bytes (\d+)")


def parse(path):
    reads, cur = [], None
    for raw in open(path, errors="replace"):
        if "begin read" in raw:
            cur = {"rows": {}, "target": raw.split("begin read", 1)[1].strip()}
            continue
        if cur is None:
            continue
        m = LINE.search(raw)
        if m:
            cur["rows"][int(m.group(1), 16)] = bytes.fromhex(m.group(2))
            continue
        if "FAILED" in raw:
            print("incomplete read in log:", raw.strip())
            cur = None
            continue
        m = CRC.search(raw)
        if m:
            cur["crc"] = int(m.group(1), 16)
            reads.append(cur)
            cur = None
    return reads


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    log, prefix = sys.argv[1], sys.argv[2]
    good = []
    for n, r in enumerate(parse(log), 1):
        missing = [a for a in range(0, SIZE, CHUNK) if a not in r["rows"]]
        if missing:
            print(f"read {n}: missing rows from 0x{missing[0]:03X}, skipped")
            continue
        data = b"".join(r["rows"][a] for a in range(0, SIZE, CHUNK))
        crc = zlib.crc32(data)
        if crc != r["crc"]:
            print(f"read {n}: CRC mismatch (log {r['crc']:08X}, data {crc:08X}), skipped")
            continue
        path = f"{prefix}_read{n}.bin"
        open(path, "wb").write(data)
        good.append(data)
        print(f"read {n}: OK  crc32 {crc:08X}  {r['target']}  -> {path}")
    if len(good) < 2:
        print("need at least two complete reads")
        return 1
    if any(d != good[0] for d in good[1:]):
        print("READS DIFFER: do not trust this backup yet")
        return 1
    blank = all(b == 0xFF for b in good[0]) or all(b == 0 for b in good[0])
    print(f"all {len(good)} reads identical" + ("  (but the chip reads blank!)" if blank else ""))
    return 1 if blank else 0


if __name__ == "__main__":
    sys.exit(main())
