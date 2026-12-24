// zonepeek's panel in the SteamVR dashboard: drawn in software, clicked with the laser pointer, every click applies
// at once. Same look as handpeek's panel (SteamOS-like dark cards, status chips, Inter font, round - / + buttons).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "app/settings.h"
#include "calib/room_card.h"
#include "ui/ui_paint.h"
#include "zones/zones.h"

namespace zonepeek {
using peek::Canvas;
using peek::Rgba;
using peek::UiFonts;
namespace paint = peek::paint;

enum class Action { None, LearnRoom, Calibrate, Toggle, Edit, Cancel, Redraw, Delete, Realign, ZoneOn, ZoneAlways, ZoneHand, FeatherDown, FeatherUp, OpacityDown, OpacityUp,
                    ShowDown, ShowUp, HoldDown, HoldUp, Autostart, Ghost, PcStart, PcRestart, PcPair, PcSetup };

struct PanelStatus {
    int link = 1;         // 0 PC stream here, 1 not known yet / reconnecting, 2 lost
    bool camera = true;   // SteamVR's camera is on (the passthrough needs it)
    bool editing = false; // the zone editor is open
    bool drawn = false;   // ...and the menu was closed once since (the user has been drawing)
    int delete_armed = -1;  // this zone's Delete was pressed once: the next press deletes it
    bool moved = false;   // some zones can't be placed in the room as it is found now: to draw again
    int room = 0;         // finding the room (RoomKeeper::State): 0 nothing learned yet, 1 checking, 2 look around, 3 found,
                          // 4 not found, 5 Handpeek 1 has the cameras, 6 no pictures from the cameras
    bool learning = false;  // found, but more of the room is still being learned
    bool unlearned = false; // there are zones, but too little of the room is learned to find it again
    peek::RoomCard calib;  // the room calibration, shared with Handpeek
    bool calibrating = false;  // it runs in the editor now
    int hands = 0;        // "Hand inside" (HandInside::Chip): 0 no such zone open-able, 1 hands, 2 controllers,
                          // 3 Handpeek 1 has the cameras, 4 waiting for the hand tracker
};

// SteamVR on the PC through vrboot (vrboot_link.h).
struct PcCard {
    bool installed = false, setting_up = false;
    std::string state;      // running, stopped, starting, stopping, not_paired, unreachable, ""
    int restart_armed = 0;  // seconds left to confirm Restart (0: not armed)
};

class ZonesPanel {
public:
    static constexpr int kW = 1440;
    std::string version;  // shown at the bottom, from the install's VERSION file

    // Height for this many zone rows (the panel grows with the list).
    static int height(int zones) { return 870 + peek::RoomCard::kH + 16 + rows_h(zones); }

