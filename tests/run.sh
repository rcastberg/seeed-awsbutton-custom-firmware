#!/bin/bash
# PC tests for the parts without hardware dependencies. Needs gcc, python3 and a built image.
set -euo pipefail
cd "$(dirname "$0")/.."
image=build/button/km0_km4_image2.bin
[ -f "$image" ] || ./build.sh button
work=$(mktemp -d)
coproc BROKER { exec python3 -I tests/fake_broker.py; }
broker=$BROKER_PID
trap 'kill $broker 2>/dev/null || true; rm -rf "$work"' EXIT
read -r port <&"${BROKER[0]}"
gcc -c -Wall tests/net_posix.c -o "$work/net.o"
g++ -std=c++11 -Wall -Wextra tests/test.cpp "$work/net.o" -o "$work/test"
"$work/test" "$image" "$port"
g++ -std=c++11 -Wall -Wextra tests/slots_test.cpp -o "$work/slots"
"$work/slots"
