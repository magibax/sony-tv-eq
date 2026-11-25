#!/usr/bin/env python3
"""Log a board's serial output to a file and pass typed commands to it.

    tools/serlog.py /dev/ttyUSB0 logs/nano_a.log

Every line is timestamped. Anything written to <log>.in (a named pipe this
script creates) is sent to the board, so another terminal can do:

    echo m > logs/mega.log.in

Standard library only (no pyserial). Opening the port resets the board.
"""
import os, sys, termios, time, select

port, logpath = sys.argv[1], sys.argv[2]
fifo = logpath + ".in"
if not os.path.exists(fifo):
    os.mkfifo(fifo)

fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
attrs = termios.tcgetattr(fd)
attrs[0] = 0                                   # iflag
attrs[1] = 0                                   # oflag
attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL | termios.HUPCL
attrs[3] = 0                                   # lflag
attrs[4] = attrs[5] = termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, attrs)

fin = os.open(fifo, os.O_RDWR | os.O_NONBLOCK)  # RDWR keeps it open with no writer
log = open(logpath, "a", buffering=1)
log.write(f"--- {time.strftime('%Y-%m-%d %H:%M:%S')} opened {port}\n")
buf = b""
while True:
    r, _, _ = select.select([fd, fin], [], [], 1.0)
    if fd in r:
        try:
            buf += os.read(fd, 4096)
        except BlockingIOError:
            pass
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            t = time.strftime("%H:%M:%S") + f".{int(time.time()*1000)%1000:03d}"
            log.write(f"{t} {line.decode(errors='replace').rstrip()}\n")
    if fin in r:
        cmd = os.read(fin, 4096)
        if cmd:
            os.write(fd, cmd if cmd.endswith(b"\n") else cmd + b"\n")
            log.write(f"{time.strftime('%H:%M:%S')} >>> {cmd.decode(errors='replace').strip()}\n")