    // The bar icon, drawn like SteamVR's own and like handpeek's (grey glyph, status square in the lower right
    // corner with a transparent gap and a small glyph cut out of it; badge alpha 0: no square). Glyph: a dashed
    // rectangle being drawn, with its last point.
    static std::vector<uint8_t> icon(int n, Rgba badge) {
        Canvas c(n, n);
        const float s = n / 100.0f;
        glyph(c, 0, 0, s, kIconGlyph);
        if (badge.a) {
            Canvas gap(n, n), mark(n, n);
            paint::rrect(gap, 51 * s, 51 * s, 52 * s, 52 * s, 10 * s, kWhite);
            cut(c, gap);
            paint::rrect(c, 54 * s, 54 * s, 46 * s, 46 * s, 7 * s, badge);
            glyph(mark, 65 * s, 65 * s, 0.3f * s, kWhite);
            cut(c, mark);
        }
        return std::vector<uint8_t>(c.data(), c.data() + static_cast<size_t>(n) * n * 4);
    }
    // The menu picture (256 px), shown tiny in SteamVR's menu: like handpeek's blue ring, it fills the whole picture
    // (10..246) with thick strokes: the dashed rectangle (3 dashes a side) and its corner point, in the accent blue.
    static std::vector<uint8_t> menu_picture() {
        Canvas c(256, 256);
        const Rgba blue{64, 170, 255, 255};  // handpeek's menu blue, and its dark inside
        const float x = 24, y = 24, w = 190, h = 190, r = 13;  // stroke centres; strokes 26 px wide
        paint::rrect(c, x, y, w, h, 10, Rgba{40, 46, 56, 254});
        auto line = [&](float x0, float y0, float x1, float y1) {
            const int k = 3;
            for (int i = 0; i < k; ++i) {
                const float a = (i + 0.18f) / k, b = (i + 0.82f) / k;
                paint::capsule(c, x0 + (x1 - x0) * a, y0 + (y1 - y0) * a, x0 + (x1 - x0) * b, y0 + (y1 - y0) * b, r, blue);
            }
        };
        line(x, y, x + w, y), line(x + w, y, x + w, y + h), line(x + w, y + h, x, y + h), line(x, y + h, x, y);
        paint::circle(c, x + w, y + h, 32, blue);
        return std::vector<uint8_t>(c.data(), c.data() + 256 * 256 * 4);
    }
    static constexpr Rgba kIconGreen{89, 191, 64, 255}, kIconOrange{255, 149, 0, 255}, kIconRed{255, 95, 87, 255}, kIconNone{0, 0, 0, 0},
        kIconGlyph{140, 146, 153, 255};

