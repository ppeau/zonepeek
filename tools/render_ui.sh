#!/usr/bin/env bash
# Builds and runs tools/render_ui.cpp on a PC (WSL): the pictures land in $1 (default build/ui).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; OUT="${1:-$ROOT/build/ui}"; mkdir -p "$OUT"
g++ -std=c++17 -O2 '-DPEEK_APP="zonepeek"' -I"$ROOT/src" -I"$ROOT/engine/src" -I"$ROOT/engine/third_party/stb" \
  "$ROOT/tools/render_ui.cpp" "$ROOT/engine/src/ui/ui_paint.cpp" -o "$OUT/render_ui"
PEEK_FONTS="$ROOT/engine/assets/fonts" "$OUT/render_ui" "$OUT"
