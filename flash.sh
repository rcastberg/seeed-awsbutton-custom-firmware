#!/bin/bash
# Flash over UART. The board must be in download mode first (see README.md).
#   ./flash.sh install button         write our image, keep the stock bootloaders
#   ./flash.sh restore                put the stock firmware back
# Needs your own full 4 MB backup of the stock firmware: stock-1.bin here or one folder up, or set STOCK.
set -euo pipefail
repo=$(cd "$(dirname "$0")" && pwd)

port=${PORT:-/dev/ttyUSB0}
stock=${STOCK:-$repo/stock-1.bin}
[ -f "$stock" ] || stock=${STOCK:-$repo/../stock-1.bin}
ltchiptool=${LTCHIPTOOL:-$repo/../venv/bin/ltchiptool}
[ -x "$ltchiptool" ] || ltchiptool=${LTCHIPTOOL:-ltchiptool}
slot1=0x6000
slot2=0x206000
trial=0x303000 # "new firmware on trial" note, must not survive a serial flash

write() { # file flash_offset [skip length]
    local extra=()
    [ $# -gt 2 ] && extra=(-S "$3" -l "$4")
    "$ltchiptool" flash write "$1" -f realtek-ambd -s "$2" "${extra[@]}" -d "$port" -b 115200
}

if fuser "$port" >/dev/null 2>&1; then
    echo "$port is in use (picocom?). Close it first." >&2
    exit 1
fi
if [ ! -f "$stock" ] || [ "$(stat -c %s "$stock")" -ne $((0x400000)) ]; then
    echo "no 4 MB stock backup found, not touching the chip (see README.md)" >&2
    exit 1
fi

case ${1:-} in
install)
    image=$repo/build/${2:?usage: flash.sh install <sketch name>}/km0_km4_image2.bin
    size=$(stat -c %s "$image")
    [ "$size" -le $((0x100000)) ] || { echo "image too large for slot 1" >&2; exit 1; }
    # order matters: until slot 2 is blanked the stock firmware still boots
    write "$image" $slot1
    blank=$(mktemp)
    trap 'rm -f "$blank"' EXIT
    head -c 4096 /dev/zero | tr '\0' '\377' >"$blank"
    write "$blank" $slot2
    write "$blank" $trial
    echo "Done. Power-cycle the board."
    ;;
restore)
    # both firmware slots whole: an update over Wi-Fi may have written either
    write "$stock" $slot1 $slot1 $((0x100000))
    write "$stock" $slot2 $slot2 $((0xFA000))
    write "$stock" $trial $trial 4096
    echo "Stock firmware restored. Power-cycle the board."
    ;;
*)
    echo "usage: flash.sh install <sketch name> | restore" >&2
    exit 1
    ;;
esac
