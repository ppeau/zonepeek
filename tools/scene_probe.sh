set -e
cd /mnt/c/Sources/zonepeek
D=build/linux-arm64/_deps/openvr-v2.18.4
aarch64-linux-gnu-g++ -O2 -std=c++17 -isystem $D/headers tools/scene_probe.cpp -o build/scene_probe -L$D/bin/linuxarm64 -lopenvr_api -static-libstdc++
echo built
