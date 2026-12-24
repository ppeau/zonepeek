// The few parts of OpenVR app/room_keeper.h uses, played by room_sim.cpp.
#pragma once
#include <cstdint>
#include <mutex>
namespace vr {
enum { k_unTrackedDeviceIndex_Hmd = 0, Prop_CurrentUniverseId_Uint64 = 1, TrackingUniverseRawAndUncalibrated = 2 };
enum { TrackingResult_Running_OK = 200 };
enum { k_EDeviceActivityLevel_UserInteraction = 1, k_EDeviceActivityLevel_Standby = 3 };
struct HmdMatrix34_t { float m[3][4]; };
struct TrackedDevicePose_t { HmdMatrix34_t mDeviceToAbsoluteTracking; int eTrackingResult; bool bPoseIsValid; };
struct FakeSystem {
    std::mutex m;
    TrackedDevicePose_t pose{};
    uint64_t universe = 1;
    uint64_t GetUint64TrackedDeviceProperty(int, int) { std::lock_guard<std::mutex> l(m); return universe; }
    void GetDeviceToAbsoluteTrackingPose(int, float, TrackedDevicePose_t* p, int) { std::lock_guard<std::mutex> l(m); *p = pose; }
    int GetTrackedDeviceActivityLevel(int) { return k_EDeviceActivityLevel_UserInteraction; }
};
inline FakeSystem* VRSystem() { static FakeSystem s; return &s; }
}  // namespace vr
