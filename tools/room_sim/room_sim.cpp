// Plays recordings made on the Frame (tools/reloc_capture) through the app's real room keeper on a PC: the room is
// learned from one, SteamVR "restarts", and the zones must come back in the other.
//   room_sim <capture before> <capture after> <move.txt: raw after -> raw before, 4x4>
#define main room_test_main
#include "../../engine/tools/room/room_test.cpp"
#undef main
#include <random>

#include "app/room_keeper.h"

using namespace zonepeek;
static int bad = 0;
static void expect(const char* what, bool ok) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what), bad += !ok; }

// Feeds a recording as the shared tracker would, until `done` or `sets` pictures.
static int play(const Rec& rec, int first, int sets, peek::FramesWriter& w, const std::function<bool()>& done,
                double within_deg = 0) {  // only the pictures taken within this of the first one's heading
    double first_heading = 1e9;
    int n = 0, k = 0;
    for (const auto& s : rec.shots) {
        if (s.cam != 0 || k++ < first) continue;
        const Rec::Shot* r = nullptr;
        for (const auto& q : rec.shots)
            if (q.cam == 1 && (!r || std::llabs(q.t - s.t) < std::llabs(r->t - s.t))) r = &q;
        RoomView v[2];
        if (!r || std::llabs(r->t - s.t) > 150000000 || !rec.view(s, v[0]) || !rec.view(*r, v[1])) continue;
        {
            const Rigid head = v[0].room_from_camera * rec.head_cam[0].inverse();
            const double heading = std::atan2(head.r[2][0], head.r[0][0]) * 57.29578;
            if (first_heading > 1e8) first_heading = heading;
            if (within_deg && std::fabs(std::remainder(heading - first_heading, 360)) > within_deg) continue;
            std::lock_guard<std::mutex> l(vr::VRSystem()->m);
            auto& p = vr::VRSystem()->pose;
            p.bPoseIsValid = true, p.eTrackingResult = vr::TrackingResult_Running_OK;
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) p.mDeviceToAbsoluteTracking.m[i][j] = float(head.r[i][j]);
                p.mDeviceToAbsoluteTracking.m[i][3] = float(head.t[i]);
            }
        }
        w.write(peek::hands_now_ns(), [&](peek::CameraFrame (&c)[2]) {
            for (int i = 0; i < 2; ++i) {
                c[i].width = v[i].width, c[i].height = v[i].height;
                c[i].fx = v[i].fx, c[i].fy = v[i].fy, c[i].cx = v[i].cx, c[i].cy = v[i].cy;
                for (int j = 0; j < 4; ++j) c[i].k[j] = v[i].k[j];
                for (int a = 0; a < 3; ++a) {
                    for (int b = 0; b < 3; ++b) c[i].room_from_camera[a][b] = float(v[i].room_from_camera.r[a][b]);
                    c[i].room_from_camera[a][3] = float(v[i].room_from_camera.t[a]);
                }
                std::memcpy(c[i].luma, v[i].luma.data(), v[i].luma.size());
            }
        });
        usleep(200000);
        if (++n >= sets || done()) break;
    }
    return n;
}