    const Canvas& draw(const Settings& s, const Store& st, const std::vector<bool>& open_now, const PanelStatus& ps,
                       const PcCard& pc, bool autostart) {
        hits_.clear();
        const int n = static_cast<int>(st.zones.size());
        const int kH = height(n);
        if (c_.height() != kH) c_ = Canvas(kW, kH);
        const UiFonts& f = UiFonts::get();
        c_.fill(0, 0, kW, kH, kBg);
        const float m = 40;
        f.bold.draw(c_, m, 92, "ZONEPEEK", 52, kWhite);

        // status chips
        const Rgba red{255, 107, 107, 255}, amber{229, 179, 59, 255}, green{89, 191, 64, 255};
        const float cy = 120;
        float x = chip(m, cy, "PC link", ps.link == 0 ? green : ps.link == 1 ? amber : red, ps.link == 2 ? red : kText);
        if (!ps.camera || ps.hands == 0)
            x = chip(x, cy, ps.camera ? "Camera" : "Camera off", ps.camera ? green : red, ps.camera ? kText : red);
        else  // a "Hand inside" zone can open: what can open it
            x = chip(x, cy, ps.hands == 1 ? "Hands" : ps.hands == 2 ? "Controllers" : ps.hands == 3 ? "Hands: update Handpeek" : "Hands: starting",
                     ps.hands == 1 ? green : ps.hands == 2 ? kAccent : ps.hands == 3 ? amber : kMuted, kText);
        if (ps.room) {
            static const char* const kRoom[] = {"", "Room: checking", "Room: look around", "Room", "Room: not found", "Room: close Handpeek", "Room: no camera"};
            const bool more = ps.room == 3 && ps.learning;
            x = chip(x, cy, more ? "Room: look around" : kRoom[ps.room],
                     more || ps.room == 2 || ps.room == 5 ? amber : ps.room == 1 ? kAccent : ps.room == 3 ? green : red, kText);
        }
        chip(x, cy, n == 1 ? "1 zone" : std::to_string(n) + " zones", n ? kAccent : kMuted, kText);
        {  // "for Steam Frame" over "by NonameVR", as handpeek
            const float tall = f.bold.cap_height(52), per = f.regular.cap_height(100) / 100;
            const float size = tall / (2.5f * per), cap = per * size, top = cy + (56 - tall) / 2;
            const std::string l1 = "for Steam Frame", l2 = "by NonameVR";
            f.regular.draw(c_, kW - m - f.regular.width(l1, size), top + cap, l1, size, kAccent);
            f.regular.draw(c_, kW - m - f.regular.width(l2, size), top + tall, l2, size, kMuted);
        }

        // zones switch card, with the button that opens the zone editor in VR
        const float cardy = 200, cardh = 120;
        paint::rrect(c_, m, cardy, kW - 2 * m, cardh, 20, kCard);
        const float bw = 300, bx = kW - m - 28 - 104 - 40 - bw, by = cardy + (cardh - 76) / 2;
        if (ps.editing) {  // one big instruction, and the zones' names: nothing else to read
            c_.fill(0, cardy, kW, kH - cardy, kBg);
            const Rgba violet{156, 123, 255, 255};
            const float ch = 440;
            paint::rrect(c_, m - 3, cardy - 3, kW - 2 * m + 6, ch + 6, 26, violet);
            paint::rrect(c_, m, cardy, kW - 2 * m, ch, 24, kCard);
            const float tx = m + 44;
            if (!ps.drawn) {
                f.regular.draw(c_, tx, cardy + 60, "Step 1 of 2", 26, Rgba{240, 236, 255, 255});
                f.bold.draw(c_, tx, cardy + 130, "Close this menu", 60, kWhite);
                f.regular.draw(c_, tx, cardy + 190, "Press the Steam button on your controller.", 31, kMuted);
                f.regular.draw(c_, tx, cardy + 232, "You will see your room. If it is new, a big card guides you first.", 31, kMuted);
                f.regular.draw(c_, tx, cardy + 274, "Then the violet ball on your controller is where each corner goes.", 31, kMuted);
                // the Steam button
                const float sx = kW - m - 190, sy = cardy + 110;
                paint::circle(c_, sx, sy, 70, kButton);
                paint::circle(c_, sx, sy, 30, kWhite);
                paint::circle(c_, sx, sy, 24, kButton);
                paint::circle(c_, sx, sy, 9, kWhite);
                const float lw = f.regular.width("Steam button", 24);
                f.regular.draw(c_, sx - lw / 2, sy + 110, "Steam button", 24, kMuted);
                pill(tx, cardy + ch - 100, 240, 70, "Cancel", kButton, Action::Cancel);
            } else if (ps.calibrating) {
                f.bold.draw(c_, tx, cardy + 130, "Room calibration paused", 60, kWhite);
                f.regular.draw(c_, tx, cardy + 190, "Close this menu to go on.", 31, kMuted);
                pill(tx, cardy + ch - 100, 240, 70, "Cancel", kButton, Action::Cancel);
            } else {
                f.regular.draw(c_, tx, cardy + 60, "Step 2 of 2", 26, Rgba{240, 236, 255, 255});
                f.bold.draw(c_, tx, cardy + 130, "Finished drawing?", 60, kWhite);
                f.regular.draw(c_, tx, cardy + 190, "Done keeps your zones. Cancel puts back the zones you had before.", 31, kMuted);
                f.regular.draw(c_, tx, cardy + 232, "To draw more, just close this menu again.", 31, kMuted);
                pill(tx, cardy + ch - 100, 240, 70, "Done", green, Action::Edit);
                pill(tx + 270, cardy + ch - 100, 240, 70, "Cancel", kButton, Action::Cancel);
            }
            float ly = cardy + ch + 60;
            for (int i = 0; i < n; ++i) {
                double w, h;
                st.zones[i].size_cm(w, h);
                char b[160];
                if (st.zones[i].shape == Shape::Circle) std::snprintf(b, sizeof b, "%s · Circle · %.0f cm", st.zones[i].name.c_str(), w);
                else std::snprintf(b, sizeof b, "%s · Rectangle · %.0f × %.0f cm", st.zones[i].name.c_str(), w, h);
                f.bold.draw(c_, m, ly, b, 28, kWhite);
                ly += 44;
            }
            return c_;
        } else if (n && !(ps.room == 5 && ps.learning) && (ps.room == 1 || ps.room == 2 || ps.room >= 4)) {  // the zones wait for the room to be found
            zone_icon(m + 62, cardy + cardh / 2, 0, 1.0f, ps.room == 1 ? kAccent : amber);
            const char* t = ps.room == 1 ? "Finding your room" : ps.room == 2 ? "Look around your zones" : ps.room == 4 ? "Room not found"
                            : ps.room == 5 ? "Close Handpeek for a moment" : "No pictures from the cameras";
            const char* u = ps.room <= 2 ? "Your zones come back as soon as it is recognised."
                            : ps.room == 4 ? "Look at them from where you drew them, or draw them again." : ps.room == 5
                            ? "It uses the cameras Zonepeek needs to find your room." : "Restart SteamVR if this stays.";
            f.bold.draw(c_, m + 120, cardy + 52, t, 32, ps.room == 1 ? kWhite : amber);
            f.regular.draw(c_, m + 120, cardy + 92, u, 24, kMuted);
            pill(bx, by, bw, 76, "Edit zones", kAccent, Action::Edit);
        } else if (ps.moved) {
            zone_icon(m + 62, cardy + cardh / 2, 0, 1.0f, amber);
            f.bold.draw(c_, m + 120, cardy + 52, "Some zones need redrawing", 32, amber);
            f.regular.draw(c_, m + 120, cardy + 92, "They were drawn in another room. Press Redraw on each.", 24, kMuted);
            pill(bx, by, bw, 76, "Edit zones", kAccent, Action::Edit);
        } else if (n && ps.unlearned) {
            paint::rrect(c_, m - 4, cardy - 4, kW - 2 * m + 8, cardh + 8, 24, amber);
            paint::rrect(c_, m, cardy, kW - 2 * m, cardh, 20, kCard);
            zone_icon(m + 62, cardy + cardh / 2, 0, 1.0f, amber);
            f.bold.draw(c_, m + 120, cardy + 52, "Your room is not learned yet", 32, amber);
            f.regular.draw(c_, m + 120, cardy + 92, "Your zones will be lost when SteamVR restarts.", 24, kMuted);
            pill(bx - 114, by, 222, 76, "Learn room", kAccent, Action::LearnRoom);
            pill(bx + 122, by, 178, 76, "Edit zones", kButton, Action::Edit);
        } else {
            zone_icon(m + 62, cardy + cardh / 2, 0, 1.0f, kAccent);
            f.bold.draw(c_, m + 120, cardy + cardh / 2 + f.bold.cap_height(38) / 2, s.enabled ? "Zones on" : "Zones off", 38, kWhite);
            // (the zones are not cut in the game yet: no "open now" count until they are)
            const std::string sub = n == 0 ? "No zones yet" : std::to_string(n) + (n > 1 ? " zones saved" : " zone saved");
            f.regular.draw(c_, m + 360, cardy + cardh / 2 + f.regular.cap_height(26) / 2, sub, 26, kMuted);
            pill(bx, by, bw, 76, "Edit zones", kAccent, Action::Edit);
        }
        toggle(kW - m - 28 - 104, cardy + (cardh - 58) / 2, s.enabled);
        hits_.push_back({static_cast<int>(kW - m - 28 - 104 - 20), static_cast<int>(cardy), 104 + 40, static_cast<int>(cardh), Action::Toggle, -1});

        // the zones: one row each
        const float zy = cardy + cardh + 16, rh = 104, zh = rows_h(n);
        paint::rrect(c_, m, zy, kW - 2 * m, zh, 20, kCard);
        if (n == 0) {
            f.regular.draw(c_, m + 40, zy + zh / 2 + f.regular.cap_height(27) / 2,
                           "Press Edit zones, then draw each zone in passthrough with the controller.", 27, kMuted);
        }
        for (int i = 0; i < n; ++i) {
            const Zone& z = st.zones[i];
            const float ry = zy + 12 + i * rh;
            if (i) paint::rrect(c_, m + 24, ry, kW - 2 * m - 48, 2, 1, kButton);
            const bool o = i < static_cast<int>(open_now.size()) && open_now[i];
            paint::circle(c_, m + 40, ry + rh / 2, 9, !z.here ? amber : o ? green : kMuted);
            zone_icon(m + 96, ry + rh / 2, z.shape == Shape::Circle, 0.8f, kText);
            f.bold.draw(c_, m + 150, ry + 46, fit(z.name, 30, 460), 30, kWhite);
            double w, h;
            z.size_cm(w, h);
            char sz[64];
            if (z.shape == Shape::Circle) std::snprintf(sz, sizeof sz, "Circle · %.0f cm", w);
            else std::snprintf(sz, sizeof sz, "Rectangle · %.0f × %.0f cm", w, h);
            const char* state = !z.here ? (ps.moved ? " · redraw it here" : " · waiting for the room") : !z.on ? " · off" : "";
            f.regular.draw(c_, m + 150, ry + 82, std::string(sz) + state, 23, !z.here ? amber : kMuted);
            seg2(m + 540, ry + (rh - 64) / 2, 380, 64, z.opens == Opens::Always ? 0 : 1, i);
            row_button(m + 950, ry + (rh - 64) / 2, 190, 64, "Redraw", kButton, kWhite, Action::Redraw, i);
            const bool armed = ps.delete_armed == i;
            row_button(m + 1160, ry + (rh - 64) / 2, 160, 64, armed ? "Sure?" : "Delete", armed ? Rgba{200, 60, 60, 255} : kButton,
                       armed ? kWhite : red, Action::Delete, i);
        }

        // tiles: how the zones open and close
        const float ty = zy + zh + 16, th = 150, gap = 16, tw = (kW - 2 * m - 3 * gap) / 4;
        auto col = [&](int i) { return m + i * (tw + gap); };
        tile(col(0), ty, tw, th, "EDGE FADE", std::to_string(s.feather_pct), "%", Action::FeatherDown, Action::FeatherUp);
        tile(col(1), ty, tw, th, "OPACITY", std::to_string(s.opacity_pct), "%", Action::OpacityDown, Action::OpacityUp);
        tile(col(2), ty, tw, th, "SHOW AFTER", std::to_string(s.show_after_ms), "ms", Action::ShowDown, Action::ShowUp);
        {
            char b[16];
            std::snprintf(b, sizeof b, s.hold_ms % 1000 ? "%.1f" : "%.0f", s.hold_ms / 1000.0);
            tile(col(3), ty, tw, th, "HOLD WHEN LOST", b, "s", Action::HoldDown, Action::HoldUp);
        }
        // (no Quit button: "Close" in Zonepeek's menu in the dashboard's bar quits it)
        // "Start with SteamVR" and "Glowing zones" side by side, as handpeek's "Glowing hands"
        const float ay = ty + th + gap, ah = 84, hw = (kW - 2 * m - gap) / 2, gx = m + hw + gap;
        paint::rrect(c_, m, ay, hw, ah, 20, kCard);
        f.bold.draw(c_, m + 32, ay + ah / 2 + f.bold.cap_height(30) / 2, "Start with SteamVR", 30, kWhite);
        toggle(m + hw - 28 - 104, ay + (ah - 58) / 2, autostart);
        hits_.push_back({static_cast<int>(m), static_cast<int>(ay), static_cast<int>(hw), static_cast<int>(ah), Action::Autostart, -1});
        paint::rrect(c_, gx, ay, hw, ah, 20, kCard);
        f.bold.draw(c_, gx + 32, ay + ah / 2 + f.bold.cap_height(30) / 2, "Glowing zones", 30, kWhite);
        toggle(gx + hw - 28 - 104, ay + (ah - 58) / 2, s.ghost_zones);
        hits_.push_back({static_cast<int>(gx), static_cast<int>(ay), static_cast<int>(hw), static_cast<int>(ah), Action::Ghost, -1});

        const float ry = ay + ah + 16;
        float b[4];
        if (ps.calib.draw(c_, m, ry, kW - 2 * m, b))
            hits_.push_back({static_cast<int>(b[0]) - 10, static_cast<int>(b[1]) - 10, static_cast<int>(b[2]) + 20, static_cast<int>(b[3]) + 20, Action::Calibrate, -1});
        const float py = ry + peek::RoomCard::kH + 16;
        pc_card(m, py, kW - 2 * m, 124, pc, ps.link == 0);

        if (!version.empty()) {
            const std::string v = "Version: " + (version[0] == 'v' ? version.substr(1) : version);
            f.regular.draw(c_, kW - 40 - f.regular.width(v, 22), kH - 30, v, 22, kMuted);
        }
        const char* warn = ps.link == 2 ? "Not connected to SteamVR on the PC" : !ps.camera ? "Camera off: turn it on in SteamVR settings" : nullptr;
        if (warn) f.regular.draw(c_, m, py + 124 + 52, warn, 28, red);
        return c_;
    }

