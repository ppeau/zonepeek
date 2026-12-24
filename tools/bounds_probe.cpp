// bounds_probe: the play area and the boundary SteamVR has now, in raw and standing space, to see whether they stay
// in the same place in the room across SteamVR restarts (zones need something that does).
#include <openvr.h>
#include <cstdio>
#include <vector>
int main() {
    vr::EVRInitError e = vr::VRInitError_None;
    vr::VR_Init(&e, vr::VRApplication_Background);
    if (e != vr::VRInitError_None) { printf("VR_Init: %d\n", (int)e); return 1; }
    vr::HmdQuad_t rect{};
    float sx = 0, sz = 0;
    printf("play area size %d: %.3f x %.3f\n", vr::VRChaperone()->GetPlayAreaSize(&sx, &sz), sx, sz);
    if (vr::VRChaperone()->GetPlayAreaRect(&rect))
        for (auto& c : rect.vCorners) printf("  rect corner %+.3f %+.3f %+.3f\n", c.v[0], c.v[1], c.v[2]);
    printf("calibration state %d\n", (int)vr::VRChaperone()->GetCalibrationState());
    auto* setup = vr::VRChaperoneSetup();
    uint32_t n = 0;
    setup->GetLiveCollisionBoundsInfo(nullptr, &n);
    printf("live boundary quads %u\n", n);
    std::vector<vr::HmdQuad_t> q(n);
    if (n && setup->GetLiveCollisionBoundsInfo(q.data(), &n))
        for (uint32_t i = 0; i < n && i < 6; ++i) printf("  quad %u: %+.3f %+.3f %+.3f\n", i, q[i].vCorners[0].v[0], q[i].vCorners[0].v[1], q[i].vCorners[0].v[2]);
    vr::HmdMatrix34_t m{};
    if (setup->GetWorkingStandingZeroPoseToRawTrackingPose(&m))
        printf("standing zero -> raw: pos %+.3f %+.3f %+.3f, x axis %+.3f %+.3f %+.3f\n", m.m[0][3], m.m[1][3], m.m[2][3], m.m[0][0], m.m[1][0], m.m[2][0]);
    vr::TrackedDevicePose_t hp{};
    vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseRawAndUncalibrated, 0, &hp, 1);
    printf("head raw %+.3f %+.3f %+.3f\n", hp.mDeviceToAbsoluteTracking.m[0][3], hp.mDeviceToAbsoluteTracking.m[1][3], hp.mDeviceToAbsoluteTracking.m[2][3]);
    vr::VR_Shutdown();
}
