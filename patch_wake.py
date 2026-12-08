"""Fix the wake settings of the Arduino PA14 low-power image to match the stock firmware.

1. Wake pin 2 (PA14) is set to polarity 1 (high); the button pulls low.
2. The AON timer is disabled as a wake event in both wake tables, so timed wake-ups never happen.
Patches three bytes in a built km0_km4_image2.bin, and only if the image starts with that exact KM0 image.
"""
import struct
import sys

image_path, km0_path = sys.argv[1], sys.argv[2]
ENTRY = 0x1989C  # wake pin 2: (pinmux, enabled, polarity), three little-endian words

image = bytearray(open(image_path, 'rb').read())
km0 = open(km0_path, 'rb').read()
if not image.startswith(km0):
    print('wake patch: sketch does not use the PA14 wake image, left unchanged')
    sys.exit(0)
if struct.unpack_from('<III', image, ENTRY) != (0, 1, 1):
    sys.exit('wake patch: unexpected table contents (core updated?), refusing to patch')
# "AON timer" rows (event bit 0x02, enabled) of the sleep and deep sleep wake tables
TIMER_ROWS = (0x19544, 0x19724)
for row in TIMER_ROWS:
    if struct.unpack_from('<II', image, row) != (0x02, 0):
        sys.exit('wake patch: unexpected timer row (core updated?), refusing to patch')
struct.pack_into('<I', image, ENTRY + 8, 0)
for row in TIMER_ROWS:
    struct.pack_into('<I', image, row + 4, 1)
open(image_path, 'wb').write(image)
print('wake patch: PA14 wakes on low, timer wake enabled')
