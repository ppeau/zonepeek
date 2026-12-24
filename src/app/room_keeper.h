// The zones and the room they are drawn in: peekengine's room keeper (room/room_keeper.h) says where the room is now.
#pragma once
#include "room/room_keeper.h"
#include "zones/zones.h"

namespace zonepeek {

using peek::RoomKeeper;

// Zones of the fingerprint `room` moved by m (the others are in another room's coordinates: left alone).
inline void move_zones(Store& s, const peek::Rigid& m, unsigned long long room) {
    auto at = [&](V3 p) { const auto q = m.apply(p.x, p.y, p.z); return V3{q[0], q[1], q[2]}; };
    for (Zone& z : s.zones) {
        if (z.room != room) continue;
        const V3 tip = at(z.centre + z.facing);
        for (V3& c : z.corner) c = at(c);
        z.centre = at(z.centre), z.facing = unit(tip - z.centre);
    }
}

}  // namespace zonepeek
