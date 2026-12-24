// "Hand inside": a zone opens while a hand or a controller is in it. The hands come from peekengine's shared hand
// tracker (tracker/hands_shm.h: started here while a "Hand inside" zone can open, stopped by itself when no app wants
// it; in a calibrated room, only the finds calib/hand_judge.h takes for a hand); the controllers from SteamVR (the tip of each, where the editor's violet ball is).
//
// In the zone: inside its outline, from 20 cm in front of it (your side) to 5 cm behind. It opens once something has
// been in for "Show after", and stays open "Hold when lost" after the last time something was in.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include <openvr.h>

#include "calib/hand_judge.h"
#include "tracker/hands_shm.h"
#include "zones/zones.h"

namespace zonepeek {

// Is p in zone z, seen from head?
inline bool point_in_zone(const Zone& z, V3 p, V3 head, double front = 0.20, double back = 0.05) {
    V3 c, ex, ey;
    zone_frame(z, c, ex, ey);
    V3 n = cross(ex, ey);
    if (dot(head - c, n) < 0) n = n * -1;  // n points to your side
    const double d = dot(p - c, n);
    if (d > front || d < -back) return false;
    const double px = dot(p - c, ex), py = dot(p - c, ey);
    if (z.shape == Shape::Circle) return px * px + py * py <= z.radius * z.radius;
    bool in = false;  // the 4 corners, flat on the zone's plane
    for (int i = 0, j = 3; i < 4; j = i++) {
        const double xi = dot(z.corner[i] - c, ex), yi = dot(z.corner[i] - c, ey);
        const double xj = dot(z.corner[j] - c, ex), yj = dot(z.corner[j] - c, ey);
        if ((yi > py) != (yj > py) && px < (xj - xi) * (py - yi) / (yj - yi) + xi) in = !in;
    }
    return in;
}

class HandInside {
public:
    // What the panel's chip shows.
    enum class Chip { None, Hands, Controllers, OldHandpeek, Waiting };

    // The tip of each controller in its own frame (learned in the editor, where the ball is known).
    V3 tip_off[2] = {{0, 0, 0}, {0, 0, 0}};
    bool tip_known[2] = {false, false};

    // Learns where the ball sits on controller h (ball: in raw space, from the editor).
    void learn_tip(int h, V3 ball) {
        const vr::TrackedDeviceIndex_t d = device(h);
        if (d == vr::k_unTrackedDeviceIndexInvalid) return;
        vr::TrackedDevicePose_t p[vr::k_unMaxTrackedDeviceCount];
        vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseRawAndUncalibrated, 0, p, d + 1);
        if (!p[d].bPoseIsValid) return;
        const auto& m = p[d].mDeviceToAbsoluteTracking.m;
        const V3 r = {ball.x - m[0][3], ball.y - m[1][3], ball.z - m[2][3]};  // the rotation's transpose
        tip_off[h] = {m[0][0] * r.x + m[1][0] * r.y + m[2][0] * r.z, m[0][1] * r.x + m[1][1] * r.y + m[2][1] * r.z,
                      m[0][2] * r.x + m[1][2] * r.y + m[2][2] * r.z};
        tip_known[h] = true;
    }

