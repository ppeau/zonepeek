// ybutton_probe: can a background app see the Y button at any time? Prints every change of the left (and right)
// controller's buttons as SteamVR's legacy state reports them, for N seconds. Takes nothing from other apps.
#include <openvr.h>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
int main(int argc, char** argv) {
    const int seconds = argc > 1 ? atoi(argv[1]) : 40;
    vr::EVRInitError e = vr::VRInitError_None;
    vr::VR_Init(&e, vr::VRApplication_Background);
    if (e != vr::VRInitError_None) { printf("VR_Init: %d\n", (int)e); return 1; }
    uint64_t last[2] = {~0ull, ~0ull};
    for (int t = 0; t < seconds * 100; ++t) {
        for (int h = 0; h < 2; ++h) {
            const auto idx = vr::VRSystem()->GetTrackedDeviceIndexForControllerRole(h ? vr::TrackedControllerRole_RightHand : vr::TrackedControllerRole_LeftHand);
            vr::VRControllerState_t st{};
            if (idx >= vr::k_unMaxTrackedDeviceCount || !vr::VRSystem()->GetControllerState(idx, &st, sizeof st)) continue;
            if (st.ulButtonPressed != last[h]) {
                printf("%6.2fs %s pressed 0x%llx touched 0x%llx\n", t / 100.0, h ? "right" : "left", (unsigned long long)st.ulButtonPressed,
                       (unsigned long long)st.ulButtonTouched);
                fflush(stdout);
                last[h] = st.ulButtonPressed;
            }
        }
        usleep(10000);
    }
    vr::VR_Shutdown();
}
