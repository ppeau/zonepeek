set -e
cd /mnt/c/Sources/zonepeek
D=build/linux-arm64/_deps/openvr-v2.18.4
U=engine/third_party/umeframe
aarch64-linux-gnu-g++ -O2 -std=c++17 -isystem $D/headers -I$U/include -I$U/src tools/reloc_capture.cpp \
  $U/src/common/frame_calibration.cpp $U/src/common/json.cpp $U/src/daemon/camtap_source.cpp $U/src/daemon/media_topology.cpp $U/src/daemon/media_graph.cpp \
  -o build/reloc_capture -L$D/bin/linuxarm64 -lopenvr_api -static-libstdc++ -pthread
echo built
