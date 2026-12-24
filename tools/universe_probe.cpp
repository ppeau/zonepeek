// universe_probe: prints SteamVR's current room map id (universe). Read-only.
#include <cstdio>
#include <openvr.h>
int main() {
    vr::EVRInitError e = vr::VRInitError_None;
    vr::VR_Init(&e, vr::VRApplication_Background);
    if (e != vr::VRInitError_None) { std::printf("openvr %d\n", int(e)); return 1; }
    std::printf("%llu\n", (unsigned long long)vr::VRSystem()->GetUint64TrackedDeviceProperty(
        vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_CurrentUniverseId_Uint64));
    vr::VR_Shutdown();
}
