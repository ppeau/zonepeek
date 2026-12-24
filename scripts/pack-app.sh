#!/usr/bin/env bash
# Packs Zonepeek (the app, the shared compositor layer and its shader maker, zonepeek-capture, and peekengine's shared
# hand tracker: peek-tracker, peek-trackerd, ONNX Runtime, the models)
# into dist/zonepeek-linux-arm64.tar.gz. Run after the build (cmake --build build/linux-arm64).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
B="$ROOT/build/linux-arm64"; S="$B/stage-app/zonepeek"
rm -rf "$B/stage-app"; mkdir -p "$S/bin" "$S/lib" "$S/share/zonepeek/fonts" "$S/share/zonepeek/input" "$S/share/doc/zonepeek"
cp "$B/zonepeek-holes" "$B/engine/zonepeek-capture" "$S/bin/"
cp "$B/engine/libpeek_holes_layer.so" "$S/lib/"
cp "$ROOT/engine/tools/holes/gen_holes_spv.py" "$S/share/zonepeek/"
cp "$(find "$B/_deps" -name libopenvr_api.so -path '*linuxarm64*' | head -n1)" "$S/lib/"
cp "$ROOT/assets/zonepeek.png" "$S/share/zonepeek/"
cp "$ROOT/assets/input/"*.json "$S/share/zonepeek/input/"
cp "$ROOT/engine/assets/fonts/Inter-Regular.ttf" "$ROOT/engine/assets/fonts/Inter-SemiBold.ttf" "$ROOT/engine/assets/fonts/Inter-OFL.txt" "$S/share/zonepeek/fonts/"
cp "$ROOT/NOTICE" "$ROOT/LICENSE" "$S/share/doc/zonepeek/"
# the shared hand tracker (installed into ~/.local/share/peekengine by install.sh)
E="$ROOT/engine"; TB="$E/build/tracker-arm64"; UME="$E/third_party/umeframe"; TR="$S/share/zonepeek/tracker"
[ -x "$TB/build-zonepeek/fht-trackerd" ] || bash "$E/scripts/build-tracker-arm64.sh" zonepeek >/dev/null
mkdir -p "$S/lib/tracker" "$TR/models/mediapipe" "$TR/models/umetrack"
cp "$B/engine/peek-tracker" "$S/bin/"
patchelf --set-rpath '$ORIGIN/../lib' "$S/bin/peek-tracker"  # libopenvr_api.so next to it
install -m 755 "$TB/build-zonepeek/fht-trackerd" "$S/bin/peek-trackerd"
patchelf --set-rpath '$ORIGIN/../lib/tracker' "$S/bin/peek-trackerd"
cp -P "$TB/deps/onnxruntime/lib/"libonnxruntime.so* "$S/lib/tracker/"
cp "$UME"/third_party/mediapipe/*.ncnn.param "$UME"/third_party/mediapipe/*.ncnn.bin "$UME"/third_party/mediapipe/*.onnx \
   "$UME/third_party/mediapipe/LICENSE" "$TR/models/mediapipe/"
cp "$E"/assets/tracker/models/umetrack/* "$TR/models/umetrack/"
sed 's#~/.local/share/@APP@/current/share/@APP@/tracker#~/.local/share/peekengine/tracker#g' "$E/assets/tracker/tracker.conf" | sed "s/@APP@/peek/g" > "$TR/tracker.conf"
echo "peek_share_frames = 1" >> "$TR/tracker.conf"  # pictures of the room for the apps that want them (src/tracker/frames_shm.h)
grep -q '@APP@' "$TR/tracker.conf" && { echo "tracker.conf: @APP@ left" >&2; exit 1; }
cp "$TB/deps/onnxruntime/LICENSE" "$S/share/doc/zonepeek/LICENSE.onnxruntime"
cp "$TB/deps/onnxruntime/ThirdPartyNotices.txt" "$S/share/doc/zonepeek/ThirdPartyNotices.onnxruntime.txt"
cp "$TB/deps/ncnn/LICENSE.txt" "$S/share/doc/zonepeek/LICENSE.ncnn"
cp "$TB/deps/opencv/LICENSE.txt" "$S/share/doc/zonepeek/LICENSE.opencv"
git -C "$ROOT" describe --tags --always --dirty 2>/dev/null > "$S/VERSION" || echo dev > "$S/VERSION"
mkdir -p "$ROOT/dist"
tar -C "$B/stage-app" -czf "$ROOT/dist/zonepeek-linux-arm64.tar.gz" zonepeek
echo "packed $ROOT/dist/zonepeek-linux-arm64.tar.gz ($(cat "$S/VERSION"))"
