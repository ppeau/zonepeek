#!/usr/bin/env bash
# Builds and runs room_sim on a PC (WSL). Needs engine/scripts/build-opencv.sh x64.
#   run.sh <capture before> <capture after> <move.txt> [another room.map]
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"; CV="$ROOT/engine/build/opencv-x64"
g++ -O2 -std=c++17 -Wall -Wno-unused-result -I"$ROOT/tools/room_sim/fake" -I"$ROOT/src" -I"$ROOT/engine/src" -isystem "$CV/include/opencv4" \
  "$ROOT/tools/room_sim/room_sim.cpp" "$ROOT/engine/src/room/room_finder.cpp" -o /tmp/room_sim_bin -L"$CV/lib" \
  -lopencv_calib3d -lopencv_features2d -lopencv_flann -lopencv_imgproc -lopencv_core $(find "$CV/lib" -path '*3rdparty*' -name '*.a') -pthread -ldl
/tmp/room_sim_bin "$@"