    // What was clicked at (x, y) (pixels, y down) and on which zone row (-1: none).
    Action hit(int x, int y, int& zone) const {
        for (const auto& h : hits_)
            if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) return zone = h.i, h.a;
        zone = -1;
        return Action::None;
    }
    int height_now() const { return c_.height(); }

    // Make c transparent wherever m is drawn.
    static void cut(Canvas& c, const Canvas& m) {
        uint8_t* p = c.pixels();
        const uint8_t* q = m.data();
        for (size_t i = 0, e = static_cast<size_t>(c.width()) * c.height(); i < e; ++i)
            p[i * 4 + 3] = static_cast<uint8_t>(p[i * 4 + 3] * (255 - q[i * 4 + 3]) / 255);
    }

private:
    static constexpr Rgba kBg{14, 20, 27, 255}, kCard{31, 35, 41, 255}, kButton{42, 48, 56, 255}, kText{220, 222, 223, 255},
        kMuted{139, 146, 154, 255}, kWhite{255, 255, 255, 255}, kAccent{26, 159, 255, 255}, kTrack{61, 68, 80, 255};
    struct Hit {
        int x, y, w, h;
        Action a;
        int i;
    };
    static int rows_h(int zones) { return std::max(1, zones) * 104 + 24; }

    // The glyph of icon B in a 0..80 box at (ox, oy), scale s: a dashed rectangle and the point being placed.
    static void glyph(Canvas& c, float ox, float oy, float s, Rgba col) {
        const float x = ox + 6 * s, y = oy + 10 * s, w = 64 * s, h = 58 * s, t = 7 * s, dash = 7 * s;
        auto line = [&](float x0, float y0, float x1, float y1) {
            const float L = std::hypot(x1 - x0, y1 - y0);
            const int k = std::max(1, static_cast<int>(std::round(L / (2 * dash))));
            for (int i = 0; i < k; ++i) {
                const float a = (i + 0.25f) / k, b = (i + 0.75f) / k;
                paint::capsule(c, x0 + (x1 - x0) * a, y0 + (y1 - y0) * a, x0 + (x1 - x0) * b, y0 + (y1 - y0) * b, t / 2, col);
            }
        };
        line(x, y, x + w, y), line(x + w, y, x + w, y + h), line(x + w, y + h, x, y + h), line(x, y + h, x, y);
        paint::rrect(c, ox + 58 * s, oy + 56 * s, 22 * s, 22 * s, 11 * s, col);
    }

