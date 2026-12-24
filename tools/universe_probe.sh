set -e
cd /mnt/c/Sources/zonepeek
D=build/linux-arm64/_deps/openvr-v2.18.4
U=engine/third_party/umeframe
aarch64-linux-gnu-g++ -O2 -std=c++17 -isystem $D/headers -I$U/include -I$U/src tools/universe_probe.cpp \
    \
  -o build/universe_probe -L$D/bin/linuxarm64 -lopenvr_api -static-libstdc++ -pthread
echo built
