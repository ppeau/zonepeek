// zonepeek: the zones you draw in VR, saved on the headset, and how they are put back in place.
//
// Coordinates: SteamVR's raw tracking space (TrackingUniverseRawAndUncalibrated, metres, y up): the Frame's own map
// of the room. Measured on the Frame: a recenter leaves it in place (4 mm, the hand's precision) while the standing
// space jumps (12 cm), so zones never use the standing space. Each zone also keeps the id of the room map it was drawn
// in (SteamVR's universe id): in another map its coordinates mean nothing, so it is not shown or cut until redrawn.
//
// When it may have moved:
//  - the play area changed (room setup redone, Quick Calibrate): the saved fingerprint of the play area no longer
//    matches, and the zones stay closed until you realign them (room_moved);
//  - anything else (the Frame lost its map): you see it, and press Realign yourself.
// Realign: you click again, on the real objects, the 2 reference points chosen once after the first zone; every zone
// is turned around the vertical and moved by the same amount (realign_from).
#pragma once
#include <algorithm>
#include <cmath>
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
    Opens opens = Opens::HandInside;
    bool on = true;
    V3 corner[4];
    V3 centre, facing{0, 1, 0};
    double radius = 0;
    unsigned long long universe = 0;  // the room map it was drawn in (0: an old file, drawn in standing space)
    bool here = true;                 // not saved: drawn in the room map in use now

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

// Everything zonepeek saves: the zones, the 2 reference points, the play area they were drawn with.
struct Store {
    std::vector<Zone> zones;
    bool have_refs = false;
    V3 ref[2];
    RoomPrint room;
    // The compositor layer gets the zones each frame in push constants: 256 bytes on the Frame (Adreno 750), 16 per
    // zone and eye plus 32 of settings: 7 zones.
    static constexpr int kMaxZones = 7;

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
