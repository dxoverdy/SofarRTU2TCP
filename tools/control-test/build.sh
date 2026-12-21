#!/bin/sh
# Builds and runs the battery control test: the REAL src/Control.cpp and src/Settings.cpp on this
# computer, against a fake ME3000SP (see test.cpp).  Usage: tools/control-test/build.sh [-q]
#   -q: only the PASS/FAIL lines (no log)
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
SHIM="$ROOT/tools/panel-sim/shim"
mkdir -p "$HERE/build"

c++ -std=c++17 -O1 -Wall -Wextra \
	-I"$SHIM" -I"$ROOT/tools/panel-sim/sim" -I"$ROOT/src" -I"$ROOT/include" \
	"$ROOT/src/Control.cpp" "$ROOT/src/Settings.cpp" "$ROOT/src/TimeZones.cpp" "$HERE/test.cpp" \
	-o "$HERE/build/control-test"

if [ "$1" = "-q" ]; then
	"$HERE/build/control-test" | grep -E "^(==|  (PASS|FAIL)|[0-9]+ checks)"
else
	"$HERE/build/control-test"
fi
