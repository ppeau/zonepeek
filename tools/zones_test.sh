#!/usr/bin/env bash
# Builds and runs the zone model test on a PC (Linux / WSL, needs g++): tools/zones_test.sh
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/zonepeek-test"
mkdir -p "$OUT"
g++ -std=c++17 -O1 -Wall -Wextra -I"$ROOT/src" "$ROOT/tools/zones_test.cpp" -o "$OUT/zones_test"
"$OUT/zones_test"
