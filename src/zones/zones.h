// zonepeek: the zones you draw in VR, saved on the headset, and how they are put back in place.
//
// Coordinates: SteamVR's raw tracking space (TrackingUniverseRawAndUncalibrated, metres, y up): the Frame's own map
// of the room. Measured on the Frame: a recenter leaves it in place (4 mm, the hand's precision) while the standing
// space jumps (12 cm), so zones never use the standing space. A SteamVR restart moves the raw space too, and SteamVR's
// own room id (universe id) changes even when nothing moved: zones are saved in the space of the room's fingerprint
// (Zone::room), and app/room_keeper.h finds with the cameras where that is now.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>

namespace zonepeek {

struct V3 {
    double x = 0, y = 0, z = 0;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
inline double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double len(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 unit(V3 a) {
    const double l = len(a);
    return l > 1e-9 ? a * (1 / l) : V3{0, 1, 0};
}

enum class Shape { Rect, Circle };
enum class Opens { Always, HandInside };

// A rectangle is the 4 corners you clicked, in order (they need not be a perfect rectangle); a circle is its centre,
// its radius and the direction it faces (its plane's normal, on your side), from 3 points clicked on its edge.
struct Zone {
    int id = 0;
    std::string name;  // "Zone 1" unless renamed
    Shape shape = Shape::Rect;
    Opens opens = Opens::Always;
    bool on = true;
    V3 corner[4];
    V3 centre, facing{0, 1, 0};
    double radius = 0;
    unsigned long long room = 0;      // the fingerprint its coordinates belong to (0: a file from before them)
    unsigned long long universe = 0;  // SteamVR's room id when it was drawn (only used while room is 0)
    bool here = true;                 // not saved: its room is found, so it can be shown and cut

    // Size for the panel, in cm: width x height (rectangle: the mean of opposite sides), or the diameter.
    void size_cm(double& w, double& h) const {
        if (shape == Shape::Circle) {
            w = h = 200 * radius;
            return;
        }
        w = 50 * (len(corner[1] - corner[0]) + len(corner[2] - corner[3]));
        h = 50 * (len(corner[3] - corner[0]) + len(corner[2] - corner[1]));
    }
};

// The circle through 3 points (any tilt: a desk, a wall, a slanted screen). Its normal points to `viewer`'s side.
// false if the points are almost in a line (no circle, or a huge one).
inline bool circle_from_3(V3 p1, V3 p2, V3 p3, V3 viewer, V3& centre, double& radius, V3& facing) {
    const V3 a = p1 - p3, b = p2 - p3, n = cross(a, b);
    const double nn = dot(n, n);
    if (nn < 1e-8 || len(a) < 0.01 || len(b) < 0.01 || len(p1 - p2) < 0.01) return false;
    centre = p3 + cross(b * dot(a, a) - a * dot(b, b), n) * (1 / (2 * nn));
    radius = len(p1 - centre);
    if (radius > 3) return false;
    facing = unit(n);
    if (dot(facing, viewer - centre) < 0) facing = facing * -1;
    return true;
}

// The play area as SteamVR describes it in standing space (its 4 corners): what room_moved compares.
struct RoomPrint {
    bool have = false;
    V3 corner[4];
};
// The play area moved or changed shape by more than 3 cm at a corner since the zones were saved.
inline bool room_moved(const RoomPrint& saved, const RoomPrint& now) {
    if (!saved.have || !now.have) return false;  // nothing to compare: assume it is the same room
    for (int i = 0; i < 4; ++i)
        if (len(saved.corner[i] - now.corner[i]) > 0.03) return true;
    return false;
}

// A move of the whole room: turn by `yaw` (radians) around the vertical through `pivot`, then move by `shift`.
struct Move {
    double yaw = 0;
    V3 pivot, shift;
    V3 apply(V3 p) const {
        const V3 d = p - pivot;
        const double c = std::cos(yaw), s = std::sin(yaw);
        return V3{pivot.x + c * d.x + s * d.z, pivot.y + d.y, pivot.z - s * d.x + c * d.z} + shift;
    }
    V3 turn(V3 v) const {  // a direction: turned only
        const double c = std::cos(yaw), s = std::sin(yaw);
        return {c * v.x + s * v.z, v.y, -s * v.x + c * v.z};
    }
};

// The move that takes the 2 saved reference points (a1, a2) to where you clicked them now (b1, b2). Turns around the
// vertical only (the floor stays level). "" if it is fine, else why not (nothing is moved then).
inline std::string realign_from(V3 a1, V3 a2, V3 b1, V3 b2, Move& m) {
    const V3 da{a2.x - a1.x, 0, a2.z - a1.z}, db{b2.x - b1.x, 0, b2.z - b1.z};
    if (len(da) < 0.2) return "The reference points are too close together: set them again, at least 20 cm apart.";
    if (std::fabs(len(a2 - a1) - len(b2 - b1)) > 0.05)
        return "The 2 points you clicked are not as far apart as the saved ones: click the same spots, in the same order.";
    m.yaw = std::atan2(da.x * db.z - da.z * db.x, da.x * db.x + da.z * db.z) * -1;
    m.pivot = (a1 + a2) * 0.5;
    m.shift = (b1 + b2) * 0.5 - m.pivot;
    return "";
}
inline void move_zone(Zone& z, const Move& m) {
    for (V3& c : z.corner) c = m.apply(c);
    z.centre = m.apply(z.centre), z.facing = m.turn(z.facing);
}

// ---- A zone as the compositor cuts it (engine tools/holes/gen_holes_spv.py): for one eye, the homography from the
// eye picture's uv (0..1, v down) to the zone's own flat coordinates in metres from its centre, where a rectangle is
// |x| <= hw, |y| <= hh and a circle x^2 + y^2 <= r^2. W (the third row) is > 0 in front of the eye.
struct EyeView {
    double rot[3][3];  // eye from room (raw tracking space): q = rot * p + pos
    double pos[3];
    double l, r, t, b;  // tangents of the picture's edges (the Frame's raw projection with t and b flipped)
};
struct ZoneCut {
    double h[3][3];      // uv -> zone
    double hw = 0, hh = 0;  // rectangle: half width, half height; circle: radius, -1
};

// Solves a 3x3 or 8x8 system in place (Gaussian elimination with pivoting). false if singular.
template <int N>
inline bool solve(double a[N][N + 1], double x[N]) {
    for (int c = 0; c < N; ++c) {
        int p = c;
        for (int r = c + 1; r < N; ++r)
            if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
        if (std::fabs(a[p][c]) < 1e-12) return false;
        for (int k = 0; k <= N; ++k) std::swap(a[c][k], a[p][k]);
        for (int r = 0; r < N; ++r) {
            if (r == c) continue;
            const double f = a[r][c] / a[c][c];
            for (int k = c; k <= N; ++k) a[r][k] -= f * a[c][k];
        }
    }
    for (int c = 0; c < N; ++c) x[c] = a[c][N] / a[c][c];
    return true;
}
inline bool invert3(const double m[3][3], double out[3][3]) {
    const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                       m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    if (std::fabs(det) < 1e-15) return false;
    const double k = 1 / det;
    out[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * k, out[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * k;
    out[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * k, out[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * k;
    out[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * k, out[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * k;
    out[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * k, out[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * k;
    out[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * k;
    return true;
}
inline void mul3(const double a[3][3], const double b[3][3], double out[3][3]) {
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
}

// The zone's flat frame: centre, 2 axes in its plane. A drawn rectangle is 4 points that may be a little off a
// plane and off square: its plane goes through their middle, across its diagonals.
inline void zone_frame(const Zone& z, V3& c, V3& ex, V3& ey) {
    if (z.shape == Shape::Circle) {
        c = z.centre;
        const V3 n = unit(z.facing);
        const V3 any = std::fabs(n.y) < 0.9 ? V3{0, 1, 0} : V3{1, 0, 0};
        ex = unit(cross(any, n)), ey = cross(n, ex);
        return;
    }
    c = (z.corner[0] + z.corner[1] + z.corner[2] + z.corner[3]) * 0.25;
    V3 n = unit(cross(z.corner[2] - z.corner[0], z.corner[3] - z.corner[1]));
    if (dot(n, z.facing) < 0) n = n * -1;
    const V3 along = (z.corner[1] - z.corner[0]) + (z.corner[2] - z.corner[3]);
    ex = unit(along - n * dot(along, n)), ey = cross(n, ex);
}

// The cut of zone z for one eye. false if it can't be made (a degenerate zone or view): then the zone stays closed.
inline bool zone_cut(const Zone& z, const EyeView& e, ZoneCut& out) {
    V3 c, ex, ey;
    zone_frame(z, c, ex, ey);
    // plane (x, y, 1) -> eye q = rot*(c + x ex + y ey) + pos
    auto turn = [&](V3 v) { return V3{e.rot[0][0] * v.x + e.rot[0][1] * v.y + e.rot[0][2] * v.z, e.rot[1][0] * v.x + e.rot[1][1] * v.y + e.rot[1][2] * v.z,
                                      e.rot[2][0] * v.x + e.rot[2][1] * v.y + e.rot[2][2] * v.z}; };
    const V3 qx = turn(ex), qy = turn(ey), qc = turn(c) + V3{e.pos[0], e.pos[1], e.pos[2]};
    const double M[3][3] = {{qx.x, qy.x, qc.x}, {qx.y, qy.y, qc.y}, {qx.z, qy.z, qc.z}};
    // eye q -> (u w, v w, w) with w = -q.z: u = (q.x/-q.z - l)/(r - l), v = (-q.y/-q.z - t)/(b - t)
    const double K[3][3] = {{1 / (e.r - e.l), 0, e.l / (e.r - e.l)}, {0, -1 / (e.b - e.t), e.t / (e.b - e.t)}, {0, 0, -1}};
    double fwd[3][3], inv[3][3];
    mul3(K, M, fwd);
    if (!invert3(fwd, inv)) return false;  // seen exactly edge on
    if (z.shape == Shape::Circle) {
        std::memcpy(out.h, inv, sizeof inv);
        out.hw = z.radius, out.hh = -1;
    } else {
        // the 4 corners in the plane -> a rectangle of the mean sizes: a 2D homography G (g22 = 1)
        double w, h;
        z.size_cm(w, h);
        out.hw = w / 200, out.hh = h / 200;
        const double to[4][2] = {{-out.hw, -out.hh}, {out.hw, -out.hh}, {out.hw, out.hh}, {-out.hw, out.hh}};
        double A[8][9];
        for (int i = 0; i < 4; ++i) {
            const V3 d = z.corner[i] - c;
            const double x = dot(d, ex), y = dot(d, ey), X = to[i][0], Y = to[i][1];
            const double r1[9] = {x, y, 1, 0, 0, 0, -X * x, -X * y, X}, r2[9] = {0, 0, 0, x, y, 1, -Y * x, -Y * y, Y};
            std::memcpy(A[2 * i], r1, sizeof r1), std::memcpy(A[2 * i + 1], r2, sizeof r2);
        }
        double g[8];
        if (!solve<8>(A, g)) return false;
        const double G[3][3] = {{g[0], g[1], g[2]}, {g[3], g[4], g[5]}, {g[6], g[7], 1}};
        mul3(G, inv, out.h);
    }
    // scaled for float precision (a positive scale keeps W's sign)
    double n = 0;
    for (auto& row : out.h)
        for (double v : row) n = std::max(n, std::fabs(v));
    if (n <= 0) return false;
    for (auto& row : out.h)
        for (double& v : row) v /= n;
    return true;
}

// Everything zonepeek saves: the zones, the 2 reference points, the play area they were drawn with.
struct Store {
    std::vector<Zone> zones;
    bool have_refs = false;
    V3 ref[2];
    RoomPrint room;
    // The compositor layer gets the zones each frame in push constants: 256 bytes on the Frame (Adreno 750), the
    // most its GPU takes, shared with Handpeek's hands: 4 zones.
    static constexpr int kMaxZones = 4;

    int next_id() const {
        int n = 0;
        for (const Zone& z : zones) n = std::max(n, z.id);
        return n + 1;
    }
    // Moves every zone and the reference points (after a realign).
    void move_all(const Move& m) {
        for (Zone& z : zones) move_zone(z, m);
        for (V3& r : ref) r = m.apply(r);
    }

    // Text, one line each: "room x z ..." (8 numbers), "ref x y z" (twice), "zone id shape opens on <numbers> name".
    std::string save() const {
        std::string s;
        char b[512];
        auto put = [&](const V3& v) {
            std::snprintf(b, sizeof b, " %.4f %.4f %.4f", v.x, v.y, v.z);
            s += b;
        };
        if (room.have) {
            s += "room";
            for (const V3& c : room.corner) put(c);
            s += "\n";
        }
        if (have_refs)
            for (const V3& r : ref) s += "ref", put(r), s += "\n";
        for (const Zone& z : zones) {
            std::snprintf(b, sizeof b, "zone %d %s %s %d", z.id, z.shape == Shape::Rect ? "rect" : "circle",
                          z.opens == Opens::Always ? "always" : "hand", z.on ? 1 : 0);
            s += b;
            if (z.shape == Shape::Rect)
                for (const V3& c : z.corner) put(c);
            else {
                put(z.centre), put(z.facing);
                std::snprintf(b, sizeof b, " %.4f", z.radius);
                s += b;
            }
            s += " " + z.name + "\n";
            std::snprintf(b, sizeof b, "map %d %llu\n", z.id, z.universe);
            s += b;
            if (z.room) std::snprintf(b, sizeof b, "print %d %llu\n", z.id, z.room), s += b;
        }
        return s;
    }
    // Reads what save() wrote; lines it doesn't understand are skipped. false if nothing could be read.
    bool load(const std::string& text) {
        *this = Store{};
        size_t from = 0;
        int refs = 0;
        while (from < text.size()) {
            size_t to = text.find('\n', from);
            if (to == std::string::npos) to = text.size();
            const std::string line = text.substr(from, to - from);
            from = to + 1;
            double v[12];
            int n = 0;
            if (std::sscanf(line.c_str(), "room %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf%n", &v[0], &v[1], &v[2], &v[3],
                            &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10], &v[11], &n) == 12) {
                for (int i = 0; i < 4; ++i) room.corner[i] = {v[3 * i], v[3 * i + 1], v[3 * i + 2]};
                room.have = true;
            } else if (unsigned long long u = 0; std::sscanf(line.c_str(), "map %d %llu", &n, &u) == 2) {
                for (Zone& z : zones)
                    if (z.id == n) z.universe = u;
            } else if (std::sscanf(line.c_str(), "print %d %llu", &n, &u) == 2) {
                for (Zone& z : zones)
                    if (z.id == n) z.room = u;
            } else if (refs < 2 && std::sscanf(line.c_str(), "ref %lf %lf %lf", &v[0], &v[1], &v[2]) == 3) {
                ref[refs++] = {v[0], v[1], v[2]};
            } else if (line.rfind("zone ", 0) == 0 && static_cast<int>(zones.size()) < kMaxZones) {
                Zone z;
                char shape[16], opens[16];
                int on = 1;
                if (std::sscanf(line.c_str(), "zone %d %15s %15s %d%n", &z.id, shape, opens, &on, &n) != 4) continue;
                z.shape = std::string(shape) == "circle" ? Shape::Circle : Shape::Rect;
                z.opens = std::string(opens) == "always" ? Opens::Always : Opens::HandInside;
                z.on = on != 0;
                const char* rest = line.c_str() + n;
                int m = 0;
                if (z.shape == Shape::Rect) {
                    if (std::sscanf(rest, "%lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf%n", &v[0], &v[1], &v[2], &v[3], &v[4],
                                    &v[5], &v[6], &v[7], &v[8], &v[9], &v[10], &v[11], &m) != 12)
                        continue;
                    for (int i = 0; i < 4; ++i) z.corner[i] = {v[3 * i], v[3 * i + 1], v[3 * i + 2]};
                } else {
                    if (std::sscanf(rest, "%lf %lf %lf %lf %lf %lf %lf%n", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &m) != 7)
                        continue;
                    z.centre = {v[0], v[1], v[2]}, z.facing = unit({v[3], v[4], v[5]}), z.radius = v[6];
                }
                std::string name = rest + m;
                while (!name.empty() && name.front() == ' ') name.erase(0, 1);
                z.name = name.empty() ? "Zone " + std::to_string(z.id) : name;
                zones.push_back(z);
            }
        }
        have_refs = refs == 2;
        return room.have || have_refs || !zones.empty();
    }
};

}  // namespace zonepeek
