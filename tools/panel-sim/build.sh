#!/bin/sh
# Builds the panel simulator from the REAL src/Ui.cpp, runs the tour, and renders
# docs/panel/*.png and docs/panel/tour.gif, and writes docs/settings.md from the settings table.  Usage: tools/panel-sim/build.sh
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="$HERE/build"
mkdir -p "$OUT"
rm -f "$OUT"/frames/*.pgm

c++ -std=c++17 -O1 -Wall -Wextra \
	-I"$HERE/shim" -I"$HERE/sim" -I"$ROOT/src" -I"$ROOT/include" \
	"$ROOT/src/Ui.cpp" "$ROOT/src/Settings.cpp" "$ROOT/src/AntBms.cpp" "$ROOT/src/PylonCan.cpp" \
	"$ROOT/src/LithiumCan.cpp" "$ROOT/src/TestBattery.cpp" \
	"$HERE/sim/Gfx.cpp" "$HERE/sim/Stubs.cpp" "$HERE/sim/main.cpp" \
	-o "$OUT/panel-sim"

"$OUT/panel-sim" "$OUT/frames"

# The settings reference, from the same table
c++ -std=c++17 -O1 -Wall -Wextra -I"$HERE/shim" -I"$HERE/sim" -I"$ROOT/src" -I"$ROOT/include" \
	"$ROOT/src/Settings.cpp" "$HERE/sim/SettingsDoc.cpp" -o "$OUT/settings-doc"
"$OUT/settings-doc" "$ROOT/docs/settings.md"

PY="${PYTHON:-python3}"
"$PY" "$HERE/render.py" "$OUT/frames" "$ROOT/docs/panel"
