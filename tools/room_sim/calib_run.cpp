// The whole room calibration on a PC, with recordings made on the Frame: peekengine's real room keeper and calibration, a
// made-up tracker (it searches, and takes one thing for a hand) and made-up buttons and hands. Then SteamVR "restarts",
// and what was remembered must be in the right place again.
//   calib_run <capture before> <capture after> <move.txt> <the thing: x y z before, x y z after, raw space>
#define CALIB_RUN
#include "room_sim.cpp"
#include "calib/room_calibration.h"

static double heading(const vr::HmdMatrix34_t& m) { return std::atan2(m.m[2][0], m.m[0][0]); }

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    if (argc < 10) return 2;
    const Rec before(argv[1]), after(argv[2]);
    const peek::V3f thing{std::stof(argv[4]), std::stof(argv[5]), std::stof(argv[6])}, thing2{std::stof(argv[7]), std::stof(argv[8]), std::stof(argv[9])};
    const std::string dir = "/tmp/calib_run", conf = dir + "/conf", cmd = conf + "/peekengine/calibrate";
    if (system(("rm -rf " + dir + " && mkdir -p " + conf + "/peekengine " + dir + "/maps").c_str()) != 0) return 2;
    auto log = [](const std::string& s) { std::printf("       %s\n", s.c_str()); };
    using C = peek::Calibration;
    std::atomic<bool> stop{false};
    auto phase = [&] { char b[32] = {}; if (FILE* f = fopen(cmd.c_str(), "r")) { if (fscanf(f, "%31s", b) != 1) b[0] = 0; fclose(f); } return std::string(b); };
    auto pose = [] { vr::TrackedDevicePose_t p{}; vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(0, 0, &p, 1); return p; };
    vr::VRSystem()->universe = 501;
    remove(peek::hands_run("peek-room").c_str());
    unsigned long long id = 0;
    size_t places = 0;
    peek::FramesWriter w;
    {
        std::thread tracker([&] {  // what fht-trackerd does with the command file
            int runs = 0;
            for (bool done = false; !stop; usleep(250000)) {
                const std::string p = phase();
                if (p == "hidden" || p == "hidden+") {
                    runs += 6;
                    const auto h = pose().mDeviceToAbsoluteTracking;
                    const peek::V3f e{h.m[0][3], h.m[1][3], h.m[2][3]}, d = peek::dir_from(e, thing);
                    if (FILE* f = fopen((cmd + ".live").c_str(), "w"))
                        fprintf(f, "runs %d\nsuspect %f %f %f %f %f %f %d 0.75 0.97\nsuspect 0 0 0 0 1 0 1 0.2 0.3\n", runs, e.x, e.y, e.z, d.x, d.y, d.z, runs / 20), fclose(f);
                } else if (p == "done" && !done) {
                    if (FILE* f = fopen((cmd + ".result").c_str(), "w")) fprintf(f, "ok = 1\nreal_check_p25 = 0.9\n"), fclose(f), done = true;
                }
            }
        });
        std::thread cameras([&] { while (!stop) play(before, 0, 200, w, [&] { return stop.load(); }); });
        RoomKeeper k;
        k.needed(false);
        k.start("zonepeek", "", log, dir + "/maps");
        peek::HandJudge judge;
        peek::RoomCalibration calib("test", k, judge, log, conf);
        int restarted = 0;
        calib.restart_tracker = [&] { ++restarted; };
        expect("no calibration: the usual rules, the panel says to do it", !calib.any() && !calib.in_place() && calib.panel().state == peek::RoomCard::State::NotHere);
        k.needed(true), k.search();
                peek::RoomCalibration::Buttons b;
        int64_t card_ns = 0;
        C::Step was = C::Step::Off;
        bool skipped = false;
        float most = 0;
        // Started as it was recorded, looking where the head was at first: it only turns 78 degrees, just enough of the
        // room when it starts there.
        double first = 0;
        for (const auto& q : before.shots) {
            RoomView v;
            if (q.cam != 0 || !before.view(q, v)) continue;
            const Rigid head = v.room_from_camera * before.head_cam[0].inverse();
            first = std::atan2(head.r[2][0], head.r[0][0]);
            break;
        }
        const int64_t t0 = peek::hands_now_ns();
        calib.start(t0, true);
        for (int64_t now = t0; calib.active() && now - t0 < 100000000000LL; now = peek::hands_now_ns()) {
            const C::Step s = calib.steps().step();
            if (s != was) was = s, card_ns = now;
            const bool skip = calib.card().a == "Hold to skip";
            skipped = skipped || skip;
            b.a = (s == C::Step::Ready || s == C::Step::Hide || skip) && now - card_ns > 300000000LL;
            const double off = std::remainder(heading(pose().mDeviceToAbsoluteTracking) - first, 2 * 3.14159265);
            if (s == C::Step::Hide && std::fabs(off) > 0.02 && calib.steps().card().next == 0) b.a = false;
            b.held = s == C::Step::Ready || s == C::Step::Hide || s == C::Step::Look;
            if (calib.mode() == peek::HandJudge::Mode::Visible) {  // two hands on the armrests
                fht::wire::Packet p{};
                p.flags = fht::wire::kRoomSpace;
                for (int i = 0; i < 2; ++i) {
                    p.hands[i].side = uint8_t(i), p.hands[i].tracked = 1, p.hands[i].confidence = 0.95f;
                    for (auto& j : p.hands[i].joints) j.pose.px = i ? 0.6f : -0.2f, j.pose.py = -0.7f, j.pose.pz = 0.6f, j.pose.qw = 1;
                }
                judge.packet(p, pose().mDeviceToAbsoluteTracking, true, now, calib.mode(), 0);
            }
            most = std::max(most, s == C::Step::Look ? calib.steps().progress() : 0);
            calib.update(now, pose(), b);
            usleep(15000);
        }
        std::printf("     took %.0f s; %.0f %% of the room looked at in this recording; %s\n", double(peek::hands_now_ns() - t0) / 1e9, most * 100, skipped ? "the rest skipped with A" : "all of it");
        std::printf("     learned (0 to see, 1 learned, 2 bare):");
        for (int i = 0; i < 15; ++i) std::printf("%s%d", i % 5 ? " " : " | ", int(k.status().sides.state[i]));
        std::printf("\n");
        const peek::RoomCard card = calib.panel();
        expect("calibrated: in place, one thing remembered, the tracker started again", calib.in_place() && card.things == 1 && restarted == 1);
        expect("the skipped parts are told apart", card.parts > 0 && (card.parts == 15) == !skipped);
        expect("the finds seen once are not remembered", judge.things() == 1 && judge.near_not_hand(thing));
        id = k.status().room, places = judge.places.size();
        expect("the hands' places are remembered", places >= 2 && calib.known(id));
        // again, abandoned: what was there comes back
        calib.start(peek::hands_now_ns(), true);
        b = {};
        for (int i = 0; i < 1200 && calib.active(); ++i) {
            const C::Step s = calib.steps().step();
            b.a = s == C::Step::Ready || s == C::Step::Hide, b.b = s == C::Step::Look;
            if (s != was) was = s, b.a = false;
            calib.update(peek::hands_now_ns(), pose(), b), usleep(10000);
        }
        for (int i = 0; i < 100; ++i) calib.update(peek::hands_now_ns(), pose(), {}), usleep(10000);
        expect("abandoned: the last calibration is back", phase() == "cancel" && calib.in_place() && judge.things() == 1 && judge.places.size() == places && k.status().room == id);
        stop = true;
        tracker.join(), cameras.join();
    }
    vr::VRSystem()->universe = 502;  // SteamVR restarted
    {
        RoomKeeper k;
        k.start("handpeek", "", log, dir + "/maps");
        peek::HandJudge judge;
        peek::RoomCalibration calib("other", k, judge, log, conf);  // the other app
        k.needed(calib.any());
        usleep(400000);
        calib.update(peek::hands_now_ns(), pose(), {});
        expect("the other app, after a restart: finding the room", calib.any() && !calib.in_place() && calib.panel().state == peek::RoomCard::State::Finding);
        play(after, 0, 80, w, [&] { return k.status().usable(); });
        calib.update(peek::hands_now_ns(), pose(), {});
        expect("the calibration made in the first app is in place", calib.in_place() && judge.places.size() == places && judge.things() == 1);
        expect("the thing is where it is now", judge.near_not_hand(thing2));
        const peek::V3f e = judge.spots.empty() ? peek::V3f{} : judge.spots[0].eye;
        const peek::V3f d = peek::dir_from(e, thing2), z = judge.spots.empty() ? d : judge.spots[0].dir;
        std::printf("     %.1f degrees from it\n", std::acos(std::min(1.0f, d.x * z.x + d.y * z.y + d.z * z.z)) * 57.3f);
    }
    std::printf(bad ? "%d FAILED\n" : "all passed\n", bad);
    return bad != 0;
}
