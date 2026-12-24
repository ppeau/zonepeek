#!/usr/bin/env bash
# Builds and runs tools/render_ui.cpp on a PC (WSL): the pictures land in $1 (default build/ui). Needs engine/scripts/build-opencv.sh x64.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; OUT="${1:-$ROOT/build/ui}"; mkdir -p "$OUT"; CV="$ROOT/engine/build/opencv-x64"
g++ -std=c++17 -O2 '-DPEEK_APP="zonepeek"' -I"$ROOT/src" -I"$ROOT/engine/src" -I"$ROOT/engine/third_party/stb" -isystem "$CV/include/opencv4" \
  "$ROOT/tools/render_ui.cpp" "$ROOT/engine/src/ui/ui_paint.cpp" "$ROOT/engine/src/room/room_finder.cpp" -o "$OUT/render_ui" \
  -L"$CV/lib" -lopencv_calib3d -lopencv_features2d -lopencv_flann -lopencv_imgproc -lopencv_core $(find "$CV/lib" -path '*3rdparty*' -name '*.a') -pthread -ldl
PEEK_FONTS="$ROOT/engine/assets/fonts" "$OUT/render_ui" "$OUT"
