// ybutton_input: does an overlay app get the Y button through SteamVR Input at any time? argv: seconds, priority
// (0 = normal; e.g. 16777216 = k_nActionSetOverlayGlobalPriorityMin, which also hides Y from lower sets).
#include <openvr.h>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
int main(int argc, char** argv) {
    const int seconds = argc > 1 ? atoi(argv[1]) : 40;
    const int prio = argc > 2 ? atoi(argv[2]) : 0;
    vr::EVRInitError e = vr::VRInitError_None;
    vr::VR_Init(&e, vr::VRApplication_Overlay);
    if (e != vr::VRInitError_None) { printf("VR_Init: %d\n", (int)e); return 1; }
    char real[PATH_MAX];
    realpath("yprobe/actions.json", real);
    printf("manifest %d\n", (int)vr::VRInput()->SetActionManifestPath(real));
    vr::VRActionSetHandle_t set = 0; vr::VRActionHandle_t y = 0;
    vr::VRInput()->GetActionSetHandle("/actions/probe", &set);
    vr::VRInput()->GetActionHandle("/actions/probe/in/y", &y);
    bool last = false; int lastactive = -1;
    for (int t = 0; t < seconds * 100; ++t) {
        vr::VRActiveActionSet_t a{}; a.ulActionSet = set; a.nPriority = prio;
        vr::VRInput()->UpdateActionState(&a, sizeof a, 1);
        vr::InputDigitalActionData_t d{};
        vr::VRInput()->GetDigitalActionData(y, &d, sizeof d, vr::k_ulInvalidInputValueHandle);
        if ((int)d.bActive != lastactive) printf("%6.2fs active %d\n", t / 100.0, d.bActive), lastactive = d.bActive;
        if (d.bState != last) printf("%6.2fs Y %s (dashboard %d, scene state %d)\n", t / 100.0, d.bState ? "down" : "up", vr::VROverlay()->IsDashboardVisible(),
                                     (int)vr::VRApplications()->GetSceneApplicationState()), last = d.bState;
        fflush(stdout);
        usleep(10000);
    }
    vr::VR_Shutdown();
}
