// hands_probe: lists SteamVR's tracked devices (controllers, hands from the hand tracker) with their raw poses,
// a few times a second, to see what zonepeek could use for "Hand inside". Read-only.
//   hands_probe [seconds=10]
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <openvr.h>

static std::string prop(vr::TrackedDeviceIndex_t i, vr::ETrackedDeviceProperty p) {
    char b[256] = {};
    vr::VRSystem()->GetStringTrackedDeviceProperty(i, p, b, sizeof b);
    return b;
}

int main(int argc, char** argv) {
    double secs = argc > 1 ? std::atof(argv[1]) : 10;
    vr::EVRInitError e = vr::VRInitError_None;
    vr::VR_Init(&e, vr::VRApplication_Background);
    if (e != vr::VRInitError_None) { std::printf("openvr %d\n", int(e)); return 1; }
    auto* s = vr::VRSystem();
    for (vr::TrackedDeviceIndex_t i = 0; i < vr::k_unMaxTrackedDeviceCount; ++i) {
        auto c = s->GetTrackedDeviceClass(i);
        if (c == vr::TrackedDeviceClass_Invalid) continue;
        std::printf("dev %u class %d role %d connected %d driver '%s' model '%s' serial '%s' ctype '%s'\n", i, int(c),
                    int(s->GetControllerRoleForTrackedDeviceIndex(i)), int(s->IsTrackedDeviceConnected(i)),
                    prop(i, vr::Prop_TrackingSystemName_String).c_str(), prop(i, vr::Prop_ModelNumber_String).c_str(),
                    prop(i, vr::Prop_SerialNumber_String).c_str(), prop(i, vr::Prop_ControllerType_String).c_str());
    }
    auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(secs);
    while (std::chrono::steady_clock::now() < end) {
        vr::TrackedDevicePose_t p[vr::k_unMaxTrackedDeviceCount];
        s->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseRawAndUncalibrated, 0, p, vr::k_unMaxTrackedDeviceCount);
        std::string line;
        for (vr::TrackedDeviceIndex_t i = 0; i < vr::k_unMaxTrackedDeviceCount; ++i) {
            auto c = s->GetTrackedDeviceClass(i);
            if (c == vr::TrackedDeviceClass_Invalid || c == vr::TrackedDeviceClass_TrackingReference) continue;
            char b[160];
            auto& m = p[i].mDeviceToAbsoluteTracking.m;
            std::snprintf(b, sizeof b, " [%u %s%s %.2f %.2f %.2f]", i, p[i].bPoseIsValid ? "ok" : "--",
                          p[i].eTrackingResult == vr::TrackingResult_Running_OK ? "" : "?", m[0][3], m[1][3], m[2][3]);
            line += b;
        }
        std::printf("%s\n", line.c_str());
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    vr::VR_Shutdown();
}