    std::string fit(const std::string& t, float size, float room) const {
        const UiFonts& f = UiFonts::get();
        if (f.bold.width(t, size) <= room) return t;
        std::string s = t;
        while (!s.empty() && f.bold.width(s + "…", size) > room) s.pop_back();
        return s + "…";
    }
    void pc_card(float x, float y, float w, float h, const PcCard& pc, bool streaming) {
        const UiFonts& f = UiFonts::get();
        const Rgba green{52, 199, 89, 255}, amber{229, 179, 59, 255}, red{255, 107, 107, 255};
        paint::rrect(c_, x, y, w, h, 20, kCard);
        std::string title, sub, label;
        Rgba fill = kAccent;
        Action a = Action::None;
        if (pc.setting_up) {
            title = "Setting up vrboot…", sub = "Its panel appears in the dashboard";
        } else if (!pc.installed) {
            title = "SteamVR on the PC", sub = "Start or restart it from here with vrboot", label = "Set up", a = Action::PcSetup;
        } else if (pc.state == "running") {
            title = streaming ? "SteamVR on the PC: running" : "SteamVR running, not linked";
            sub = "Restart it if the PC stream doesn't come back";
            label = pc.restart_armed ? "Again (" + std::to_string(pc.restart_armed) + ")" : "Restart";
            fill = pc.restart_armed ? amber : kAccent, a = Action::PcRestart;
        } else if (pc.state == "stopped") {
            title = "SteamVR on the PC: stopped", sub = "Start it from here", label = "Start", fill = green, a = Action::PcStart;
        } else if (pc.state == "starting" || pc.state == "stopping") {
            title = "SteamVR on the PC: " + pc.state + "…", sub = "This takes up to a minute";
        } else if (pc.state == "unreachable") {
            title = "PC not reachable", sub = "Is vrboot running on the PC?";
        } else {
            title = "Pair with your PC", sub = "Get vrboot on the PC: github.com/ppeau/vrboot", label = "Pair", a = Action::PcPair;
        }
        const Rgba dot = pc.state == "running" ? (streaming ? green : amber) : pc.state == "stopped" || pc.state == "unreachable" ? red : kMuted;
        paint::circle(c_, x + 34, y + 46, 9, pc.installed && !pc.setting_up ? dot : kMuted);
        f.bold.draw(c_, x + 56, y + 56, title, 29, kWhite);
        f.regular.draw(c_, x + 56, y + 98, sub, 24, kMuted);
        if (a == Action::None) return;
        const float bw = 190, bh = 76, bx = x + w - bw - 22, by = y + (h - bh) / 2;
        paint::rrect(c_, bx, by, bw, bh, bh / 2, fill);
        const float lw = f.bold.width(label, 30);
        f.bold.draw(c_, bx + (bw - lw) / 2, by + bh / 2 + f.bold.cap_height(30) / 2, label, 30, kWhite);
        hits_.push_back({static_cast<int>(bx) - 10, static_cast<int>(by) - 10, static_cast<int>(bw) + 20, static_cast<int>(bh) + 20, a, -1});
    }
    float chip(float x, float y, const std::string& label, Rgba dot, Rgba text) {
        const UiFonts& f = UiFonts::get();
        const float h = 56, w = 22 + 16 + 12 + f.regular.width(label, 27) + 24;
        paint::rrect(c_, x, y, w, h, h / 2, kCard);
        paint::circle(c_, x + 22 + 8, y + h / 2, 8, dot);
        f.regular.draw(c_, x + 22 + 16 + 12, y + h / 2 + f.regular.cap_height(27) / 2, label, 27, text);
        return x + w + 14;
    }
    // a zone's shape: 0 rectangle, 1 circle (outlines)
    void zone_icon(float cx, float cy, int shape, float k, Rgba col) {
        const float t = 5 * k;
        if (shape == 0) {
            paint::rrect(c_, cx - 26 * k, cy - 18 * k, 52 * k, 36 * k, 8 * k, col);
            paint::rrect(c_, cx - 26 * k + t, cy - 18 * k + t, 52 * k - 2 * t, 36 * k - 2 * t, 5 * k, kCard);
        } else {
            paint::circle(c_, cx, cy, 22 * k, col);
            paint::circle(c_, cx, cy, 22 * k - t, kCard);
        }
    }
    void pill(float x, float y, float w, float h, const std::string& label, Rgba fill, Action a) {
        const UiFonts& f = UiFonts::get();
        paint::rrect(c_, x, y, w, h, h / 2, fill);
        const float lw = f.bold.width(label, 30);
        f.bold.draw(c_, x + (w - lw) / 2, y + h / 2 + f.bold.cap_height(30) / 2, label, 30, kWhite);
        hits_.push_back({static_cast<int>(x) - 10, static_cast<int>(y) - 10, static_cast<int>(w) + 20, static_cast<int>(h) + 20, a, -1});
    }
    void row_button(float x, float y, float w, float h, const std::string& label, Rgba fill, Rgba text, Action a, int zone) {
        const UiFonts& f = UiFonts::get();
        paint::rrect(c_, x, y, w, h, h / 2, fill);
        const float lw = f.bold.width(label, 26);
        f.bold.draw(c_, x + (w - lw) / 2, y + h / 2 + f.bold.cap_height(26) / 2, label, 26, text);
        hits_.push_back({static_cast<int>(x), static_cast<int>(y), static_cast<int>(w), static_cast<int>(h), a, zone});
    }
    void seg2(float x, float y, float w, float h, int mode, int zone) {
        const UiFonts& f = UiFonts::get();
        paint::rrect(c_, x, y, w, h, h / 2, kButton);
        const char* label[2] = {"Always open", "Hand inside"};
        const Action act[2] = {Action::ZoneAlways, Action::ZoneHand};
        for (int i = 0; i < 2; ++i) {
            const float sx = x + i * w / 2;
            if (mode == i) paint::rrect(c_, sx + 5, y + 5, w / 2 - 10, h - 10, (h - 10) / 2, kAccent);
            const float tw = f.regular.width(label[i], 25);
            f.regular.draw(c_, sx + (w / 2 - tw) / 2, y + h / 2 + f.regular.cap_height(25) / 2, label[i], 25, mode == i ? kWhite : kText);
            hits_.push_back({static_cast<int>(sx), static_cast<int>(y), static_cast<int>(w / 2), static_cast<int>(h), act[i], zone});
        }
    }
    void toggle(float x, float y, bool on) {
        const float w = 104, h = 58;
        paint::rrect(c_, x, y, w, h, h / 2, on ? kAccent : kTrack);
        paint::circle(c_, on ? x + w - h / 2 : x + h / 2, y + h / 2, h / 2 - 5, kWhite);
    }
    void round_button(float cx, float cy, bool plus, Action a) {
        paint::circle(c_, cx, cy, 36, kButton);
        paint::rrect(c_, cx - 13, cy - 2.5f, 26, 5, 2.5f, kWhite);
        if (plus) paint::rrect(c_, cx - 2.5f, cy - 13, 5, 26, 2.5f, kWhite);
        hits_.push_back({static_cast<int>(cx) - 48, static_cast<int>(cy) - 48, 96, 96, a, -1});
    }
    void tile(float x, float y, float w, float h, const std::string& label, const std::string& value, const std::string& unit,
              Action down, Action up) {
        const UiFonts& f = UiFonts::get();
        paint::rrect(c_, x, y, w, h, 20, kCard);
        f.regular.draw(c_, x + 26, y + 46, label, 25, kMuted);
        const float rowy = y + 100;
        round_button(x + 20 + 36, rowy, false, down);
        round_button(x + w - 20 - 36, rowy, true, up);
        const float room = w - 2 * (20 + 72 + 12), uw = unit.empty() ? 0 : 6 + f.regular.width(unit, 24);
        float vs = 46;
        while (vs > 30 && f.bold.width(value, vs) + uw > room) vs -= 2;
        const float vw = f.bold.width(value, vs), vx = x + (w - vw - uw) / 2, vb = rowy + f.bold.cap_height(vs) / 2;
        f.bold.draw(c_, vx, vb, value, vs, kWhite);
        if (!unit.empty()) f.regular.draw(c_, vx + vw + 6, vb, unit, 24, kMuted);
    }

    Canvas c_{kW, 870 + 128};
    std::vector<Hit> hits_;
};

}  // namespace zonepeek
