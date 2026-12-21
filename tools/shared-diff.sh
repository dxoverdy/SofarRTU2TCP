#!/bin/sh
# shared-diff.sh - compare the files shared with AlphaRTU2TCP (SHARED.md) and say which differ.
#   tools/shared-diff.sh [path to AlphaRTU2TCP]        (default: ../AlphaRTU2TCP next to this repo)
#   tools/shared-diff.sh [path] -d                     (show the differences)
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OTHER="${1:-$HERE/../AlphaRTU2TCP}"
[ -d "$OTHER/src" ] || { echo "AlphaRTU2TCP not found at $OTHER"; exit 1; }
FILES="src/Buttons.cpp src/Buttons.h src/Display.cpp src/Display.h src/Log.h src/Timing.h
src/ModbusRtu.cpp src/ModbusRtu.h src/Net.cpp src/Net.h src/NetLog.cpp src/NetLog.h
src/TimeZones.cpp src/TimeZones.h src/EthBridge.cpp src/EthBridge.h scripts/ota_auth.py LICENSE.txt"
status=0
for f in $FILES; do
	if cmp -s "$HERE/$f" "$OTHER/$f"; then echo "same     $f"
	else echo "DIFFERS  $f"; status=1; [ "$2" = "-d" ] && diff -u "$OTHER/$f" "$HERE/$f"; fi
done
exit $status
