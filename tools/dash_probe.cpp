// dash_probe: does SteamVR say its dashboard is open, and which dashboard overlay is active.
#include <openvr.h>
#include <cstdio>
#include <unistd.h>
int main() {
    vr::EVRInitError e = vr::VRInitError_None;
    vr::VR_Init(&e, vr::VRApplication_Background);
    if (e != vr::VRInitError_None) { printf("VR_Init: %d\n", (int)e); return 1; }
    for (int i = 0; i < 6; ++i) {
        char key[256] = "";
        vr::VROverlayHandle_t h = vr::k_ulOverlayHandleInvalid;
        vr::VROverlay()->FindOverlay("zonepeek.holes.panel", &h);
        printf("dashboard visible %d, zonepeek panel active %d, scene pid %u\n", vr::VROverlay()->IsDashboardVisible(),
               h != vr::k_ulOverlayHandleInvalid && vr::VROverlay()->IsActiveDashboardOverlay(h),
               vr::VRApplications()->GetCurrentSceneProcessId());
        (void)key;
        usleep(500000);
    }
    vr::VR_Shutdown();
}
