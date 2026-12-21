#!/usr/bin/env bash
# Packs the Zonepeek app alone (no compositor layer, no hand tracker) into dist/zonepeek-linux-arm64.tar.gz.
# Run after the build (cmake --build build/linux-arm64 --target zonepeek-holes).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
B="$ROOT/build/linux-arm64"; S="$B/stage-app/zonepeek"
rm -rf "$B/stage-app"; mkdir -p "$S/bin" "$S/lib" "$S/share/zonepeek/fonts" "$S/share/zonepeek/input" "$S/share/doc/zonepeek"
cp "$B/zonepeek-holes" "$S/bin/"
cp "$(find "$B/_deps" -name libopenvr_api.so -path '*linuxarm64*' | head -n1)" "$S/lib/"
cp "$ROOT/assets/zonepeek.png" "$S/share/zonepeek/"
cp "$ROOT/assets/input/"*.json "$S/share/zonepeek/input/"
cp "$ROOT/engine/assets/fonts/Inter-Regular.ttf" "$ROOT/engine/assets/fonts/Inter-SemiBold.ttf" "$ROOT/engine/assets/fonts/Inter-OFL.txt" "$S/share/zonepeek/fonts/"
cp "$ROOT/NOTICE" "$ROOT/LICENSE" "$S/share/doc/zonepeek/"
git -C "$ROOT" describe --tags --always --dirty 2>/dev/null > "$S/VERSION" || echo dev > "$S/VERSION"
mkdir -p "$ROOT/dist"
tar -C "$B/stage-app" -czf "$ROOT/dist/zonepeek-linux-arm64.tar.gz" zonepeek
echo "packed $ROOT/dist/zonepeek-linux-arm64.tar.gz ($(cat "$S/VERSION"))"
