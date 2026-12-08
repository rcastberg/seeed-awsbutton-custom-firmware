"""Wait for download mode, install a sketch, then log the serial output to build/flash.log.

Usage: python3 flash_watch.py <sketch name>   (needs pyserial)
"""
import subprocess
import sys
import time
from pathlib import Path

import serial

REPO = Path(__file__).resolve().parent
(REPO / 'build').mkdir(exist_ok=True)
PORT = '/dev/ttyUSB0'
log = open(REPO / 'build' / 'flash.log', 'a', buffering=1)


def say(msg):
    log.write(f'\n=== {time.strftime("%H:%M:%S")} {msg}\n')
    print(msg, flush=True)


say('WAITING: put the board into download mode now')
tail = b''
with serial.Serial(PORT, 115200, timeout=0.2, exclusive=True) as s:
    s.reset_input_buffer()
    end = time.time() + 3600
    # only the banner of a real reset counts: a loader left over from a failed attempt also sends NAKs (0x15)
    while b'Flash Download Start' not in tail:
        if time.time() > end:
            say('gave up: download mode never seen, nothing was written')
            sys.exit(1)
        tail = (tail + s.read(s.in_waiting or 1))[-64:]
say('download mode seen. Release TX from GND. Flashing starts in 5 s, do not touch')
time.sleep(5)

code = subprocess.call(
    [str(REPO / 'flash.sh'), 'install', sys.argv[1]],
    stdout=log, stderr=subprocess.STDOUT,
)
if code != 0:
    say(f'FLASH FAILED (exit {code})')
    sys.exit(1)

say('FLASH OK. Now power-cycle the board (or tap EN). Board output follows')
with serial.Serial(PORT, 115200, timeout=0.2, exclusive=True) as s:
    s.reset_input_buffer()
    end = time.time() + 2400
    line = ''
    while time.time() < end:
        for b in s.read(s.in_waiting or 1):
            if b == 10:
                log.write(f'{time.strftime("%H:%M:%S")}  {line}\n')
                line = ''
            elif 32 <= b < 127:
                line += chr(b)
        log.flush()
say('log capture ended')
