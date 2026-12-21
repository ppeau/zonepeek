// scene_probe: which VR app is in the scene right now (0 = none), as the Frame sees it.
#include <openvr.h>
#include <cstdio>
int main() {
    vr::EVRInitError e = vr::VRInitError_None;
    vr::VR_Init(&e, vr::VRApplication_Background);
    if (e != vr::VRInitError_None) { printf("VR_Init: %d\n", (int)e); return 1; }
    const uint32_t pid = vr::VRApplications()->GetCurrentSceneProcessId();
    char key[256] = "";
    if (pid) vr::VRApplications()->GetApplicationKeyByProcessId(pid, key, sizeof key);
    char starting[256] = "";
    vr::VRApplications()->GetStartingApplication(starting, sizeof starting);
    printf("scene pid %u key '%s' starting '%s'\n", pid, key, starting);
    vr::VR_Shutdown();
}