#ifndef CALIB_RUN  // (calib_run.cpp uses what is above)
int main(int argc, char** argv) {
    if (argc < 4) return 2;
    const Rec before(argv[1]), after(argv[2]);
    Rigid truth;  // raw after -> raw before
    {
        std::ifstream f(argv[3]);
        for (int i = 0; i < 3; ++i) f >> truth.r[i][0] >> truth.r[i][1] >> truth.r[i][2] >> truth.t[i];
    }
    const std::string dir = "/tmp/room_sim";
    if (system(("rm -rf " + dir + " && mkdir -p " + dir).c_str()) != 0) return 2;
    remove(peek::hands_run("peek-room").c_str());
    auto log = [](const std::string& s) { std::printf("       %s\n", s.c_str()); };
    using S = RoomKeeper::State;
    peek::FramesWriter w;
    Store zones;
    Zone z;
    z.id = 1, z.name = "Desk", z.shape = Shape::Circle, z.centre = {-0.35, -0.33, 0.60}, z.radius = 0.2, z.facing = unit({0.1, 1, 0.1});

    vr::VRSystem()->universe = 111;
    {  // someone who doesn't turn the head: stuck at one part, however long it takes
        RoomKeeper k;
        k.start("zonepeek", "", log, dir);
        usleep(300000);
        k.learn(true);
        int n = 0;
        for (int i = 0; i < 4; ++i) n += play(before, 0, 60, w, [] { return false; }, 8);
        std::printf("     not turning: %.0f %% after %d pictures\n", k.status().sides.progress() * 100, n);
        expect("not turning: stuck at 20 % or less, not done", n > 5 && k.status().sides.progress() < 0.21f && !k.status().sides.done());
        k.forget_learned();
    }
    {
        RoomKeeper k;
        k.start("zonepeek", "", log, dir);
        usleep(300000);
        expect("nothing learned yet", k.status().state == S::NoMap);
        k.learn(true);
        expect("usable at once while learning", k.status().usable() && k.status().room != 0);
        z.room = k.status().room, zones.zones = {z};
        const int n = play(before, 0, 60, w, [&] { return k.status().sides.done(); });
        std::printf("     learned %.0f %% in %d pictures\n", k.status().sides.progress() * 100, n);
        for (auto x : k.status().sides.state) std::printf("     part: %d\n", int(x));
        expect("something learned", k.status().sides.progress() > 0.1f);
        k.keep_learned();
    }
    {
        Store t;
        t.load(zones.save());
        expect("the zone's room is saved", t.zones.size() == 1 && t.zones[0].room == z.room);
    }
    {  // Zonepeek closed and opened again in the same SteamVR
        RoomKeeper k;
        k.start("zonepeek", "", log, dir);
        usleep(500000);
        expect("same SteamVR: zones back at once", k.status().usable());
    }
    vr::VRSystem()->universe = 222;
    {
        RoomKeeper k;
        k.start("zonepeek", "", log, dir);
        usleep(500000);
        expect("after a restart: zones wait", k.status().state == S::Checking && k.status().room == z.room);
        const int n = play(after, 0, 60, w, [&] { return k.status().usable(); });
        expect("room found", k.status().usable());
        std::printf("     found in %d pictures\n", n);
        Store now = zones;
        move_zones(now, k.status().map_from_room.inverse(), z.room);
        const auto t = truth.inverse().apply(z.centre.x, z.centre.y, z.centre.z);
        const double off = len(now.zones[0].centre - V3{t[0], t[1], t[2]});
        std::printf("     zone %.1f mm from the measured place\n", off * 1000);
        expect("zone within 2 cm", off < 0.02);
        const auto was = k.status();
        // the room id changes, nothing moved (what hid the zones on 2026-12-21)
        { std::lock_guard<std::mutex> l(vr::VRSystem()->m); vr::VRSystem()->universe = 333; }
        usleep(400000);
        expect("room id changed: checking", k.status().state == S::Checking);
        play(after, 25, 60, w, [&] { return k.status().usable(); });
        expect("room id changed: zones back", k.status().usable());
        const auto a = was.map_from_room.apply(t[0], t[1], t[2]), b = k.status().map_from_room.apply(t[0], t[1], t[2]);
        std::printf("     %.1f mm from before\n", std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) * 1000);
        // editor opened, then cancelled: the fingerprint is as it was
        const auto id = k.status().room;
        k.learn(true);
        expect("a new room has a new id", k.status().room != id);
        k.forget_learned();
        expect("cancel: the old room again", k.status().room == id);
    }
    {  // no zones: nothing is looked for, until there are some
        RoomKeeper k;
        remove(peek::hands_run("peek-room").c_str());
        k.needed(false);
        k.start("zonepeek", "", log, dir);
        usleep(500000);
        expect("no zones: not looking", k.status().state == S::NoMap && peek::tracker_client_age(true) > 1000);
        k.needed(true);
        usleep(400000);
        expect("zones again: checking", k.status().state == S::Checking);
        k.needed(false);
        usleep(400000);
        expect("all deleted: stops looking", k.status().state == S::NoMap && peek::tracker_client_age(true) > 1000);
    }
    {  // pictures that are no room at all
        RoomKeeper k;
        remove(peek::hands_run("peek-room").c_str());
        k.start("zonepeek", "", log, dir);
        Rec none = after;
        const auto t0 = std::chrono::steady_clock::now();
        std::mt19937 rng(1);
        std::vector<uint8_t> noise(1056 * 1024);
        for (int i = 0; i < 1024; ++i)
            for (int j = 0; j < 1056; ++j) noise[i * 1056 + j] = uint8_t(((i / 24) * 7 + (j / 24) * 13) % 11 * 18 + rng() % 12);
        while (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(11)) {
            w.write(peek::hands_now_ns(), [&](peek::CameraFrame (&c)[2]) {
                for (auto& x : c) {
                    x.width = 1056, x.height = 1024, x.fx = x.fy = 325, x.cx = 525, x.cy = 510;
                    std::memcpy(x.luma, noise.data(), noise.size());
                }
            });
            usleep(200000);
        }
        expect("another place: not found, asks to look around", k.status().state == S::LookAround);
        // asked for again (a calibration): searched from the start, and the answer comes sooner
        k.search();
        expect("asked for: searched again at once", k.status().state == S::Checking);
        const auto t1 = std::chrono::steady_clock::now();
        while (k.status().state != S::NotFound && std::chrono::steady_clock::now() - t1 < std::chrono::seconds(25)) {
            w.write(peek::hands_now_ns(), [&](peek::CameraFrame (&c)[2]) {
                for (auto& x : c) {
                    x.width = 1056, x.height = 1024, x.fx = x.fy = 325, x.cx = 525, x.cy = 510;
                    std::memcpy(x.luma, noise.data(), noise.size());
                }
            });
            usleep(200000);
        }
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count();
        std::printf("     answer after %.0f s\n", took);
        expect("... not found within 20 s", k.status().state == S::NotFound && took < 20);
    }
    {  // two apps: what one finds or learns, the other knows
        remove(peek::hands_run("peek-room").c_str());
        RoomKeeper a, b;
        a.start("zonepeek", "", log, dir), b.start("handpeek", "", log, dir);
        usleep(400000);
        play(after, 0, 80, w, [&] { return a.status().usable() && b.status().usable(); });
        expect("two apps at once: both find the room", a.status().usable() && b.status().usable());
        const auto old = a.status().room;
        b.learn(true);
        play(after, 0, 8, w, [] { return false; });
        b.keep_learned();
        usleep(2600000);
        expect("one learns a new room: the other has it, in place", a.status().usable() && a.status().room == b.status().room && a.status().room != old);
        expect("the room before is kept", access((dir + "/room-" + std::to_string(old) + ".map").c_str(), F_OK) == 0);
    }
    if (argc > 4) {  // another known room is the last one used: this one is found among the others
        remove(peek::hands_run("peek-room").c_str());
        const std::string d2 = dir + "/two";
        if (system(("mkdir -p " + d2 + " && cp " + std::string(argv[4]) + " " + d2 + "/room.map").c_str()) != 0) return 2;
        const std::string mine = dir + "/room-" + std::to_string(z.room) + ".map";
        if (system(("cp " + mine + " " + d2 + "/").c_str()) != 0) return 2;
        RoomKeeper k;
        k.start("zonepeek", "", log, d2);
        usleep(400000);
        for (int i = 0; i < 12 && !k.status().usable(); ++i) play(after, 0, 60, w, [&] { return k.status().usable(); });
        expect("another room known: found among the others", k.status().usable() && k.status().room == z.room);
        usleep(200000);
        peek::RoomMap m;
        expect("... and is the one in use now", m.load(d2 + "/room.map") && m.id() == z.room);
        expect("... the other one kept", system(("test $(ls " + d2 + "/*.map | wc -l) = 2").c_str()) == 0);
    }
    {  // taken over from where Zonepeek kept it before
        const std::string d3 = dir + "/three";
        if (system(("mkdir -p " + d3).c_str()) != 0) return 2;
        RoomKeeper k;
        k.needed(false);
        k.start("zonepeek", dir + "/room.map", log, d3);
        usleep(200000);
        expect("the fingerprint of an older version is taken over", system(("cmp -s " + dir + "/room.map " + d3 + "/room.map").c_str()) == 0);
    }
    std::printf(bad ? "%d FAILED\n" : "all passed\n", bad);
    return bad != 0;
}
#endif
