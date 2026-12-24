#!/usr/bin/env bash
# Builds and runs calib_run on a PC (WSL). Needs engine/scripts/build-opencv.sh x64.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"; CV="$ROOT/engine/build/opencv-x64"
g++ -O2 -std=c++17 '-DPEEK_APP="zonepeek"' -Wall -Wno-unused-result -Wno-unused-function -I"$ROOT/tools/room_sim/fake" -I"$ROOT/src" -I"$ROOT/engine/src" -I"$ROOT/engine/third_party/umeframe/include" \
  -I"$ROOT/engine/third_party/stb" -isystem "$CV/include/opencv4" "$ROOT/tools/room_sim/calib_run.cpp" "$ROOT/engine/src/room/room_finder.cpp" "$ROOT/engine/src/ui/ui_paint.cpp" \
  -o /tmp/calib_run_bin -L"$CV/lib" -lopencv_calib3d -lopencv_features2d -lopencv_flann -lopencv_imgproc -lopencv_core $(find "$CV/lib" -path '*3rdparty*' -name '*.a') -pthread -ldl
/tmp/calib_run_bin "$@"
