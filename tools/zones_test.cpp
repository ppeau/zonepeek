// Checks the zone model on a PC: saving and reading back, the play-area check and Realign. tools/zones_test.sh
#include <cstdio>

#include "zones/zones.h"

using namespace zonepeek;
static int fails;
static void expect(const char* what, double got, double lo, double hi) {
    const bool ok = got >= lo && got <= hi;
    std::printf("%s %s: %.4f (want %.3f..%.3f)\n", ok ? "ok  " : "FAIL", what, got, lo, hi);
    fails += !ok;
}
int main() {
    Store s;
    Zone r;
    r.id = 1, r.name = "Zone 1", r.shape = Shape::Rect, r.opens = Opens::HandInside;
    r.corner[0] = {-0.30, 0.80, -0.50}, r.corner[1] = {0.12, 0.80, -0.50}, r.corner[2] = {0.12, 0.78, -0.32}, r.corner[3] = {-0.30, 0.78, -0.32};
    Zone c;
    c.id = 2, c.name = "Throttle (HOTAS)", c.shape = Shape::Circle, c.opens = Opens::Always, c.on = false;
    c.centre = {0.45, 0.85, -0.40}, c.facing = unit({0, 1, 0.3}), c.radius = 0.15;
    s.zones = {r, c};
    s.have_refs = true, s.ref[0] = {-0.30, 0.80, -0.50}, s.ref[1] = {0.12, 0.80, -0.50};
    s.room.have = true;
    s.room.corner[0] = {-1, 0, -1}, s.room.corner[1] = {1, 0, -1}, s.room.corner[2] = {1, 0, 1}, s.room.corner[3] = {-1, 0, 1};

    // 1 save and read back
    Store t;
    expect("read back", t.load(s.save()), 1, 1);
    expect("zones", t.zones.size(), 2, 2);
    expect("reference points", t.have_refs, 1, 1);
    expect("circle radius", t.zones[1].radius, 0.1499, 0.1501);
    expect("circle off, always", !t.zones[1].on && t.zones[1].opens == Opens::Always, 1, 1);
    expect("name with spaces", t.zones[1].name == "Throttle (HOTAS)", 1, 1);
    expect("corner kept", t.zones[0].corner[2].y, 0.7799, 0.7801);
    double w, h;
    t.zones[0].size_cm(w, h);
    expect("rectangle width cm", w, 41.9, 42.1), expect("rectangle height cm", h, 18.0, 18.2);
    expect("broken lines skipped", t.load("zone x\nref 1 2\nzone 3 rect hand 1 1 2 3\n"), 0, 0);

    // 2 play area: same, moved 5 cm, no fingerprint
    RoomPrint moved = s.room;
    expect("same play area", room_moved(s.room, s.room), 0, 0);
    moved.corner[2].x += 0.05;
    expect("play area moved 5 cm", room_moved(s.room, moved), 1, 1);
    expect("nothing saved: not moved", room_moved(RoomPrint{}, moved), 0, 0);

    // 3 realign: the room turned 3 degrees and moved 8 cm; clicking the 2 points again brings every zone back
    Move truth;
    truth.yaw = 3 * M_PI / 180, truth.pivot = {0.2, 0, -0.1}, truth.shift = {0.06, 0.01, -0.05};
    Move m;
    const std::string why = realign_from(s.ref[0], s.ref[1], truth.apply(s.ref[0]), truth.apply(s.ref[1]), m);
    expect("realign accepted", why.empty(), 1, 1);
    expect("turn found (deg)", m.yaw * 180 / M_PI, 2.99, 3.01);
    Store u = s;
    u.move_all(m);
    double worst = 0;
    for (int i = 0; i < 4; ++i) worst = std::max(worst, len(u.zones[0].corner[i] - truth.apply(s.zones[0].corner[i])));
    worst = std::max(worst, len(u.zones[1].centre - truth.apply(s.zones[1].centre)));
    expect("zones back in place (m)", worst, 0, 0.0005);
    expect("circle still faces the same way", dot(u.zones[1].facing, truth.turn(s.zones[1].facing)), 0.9999, 1.0001);
    // clicked a little off (1 cm): still close
    Move m2;
    realign_from(s.ref[0], s.ref[1], truth.apply(s.ref[0]) + V3{0.01, 0, 0}, truth.apply(s.ref[1]), m2);
    double off = 0;
    for (int i = 0; i < 4; ++i) {
        Zone z = s.zones[0];
        move_zone(z, m2);
        off = std::max(off, len(z.corner[i] - truth.apply(s.zones[0].corner[i])));
    }
    expect("1 cm click error: zones within 2 cm", off, 0, 0.02);
    // wrong spots: refused
    Move m3;
    expect("points swapped far apart: refused", !realign_from(s.ref[0], s.ref[1], s.ref[0], s.ref[0] + V3{0.8, 0, 0}, m3).empty(), 1, 1);
    expect("points too close: refused", !realign_from({0, 0, 0}, {0.1, 0, 0}, {0, 0, 0}, {0.1, 0, 0}, m3).empty(), 1, 1);
    // a circle from 3 points on its edge: flat on a desk 75 cm high, and tilted 40 degrees
    {
        V3 c, f;
        double r = 0;
        const V3 o{0.3, 0.75, -0.4};
        auto on = [&](double t) { return o + V3{0.14 * std::cos(t), 0, 0.14 * std::sin(t)}; };
        const bool ok = circle_from_3(on(0.2), on(2.1), on(4.0), {0, 1.2, 0}, c, r, f);
        expect("desk circle: found", ok, 1, 1);
        expect("desk circle: centre", len(c - o), 0, 0.0005);
        expect("desk circle: radius", r, 0.1395, 0.1405);
        expect("desk circle: faces up", f.y, 0.999, 1.0);
        const double k = std::cos(0.7), q = std::sin(0.7);
        auto tilt = [&](double t) { return o + V3{0.1 * std::cos(t), 0.1 * std::sin(t) * q, 0.1 * std::sin(t) * k}; };
        circle_from_3(tilt(0.5), tilt(2.5), tilt(5.0), {0, 1.2, 0}, c, r, f);
        expect("tilted circle: centre", len(c - o), 0, 0.0005);
        expect("tilted circle: radius", r, 0.0995, 0.1005);
        expect("tilted circle: normal tilted 40 deg", std::fabs(f.y), std::cos(0.7) - 0.001, std::cos(0.7) + 0.001);
        expect("3 points in a line: refused", !circle_from_3(o, o + V3{0.1, 0, 0}, o + V3{0.2, 0, 0}, {0, 1, 0}, c, r, f), 1, 1);
    }
    // 8 the cut of a zone in an eye (what the compositor uses): a point of the room seen in an eye, taken back to the
    // zone's flat coordinates, must land where it is on the zone; behind the eye, W < 0.
    {
        // an eye 1.2 m up, looking down 35 deg and turned 20 deg, the Frame's projection (t, b flipped)
        const double pitch = -0.61, yaw = 0.35;
        const V3 eye_at{0.03, 1.2, 0.1};
        // room from eye: yaw about y, then pitch about x; eye from room = its transpose
        const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
        const double R[3][3] = {{cy, sy * sp, sy * cp}, {0, cp, -sp}, {-sy, cy * sp, cy * cp}};
        EyeView e;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) e.rot[i][j] = R[j][i];
        const double at[3] = {eye_at.x, eye_at.y, eye_at.z};
        for (int i = 0; i < 3; ++i) e.pos[i] = -(e.rot[i][0] * at[0] + e.rot[i][1] * at[1] + e.rot[i][2] * at[2]);
        e.l = -1.39, e.r = 0.84, e.t = -1.1, e.b = 0.95;
        auto see = [&](V3 p, double& u, double& v) {
            const V3 q{e.rot[0][0] * p.x + e.rot[0][1] * p.y + e.rot[0][2] * p.z + e.pos[0],
                       e.rot[1][0] * p.x + e.rot[1][1] * p.y + e.rot[1][2] * p.z + e.pos[1],
                       e.rot[2][0] * p.x + e.rot[2][1] * p.y + e.rot[2][2] * p.z + e.pos[2]};
            u = (q.x / -q.z - e.l) / (e.r - e.l), v = (-q.y / -q.z - e.t) / (e.b - e.t);
        };
        auto back = [](const ZoneCut& k, double u, double v, double& x, double& y) {
            const double X = k.h[0][0] * u + k.h[0][1] * v + k.h[0][2], Y = k.h[1][0] * u + k.h[1][1] * v + k.h[1][2];
            const double W = k.h[2][0] * u + k.h[2][1] * v + k.h[2][2];
            x = X / W, y = Y / W;
            return W;
        };
        // the desk rectangle of test 1 (off square a little: 42 x 18 cm, 2 cm lower at the back)
        ZoneCut k;
        expect("cut: rectangle made", zone_cut(r, e, k), 1, 1);
        double worst = 0, wmin = 1e9;
        const double sx[4] = {-1, 1, 1, -1}, sy2[4] = {-1, -1, 1, 1};
        for (int i = 0; i < 4; ++i) {
            double u, v, x, y;
            see(r.corner[i], u, v);
            wmin = std::min(wmin, back(k, u, v, x, y));
            worst = std::max({worst, std::fabs(x - sx[i] * k.hw), std::fabs(y - sy2[i] * k.hh)});
        }
        expect("cut: rectangle corners land on its corners (m)", worst, 0, 1e-6);
        expect("cut: in front, W > 0", wmin > 0, 1, 1);
        {
            double u, v, x, y;
            see((r.corner[0] + r.corner[2]) * 0.5, u, v);
            back(k, u, v, x, y);
            expect("cut: rectangle middle is inside", std::max(std::fabs(x) - k.hw, std::fabs(y) - k.hh) < 0, 1, 1);
            see(r.corner[1] + (r.corner[1] - r.corner[0]) * 0.1, u, v);
            back(k, u, v, x, y);
            expect("cut: 4 cm past the right edge is outside (m)", std::fabs(x) - k.hw, 0.035, 0.05);
        }
        // the tilted circle of test 7, 40 deg
        Zone t;
        t.shape = Shape::Circle, t.centre = {0.2, 0.75, -0.45}, t.radius = 0.08;
        t.facing = unit({0, std::cos(0.7), std::sin(0.7)});
        expect("cut: circle made", zone_cut(t, e, k), 1, 1);
        V3 c, ex, ey;
        zone_frame(t, c, ex, ey);
        worst = 0;
        for (int i = 0; i < 12; ++i) {
            const double a = i * 0.5236;
            for (double f : {0.0, 0.5, 1.0, 1.3}) {
                double u, v, x, y;
                see(c + (ex * std::cos(a) + ey * std::sin(a)) * (t.radius * f), u, v);
                back(k, u, v, x, y);
                worst = std::max(worst, std::fabs(std::sqrt(x * x + y * y) - t.radius * f));
            }
        }
        expect("cut: circle points at their distance from its centre (m)", worst, 0, 1e-6);
        {
            double u, v, x, y;
            see(t.centre, u, v);
            expect("cut: circle centre in front, W > 0", back(k, u, v, x, y) > 0, 1, 1);
            // looking up, above the desk: that pixel's ray meets the desk's plane only behind the eye
            ZoneCut kd;
            zone_cut(r, e, kd);
            see(eye_at + V3{0.1, 0.4, -1.0}, u, v);
            expect("cut: a pixel above the desk: W < 0 (never opens)", back(kd, u, v, x, y) < 0, 1, 1);
            see(r.corner[0], u, v);
            expect("cut: a pixel on the desk: W > 0", back(kd, u, v, x, y) > 0, 1, 1);
        }
        // a zone seen exactly edge on can't be cut: it stays closed
        Zone edge = t;
        edge.centre = eye_at + V3{0, 0, -0.5};
        const V3 fwd{e.rot[2][0], e.rot[2][1], e.rot[2][2]};  // the eye's z axis, in the room
        edge.facing = unit(cross(fwd, {1, 0, 0}));
        edge.centre = eye_at - fwd * 0.5;
        expect("cut: edge on, refused", zone_cut(edge, e, k), 0, 0);
    }
    std::printf("%s\n", fails ? "FAILED" : "all passed");
    return fails != 0;
}