    // Once per loop while not editing. want: a "Hand inside" zone can open now. Returns which zones open.
    // judge: the room is calibrated: only the hands it is sure of count (null: every find of the tracker does).
    std::vector<bool> update(const std::vector<Zone>& zones, const std::vector<bool>& can_open, bool want, int show_after_ms,
                             int hold_ms, int64_t now, const peek::HandJudge* judge = nullptr) {
        std::vector<bool> open(zones.size(), false);
        last_in_.resize(zones.size(), 0), in_since_.resize(zones.size(), 0);
        if (!want) {
            if (wanted_) peek::tracker_client_leave("zonepeek"), wanted_ = false;
            chip = Chip::None;
            std::fill(last_in_.begin(), last_in_.end(), 0), std::fill(in_since_.begin(), in_since_.end(), 0);
            return open;
        }
        wanted_ = true;
        if (now - last_beat_ > 1000000000LL) {
            last_beat_ = now;
            peek::tracker_client_beat("zonepeek");
            if (now - last_start_ > 5000000000LL) {  // (systemctl in the background: it can take a moment)
                last_start_ = now;
                std::thread([this] {
                    old_handpeek_ = system("systemctl --user --quiet is-active handpeek-tracker.service 2>/dev/null") == 0;
                    if (!old_handpeek_) system("systemctl --user --quiet is-active peek-tracker.service 2>/dev/null || "
                                               "systemctl --user start --no-block peek-tracker.service >/dev/null 2>&1");
                }).detach();
            }
        }
        // what can be in a zone: the hands' points, the controllers' tips
        std::vector<V3> pts;
        peek::SharedHand h[2];
        bool hands = false;
        if (reader_.read(h))
            for (int k = 0; k < 2; ++k) {
                if (!h[k].tracked || (judge && !(judge->hands[k].confirmed && now - judge->hands[k].seen_ns < 200000000))) continue;
                hands = true;
                for (const auto& q : h[k].p) pts.push_back({q[0], q[1], q[2]});
            }
        bool ctrl = false;
        vr::TrackedDevicePose_t p[vr::k_unMaxTrackedDeviceCount];
        vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseRawAndUncalibrated, 0, p, vr::k_unMaxTrackedDeviceCount);
        const V3 head = {p[0].mDeviceToAbsoluteTracking.m[0][3], p[0].mDeviceToAbsoluteTracking.m[1][3],
                         p[0].mDeviceToAbsoluteTracking.m[2][3]};
        for (int s = 0; s < 2; ++s) {
            const vr::TrackedDeviceIndex_t d = device(s);
            if (d == vr::k_unTrackedDeviceIndexInvalid || !p[d].bPoseIsValid ||
                p[d].eTrackingResult != vr::TrackingResult_Running_OK)
                continue;
            const auto& m = p[d].mDeviceToAbsoluteTracking.m;
            const V3 o = tip_off[s];
            pts.push_back({m[0][3] + m[0][0] * o.x + m[0][1] * o.y + m[0][2] * o.z, m[1][3] + m[1][0] * o.x + m[1][1] * o.y + m[1][2] * o.z,
                           m[2][3] + m[2][0] * o.x + m[2][1] * o.y + m[2][2] * o.z});
            ctrl = true;
        }
        chip = old_handpeek_ ? Chip::OldHandpeek : hands ? Chip::Hands : ctrl ? Chip::Controllers : Chip::Waiting;
        for (size_t i = 0; i < zones.size(); ++i) {
            if (i >= can_open.size() || !can_open[i]) { last_in_[i] = in_since_[i] = 0; continue; }
            bool in = false;
            for (const V3& q : pts) in = in || point_in_zone(zones[i], q, head);
            if (in) {
                if (!in_since_[i]) in_since_[i] = now;
                if (now - in_since_[i] >= static_cast<int64_t>(show_after_ms) * 1000000LL) last_in_[i] = now;
            } else {
                in_since_[i] = 0;
            }
            open[i] = last_in_[i] && now - last_in_[i] <= static_cast<int64_t>(hold_ms) * 1000000LL;
        }
        return open;
    }

    void stop() {
        if (wanted_) peek::tracker_client_leave("zonepeek"), wanted_ = false;
    }
    ~HandInside() { stop(); }

    Chip chip = Chip::None;

private:
    static vr::TrackedDeviceIndex_t device(int h) {
        return vr::VRSystem()->GetTrackedDeviceIndexForControllerRole(h == 0 ? vr::TrackedControllerRole_LeftHand
                                                                             : vr::TrackedControllerRole_RightHand);
    }
    peek::HandsReader reader_;
    std::vector<int64_t> last_in_, in_since_;
    int64_t last_beat_ = 0, last_start_ = 0;
    bool wanted_ = false;
    std::atomic<bool> old_handpeek_{false};
};

}  // namespace zonepeek
