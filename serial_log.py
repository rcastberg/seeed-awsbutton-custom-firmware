"""Passively log the button's serial output to build/serial.log. Sends nothing to the board.

Usage: python3 serial_log.py <hours>   (needs pyserial)
"""
import sys
import time
from pathlib import Path

import serial

BUILD = Path(__file__).resolve().parent / 'build'
BUILD.mkdir(exist_ok=True)
end = time.time() + float(sys.argv[1]) * 3600

with open(BUILD / 'serial.log', 'a', buffering=1) as log, \
        serial.Serial('/dev/ttyUSB0', 115200, timeout=0.5, exclusive=True) as port:
    log.write(f'=== logging from {time.strftime("%F %T")}\n')
    line = ''
    while time.time() < end:
        for b in port.read(port.in_waiting or 1):
            if b == 10:
                log.write(f'{time.strftime("%F %T")}  {line}\n')
                if 'woke by' in line or 'report ' in line or 'MQTT connect' in line:
                    print(time.strftime('%T'), line, flush=True)
                line = ''
            elif 32 <= b < 127:
                line += chr(b)
    log.write(f'=== logging ended {time.strftime("%F %T")}\n')
