// space_probe: prints, twice a second, where the right controller is in the raw tracking frame and in the
// standing frame, the raw->standing offset and the tracking universe id, plus any recenter / universe event.
// Used to prove which frame stays fixed in the room when SteamVR recenters. Runs as a background app (no scene).
#include <openvr.h>
#include <cstdio>
#include <cstdint>
#include <ctime>
#include <unistd.h>

static void pos(const vr::HmdMatrix34_t& m, float& x, float& y, float& z) { x = m.m[0][3], y = m.m[1][3], z = m.m[2][3]; }

int main(int argc, char** argv) {
    const int seconds = argc > 1 ? atoi(argv[1]) : 60;
    vr::EVRInitError e = vr::VRInitError_None;
    vr::VR_Init(&e, vr::VRApplication_Background);
    if (e != vr::VRInitError_None) { printf("VR_Init: %d\n", (int)e); return 1; }
    auto* sys = vr::VRSystem();
    for (int t = 0; t < seconds * 2; ++t) {
        vr::VREvent_t ev;
        while (sys->PollNextEvent(&ev, sizeof ev)) {
            if (ev.eventType == vr::VREvent_ChaperoneUniverseHasChanged || ev.eventType == vr::VREvent_SeatedZeroPoseReset ||
                ev.eventType == vr::VREvent_StandingZeroPoseReset || ev.eventType == vr::VREvent_ChaperoneDataHasChanged ||
                ev.eventType == vr::VREvent_ChaperoneRoomSetupCommitted || ev.eventType == vr::VREvent_ChaperoneSettingsHaveChanged)
                printf("EVENT %s\n", sys->GetEventTypeNameFromEnum((vr::EVREventType)ev.eventType));
        }
        const uint64_t uni = sys->GetUint64TrackedDeviceProperty(0, vr::Prop_CurrentUniverseId_Uint64);
        const auto rz = sys->GetRawZeroPoseToStandingAbsoluteTrackingPose();
        const auto sz = sys->GetSeatedZeroPoseToStandingAbsoluteTrackingPose();
        const auto r = sys->GetTrackedDeviceIndexForControllerRole(vr::TrackedControllerRole_RightHand);
        vr::TrackedDevicePose_t raw[vr::k_unMaxTrackedDeviceCount], st[vr::k_unMaxTrackedDeviceCount];
        sys->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseRawAndUncalibrated, 0, raw, vr::k_unMaxTrackedDeviceCount);
        sys->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseStanding, 0, st, vr::k_unMaxTrackedDeviceCount);
        float rx = 0, ry = 0, rzz = 0, sx = 0, sy = 0, sz2 = 0, ox, oy, oz, qx, qy, qz;
        if (r < vr::k_unMaxTrackedDeviceCount && raw[r].bPoseIsValid) pos(raw[r].mDeviceToAbsoluteTracking, rx, ry, rzz), pos(st[r].mDeviceToAbsoluteTracking, sx, sy, sz2);
        pos(rz, ox, oy, oz), pos(sz, qx, qy, qz);
        printf("%5.1fs uni %llu | right raw %+.3f %+.3f %+.3f | standing %+.3f %+.3f %+.3f | raw->standing %+.3f %+.3f %+.3f yaw-ish %+.3f | seated->standing %+.3f %+.3f %+.3f\n",
               t * 0.5, (unsigned long long)uni, rx, ry, rzz, sx, sy, sz2, ox, oy, oz, rz.m[0][2], qx, qy, qz);
        fflush(stdout);
        usleep(500000);
    }
    vr::VR_Shutdown();
}
