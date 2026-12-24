// reloc_capture: records what a room-relocalization test needs. Read-only for SteamVR.
//   reloc_capture <out_dir> [seconds=20] [fps_per_camera=5]
// Saves:
//   calib.txt   per tracking camera: name w h fx fy cx cy k1..k4, then head_from_camera (pos xyz, quat wxyz)
//   poses.txt   head pose in raw tracking, ~500 Hz: t_ns(CLOCK_MONOTONIC) then the 3x4 matrix
//   frames.txt  one line per saved image: file role t_ns(CLOCK_MONOTONIC, exposure)
//   <role>_<n>.pgm  8-bit luma images of the two lower SLAM cameras
// Needs the camtap shim loaded in XRService and no other program listening on its socket (handpeek's tracker off).
#include <time.h>
#include <sys/stat.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <openvr.h>

#include "common/frame_calibration.h"
#include "daemon/camtap_source.h"
#include "daemon/media_topology.h"

static int64_t mono_ns() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1000000000 + ts.tv_nsec;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: reloc_capture <out_dir> [seconds] [fps]\n"); return 2; }
    std::string out = argv[1];
    double secs = argc > 2 ? std::atof(argv[2]) : 20;
    double fps = argc > 3 ? std::atof(argv[3]) : 5;
    mkdir(out.c_str(), 0755);

    // Camera calibration
    fht::FrameCalibration cal;
    std::string err;
    if (!fht::load_frame_calibration("/persist/xrservice.json", "", cal, err)) {
        std::fprintf(stderr, "calibration: %s\n", err.c_str());
        return 1;
    }
    if (FILE* f = std::fopen((out + "/calib.txt").c_str(), "w")) {
        std::fprintf(f, "# source %s\n", cal.head_source.c_str());
        for (auto& c : cal.cameras) {
            auto& k = c.kb4;
            auto& p = c.head_from_camera;
            std::fprintf(f, "%s %d %d %.6f %.6f %.6f %.6f %.9g %.9g %.9g %.9g %.6f %.6f %.6f %.9f %.9f %.9f %.9f\n",
                         c.name.c_str(), c.width, c.height, k.fx, k.fy, k.cx, k.cy, k.k[0], k.k[1], k.k[2], k.k[3],
                         p.position.x, p.position.y, p.position.z, p.orientation.w, p.orientation.x, p.orientation.y,
                         p.orientation.z);
        }
        std::fclose(f);
    }

    // Which video node is which camera
    std::map<int, fht::NodeSource> src;
    if (!fht::read_media_sources("/dev/media0", src, err)) {
        std::fprintf(stderr, "media graph: %s\n", err.c_str());
        return 1;
    }
    std::map<int, std::string> role;
    for (auto& [node, s] : src)
        if (s.role == "slam_left" || s.role == "slam_right") role[node] = s.role;
    for (auto& [n, r] : role) std::printf("video%d = %s\n", n, r.c_str());

    // Head poses
    vr::EVRInitError ve = vr::VRInitError_None;
    vr::VR_Init(&ve, vr::VRApplication_Background);
    if (ve != vr::VRInitError_None) { std::fprintf(stderr, "openvr: %d\n", int(ve)); return 1; }
    std::atomic<bool> stop{false};
    std::mutex pm;
    struct P { int64_t t; float m[3][4]; };
    std::vector<P> poses;
    std::thread th([&] {
        while (!stop) {
            vr::TrackedDevicePose_t tp[1];
            vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseRawAndUncalibrated, 0, tp, 1);
            int64_t t = mono_ns();
            if (tp[0].bPoseIsValid) {
                P p{t, {}};
                std::memcpy(p.m, tp[0].mDeviceToAbsoluteTracking.m, sizeof p.m);
                std::lock_guard<std::mutex> g(pm);
                poses.push_back(p);
            }
            std::this_thread::sleep_for(std::chrono::microseconds(2000));
        }
    });

    // Camera frames
    fht::CamtapSource cam;
    if (!cam.listen(err)) {
        std::fprintf(stderr, "camtap: %s\n", err.c_str());
        stop = true; th.join(); vr::VR_Shutdown();
        return 1;
    }
    FILE* ff = std::fopen((out + "/frames.txt").c_str(), "w");
    std::map<int, int64_t> last;
    std::map<int, int> count;
    int64_t step = int64_t(1e9 / fps), end = mono_ns() + int64_t(secs * 1e9);
    int saved = 0;
    while (mono_ns() < end) {
        cam.poll(100, [&](const fht::TapFrame& f) {
            auto it = role.find(f.node);
            if (it == role.end() || !f.luma) return;
            if (last.count(f.node) && f.timestamp_ns - last[f.node] < step) return;
            last[f.node] = f.timestamp_ns;
            char name[64];
            std::snprintf(name, sizeof name, "%s_%04d.pgm", it->second.c_str(), count[f.node]++);
            if (FILE* g = std::fopen((out + "/" + name).c_str(), "wb")) {
                std::fprintf(g, "P5\n%d %d\n255\n", f.width, f.height);
                for (int y = 0; y < f.height; ++y) std::fwrite(f.luma + size_t(y) * f.stride, 1, f.width, g);
                std::fclose(g);
            }
            std::fprintf(ff, "%s %s %lld\n", name, it->second.c_str(), (long long)f.timestamp_ns);
            ++saved;
        });
    }
    std::fclose(ff);
    stop = true;
    th.join();
    vr::VR_Shutdown();

    FILE* pf = std::fopen((out + "/poses.txt").c_str(), "w");
    for (auto& p : poses) {
        std::fprintf(pf, "%lld", (long long)p.t);
        for (auto& r : p.m)
            for (float v : r) std::fprintf(pf, " %.7f", v);
        std::fprintf(pf, "\n");
    }
    std::fclose(pf);
    std::printf("saved %d images, %zu poses, camera clock %s, connected %d\n", saved, poses.size(),
                cam.camera_clock().c_str(), int(cam.connected()));
    return 0;
}
