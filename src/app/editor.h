// The zone editor's pictures: each zone as a glowing violet outline (the colour of handpeek's glowing hands) on a
// flat overlay placed on the zone in the room, and the toolbar that floats in front of you while you edit.
#pragma once
#include "room/room_finder.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "ui/ui_paint.h"
#include "zones/zones.h"

namespace zonepeek {
using peek::Canvas;
using peek::Rgba;
using peek::UiFonts;
namespace paint = peek::paint;

// handpeek's glowing hands: violet, the edge mixed 85 % to white. Only the outline is drawn, at full strength: a bright
// line with a solid violet rim, no haze inside or around it, so you see clearly through the hole.
constexpr Rgba kGhost{156, 123, 255, 255}, kGhostEdge{240, 236, 255, 255};

// Where an outline's overlay goes: its centre and axes in the room (x right, y up on the picture, n towards you), and
// its size in metres. Points on the overlay are (x, y) in metres from its centre.
struct Frame {
    V3 c, x, y, n;
    double w = 0, h = 0;
    double px(V3 p) const { return dot(p - c, x); }
    double py(V3 p) const { return dot(p - c, y); }
};

// A frame for these points (the corners clicked so far), facing `toward` (the head).
inline Frame frame_for(const std::vector<V3>& pts, V3 toward) {
    Frame f;
    V3 c;
    for (const V3& p : pts) c = c + p;
    c = c * (1.0 / std::max<size_t>(1, pts.size()));
    V3 n = unit(toward - c);
    if (pts.size() >= 3) {  // the plane of the corners
        const V3 m = cross(pts[1] - pts[0], pts.back() - pts[0]);
        if (len(m) > 1e-4) n = unit(m) * (dot(m, toward - c) >= 0 ? 1.0 : -1.0);
    }
    V3 x = pts.size() >= 2 ? pts[1] - pts[0] : cross(V3{0, 1, 0}, n);
    x = x - n * dot(x, n);
    if (len(x) < 1e-4) x = cross(V3{0, 1, 0}, n);
    if (len(x) < 1e-4) x = {1, 0, 0};
    f.c = c, f.n = n, f.x = unit(x), f.y = cross(f.n, f.x);
    return f;
}

// The outline of a zone (or of the one being drawn) as a picture for its overlay.
//   pts: the corners (rectangle) or {centre} (circle, with radius); closed: the outline goes round;
//   dashed_last: the last side is dashed (the corner that follows the controller); label: text above it.
class Outline {
public:
    static constexpr int kPx = 768;         // the picture's size, pixels
    static constexpr double kMargin = 0.05;  // room around the shape, metres
    static constexpr double kLabel = 0.05;   // room for the label above, metres
    Canvas pic{4, 4};
    Frame f;

    void draw(const std::vector<V3>& pts, double radius, bool closed, bool dashed_last, const std::string& label, V3 head,
              int selected_corner = -1) {
        const bool circle = radius > 0;
        if (circle) {
            f = frame_for({pts[0]}, head);
        } else {
            f = frame_for(pts, head);
        }
        // the shape on the plane
        std::vector<double> X, Y;
        if (circle) {
            X = {-radius, radius}, Y = {-radius, radius};
        } else {
            for (const V3& p : pts) X.push_back(f.px(p)), Y.push_back(f.py(p));
        }
        const double x0 = *std::min_element(X.begin(), X.end()) - kMargin, x1 = *std::max_element(X.begin(), X.end()) + kMargin;
        const double y0 = *std::min_element(Y.begin(), Y.end()) - kMargin,
                     y1 = *std::max_element(Y.begin(), Y.end()) + kMargin + (label.empty() ? 0 : kLabel);
        // centre the frame on the picture
        const double mx = (x0 + x1) / 2, my = (y0 + y1) / 2;
        f.c = f.c + f.x * mx + f.y * my;
        for (double& v : X) v -= mx;
        for (double& v : Y) v -= my;
        // Always a square picture of kPx pixels: the overlay's texture keeps its size (a texture that changes size is
        // made again, and the compositor may still be reading the old one).
        f.w = f.h = std::max(x1 - x0, y1 - y0);
        const double ppm = kPx / f.w;
        const int W = kPx, H = kPx;
        if (pic.width() != W) pic = Canvas(W, H);
        else pic.fill(0, 0, W, H, Rgba{0, 0, 0, 0});
        auto to_px = [&](double x, double y, float& u, float& v) {
            u = static_cast<float>((x + f.w / 2) * ppm), v = static_cast<float>((f.h / 2 - y) * ppm);
        };
        // segments in pixels
        struct Seg { float ax, ay, bx, by; bool dash; };
        std::vector<Seg> segs;
        float cu = 0, cv = 0, cr = 0;
        if (circle) {
            to_px(0, 0, cu, cv), cr = static_cast<float>(radius * ppm);
        } else {
            const size_t n = X.size();
            for (size_t i = 0; i + 1 < n + (closed ? 1 : 0); ++i) {
                const size_t j = (i + 1) % n;
                Seg s{};
                to_px(X[i], Y[i], s.ax, s.ay), to_px(X[j], Y[j], s.bx, s.by);
                s.dash = dashed_last && j == n - 1 && !closed;
                segs.push_back(s);
            }
        }
        // bright line about 4 mm wide, then a solid violet rim about 1.5 mm each side, nothing beyond
        const float core = static_cast<float>(0.002 * ppm), rim = static_cast<float>(0.0015 * ppm), dash = static_cast<float>(0.02 * ppm);
        uint8_t* p = pic.pixels();
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const float qx = x + 0.5f, qy = y + 0.5f;
                float d = 1e9f;  // to the line drawn (gaps of a dashed side left out)
                if (circle) {
                    const float r = std::hypot(qx - cu, qy - cv);
                    d = std::fabs(r - cr);
                } else {
                    for (const Seg& s : segs) {
                        const float ex = s.bx - s.ax, ey = s.by - s.ay, l2 = ex * ex + ey * ey;
                        float t = l2 > 0 ? ((qx - s.ax) * ex + (qy - s.ay) * ey) / l2 : 0;
                        t = std::clamp(t, 0.0f, 1.0f);
                        const float dd = std::hypot(qx - (s.ax + t * ex), qy - (s.ay + t * ey));
                        if (s.dash && std::fmod(t * std::sqrt(l2), 2 * dash) > dash) continue;
                        d = std::min(d, dd);
                    }
                }
                const float a_core = std::clamp(core + 0.5f - d, 0.0f, 1.0f);
                const float a_rim = std::clamp(core + rim + 0.5f - d, 0.0f, 1.0f);
                const float a = std::max(a_core, a_rim);
                if (a < 0.004f) continue;
                const float k = a_core;  // edge colour on the line, violet around it
                uint8_t* o = p + (static_cast<size_t>(y) * W + x) * 4;
                o[0] = static_cast<uint8_t>(kGhost.r + (kGhostEdge.r - kGhost.r) * k);
                o[1] = static_cast<uint8_t>(kGhost.g + (kGhostEdge.g - kGhost.g) * k);
                o[2] = static_cast<uint8_t>(kGhost.b + (kGhostEdge.b - kGhost.b) * k);
                o[3] = static_cast<uint8_t>(255 * a);
            }
        // the corners: dots (the one being moved bigger)
        if (!circle)
            for (size_t i = 0; i < X.size(); ++i) {
                float u, v;
                to_px(X[i], Y[i], u, v);
                const float r = static_cast<float>((static_cast<int>(i) == selected_corner ? 0.007 : 0.004) * ppm);
                dot_at(u, v, r);
            }
        else
            dot_at(cu, cv, static_cast<float>(0.004 * ppm));
        if (!label.empty()) {  // above the shape, in a dark pill
            const UiFonts& fn = UiFonts::get();
            const float size = static_cast<float>(0.022 * ppm);
            const float tw = fn.regular.width(label, size), ph = size * 1.6f;
            float lx = 0, ly = 0;
            to_px(*std::min_element(X.begin(), X.end()), *std::max_element(Y.begin(), Y.end()), lx, ly);
            ly -= static_cast<float>(0.012 * ppm) + ph;
            lx = std::max(2.0f, lx);
            paint::rrect(pic, lx, ly, tw + size, ph, ph / 2, Rgba{31, 35, 41, 235});
            fn.regular.draw(pic, lx + size / 2, ly + ph / 2 + fn.regular.cap_height(size) / 2, label, size, kGhostEdge);
        }
    }

private:
    void dot_at(float u, float v, float r) {
        paint::circle(pic, u, v, r + 1, kGhost);
        paint::circle(pic, u, v, r, kGhostEdge);
    }
};

// The small pictures that follow the controller while you edit (each one a fixed size, so its texture is never
// made again): the violet ball (where the next corner goes), the label next to it, the buttons' legend, and the
// banner at the top of the view.
struct Bits {
    static constexpr int kBall = 128;                   // the ball, 4 cm wide
    static constexpr int kLabelW = 760, kLabelH = 76;   // the label: 0.16 m wide
    static constexpr int kLegendW = 620, kLegendH = 236; // the legend: 0.15 m wide
    static constexpr int kBannerW = 1500, kBannerH = 170;  // the banner: 0.95 m wide, 1.2 m ahead
    static constexpr int kCardW = 1500, kCardH = 630;    // the room step, in the middle of the view: 1.1 m wide

    // progress: the red ring of "hold B to delete" (0: none).
    static void ball(Canvas& c, float progress) {
        c.fill(0, 0, kBall, kBall, Rgba{0, 0, 0, 0});
        const float m = kBall / 2.0f;
        uint8_t* p = c.pixels();
        for (int y = 0; y < kBall; ++y)  // the glow
            for (int x = 0; x < kBall; ++x) {
                const float d = std::hypot(x + 0.5f - m, y + 0.5f - m);
                const float a = d < 20 ? 0 : 0.6f * std::exp(-(d - 20) / 12);
                uint8_t* o = p + (static_cast<size_t>(y) * kBall + x) * 4;
                o[0] = kGhost.r, o[1] = kGhost.g, o[2] = kGhost.b, o[3] = static_cast<uint8_t>(255 * std::min(1.0f, a));
            }
        paint::circle(c, m, m, 22, kGhost);
        paint::circle(c, m, m, 16, kGhostEdge);
        if (progress > 0) {  // a red arc, clockwise from the top
            const Rgba red{255, 107, 107, 255};
            const int n = 48;
            for (int i = 0; i < n * progress; ++i) {
                const float a0 = -1.5708f + 6.2832f * i / n, a1 = -1.5708f + 6.2832f * (i + 1) / n;
                paint::capsule(c, m + 46 * std::cos(a0), m + 46 * std::sin(a0), m + 46 * std::cos(a1), m + 46 * std::sin(a1), 5, red);
            }
        }
    }
    static void label(Canvas& c, const std::string& text, bool red) {
        c.fill(0, 0, kLabelW, kLabelH, Rgba{0, 0, 0, 0});
        const UiFonts& f = UiFonts::get();
        float size = 34;
        while (size > 20 && f.bold.width(text, size) > kLabelW - 50) size -= 1;
        const float w = f.bold.width(text, size) + 44;
        paint::rrect(c, 0, 0, w, kLabelH, kLabelH / 2.0f, Rgba{20, 22, 28, 235});
        f.bold.draw(c, 22, kLabelH / 2.0f + f.bold.cap_height(size) / 2, text, size,
                    red ? Rgba{255, 140, 140, 255} : kGhostEdge);
    }
    // rows: {key, what it does}, up to 4
    static void legend(Canvas& c, const std::vector<std::pair<std::string, std::string>>& rows) {
        c.fill(0, 0, kLegendW, kLegendH, Rgba{0, 0, 0, 0});
        const UiFonts& f = UiFonts::get();
        paint::rrect(c, 0, 0, kLegendW, kLegendH, 26, Rgba{20, 22, 28, 235});
        for (size_t i = 0; i < rows.size() && i < 4; ++i) {
            const float y = 14 + i * 54.0f;
            const float kw = f.bold.width(rows[i].first, 26) + 28;
            paint::rrect(c, 16, y, kw, 42, 21, kGhost);
            paint::rrect(c, 19, y + 3, kw - 6, 36, 18, Rgba{31, 35, 41, 255});
            f.bold.draw(c, 30, y + 21 + f.bold.cap_height(26) / 2, rows[i].first, 26, kGhostEdge);
            f.regular.draw(c, 16 + kw + 14, y + 21 + f.regular.cap_height(27) / 2, rows[i].second, 27, Rgba{255, 255, 255, 255});
        }
    }
    // The room step: a big card with the parts of the room learned (sides, look: where the head looks, -1..1), or
    // without `sides` a tick (progress 2), an empty ring (0) or "!" (-1).
    static void card(Canvas& c, const std::string& title, const std::string& l1, const std::string& l2, const std::string& foot,
                     Rgba edge, float progress, const peek::RoomSides* sides = nullptr, float look = 0) {
        c.fill(0, 0, kCardW, kCardH, Rgba{0, 0, 0, 0});
        const UiFonts& f = UiFonts::get();
        paint::rrect(c, 0, 0, kCardW, kCardH, 60, edge);
        paint::rrect(c, 10, 10, kCardW - 20, kCardH - 20, 50, Rgba{20, 22, 28, 255});
        const float cx = 310, cy = kCardH / 2.0f, r = 180, half = 23;
        const Rgba white{255, 255, 255, 255}, muted{170, 176, 184, 255};
        if (sides) {
            const float ay = 410, ar = 188, ah = 31, pi = 3.14159265f, step = pi / peek::RoomSides::kSides;
            for (int y = int(ay - ar - ah) - 2; y <= int(ay) + 1; ++y)
                for (int x = int(cx - ar - ah) - 2; x <= int(cx + ar + ah) + 2; ++x) {
                    const float dx = x + 0.5f - cx, dy = ay - (y + 0.5f), q = std::hypot(dx, dy);
                    if (dy < 0) continue;
                    const float turn = pi - std::atan2(dy, dx);  // 0 the left end .. pi the right end
                    const int i = std::clamp(static_cast<int>(turn / step), 0, peek::RoomSides::kSides - 1);
                    const float gap = q * std::min(turn - i * step, (i + 1) * step - turn);  // pixels from the part's end
                    const float cover = std::clamp(ah + 0.5f - std::fabs(q - ar), 0.0f, 1.0f) * std::clamp(gap - 5, 0.0f, 1.0f);
                    if (cover <= 0) continue;
                    const auto s = sides->state[i];
                    paint::blend(c, x, y, s == peek::RoomSides::Learned ? Rgba{89, 191, 64, 255}
                                          : s == peek::RoomSides::Bare  ? Rgba{128, 134, 146, 255} : Rgba{52, 56, 66, 255}, cover);
                }
            if (progress < 1 && !sides->done()) {  // the arrow: where you look
                const float a = pi * (1 - (std::clamp(look, -1.0f, 1.0f) + 1) / 2), ux = std::cos(a), uy = -std::sin(a);
                for (int k = 0; k <= 24; ++k) {
                    const float q = ar + ah + 12 + k, w = k * 0.75f;
                    paint::capsule(c, cx + ux * q - uy * w, ay + uy * q + ux * w, cx + ux * q + uy * w, ay + uy * q - ux * w, 1.5f, white);
                }
            }
            const std::string t = std::to_string(static_cast<int>(std::lround(sides->progress() * 100))) + "%";
            f.bold.draw(c, cx - f.bold.width(t, 92) / 2, ay - 8, t, 92, white);
        } else if (progress >= 0) {
            for (int y = int(cy - r - half) - 2; y <= int(cy + r + half) + 2; ++y)
                for (int x = int(cx - r - half) - 2; x <= int(cx + r + half) + 2; ++x) {
                    const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
                    const float cover = std::clamp(half + 0.5f - std::fabs(std::hypot(dx, dy) - r), 0.0f, 1.0f);
                    if (cover <= 0) continue;
                    float turn = std::atan2(dx, -dy) / 6.2831853f;  // from the top, clockwise
                    if (turn < 0) turn += 1;
                    paint::blend(c, x, y, turn < progress ? edge : Rgba{52, 56, 66, 255}, cover);
                }
        } else {  // attention: "!"
            paint::circle(c, cx, cy, 150, edge);
            paint::capsule(c, cx, cy - 78, cx, cy + 22, 16, Rgba{20, 22, 28, 255});
            paint::circle(c, cx, cy + 74, 19, Rgba{20, 22, 28, 255});
        }
        if (sides) {
        } else if (progress > 1) {
            paint::capsule(c, cx - 75, cy + 5, cx - 18, cy + 62, 16, edge);
            paint::capsule(c, cx - 18, cy + 62, cx + 82, cy - 55, 16, edge);
        } else if (progress >= 0) {
            const std::string t = "?";
            f.bold.draw(c, cx - f.bold.width(t, 104) / 2, cy + f.bold.cap_height(104) / 2, t, 104, white);
        }
        const float tx = 580, room = kCardW - tx - 50;
        auto line = [&](const peek::UiFont& font, const std::string& t, float y, float size, Rgba col) {
            while (size > 20 && font.width(t, size) > room) size -= 1;
            font.draw(c, tx, y, t, size, col);
        };
        line(f.bold, title, 240, 112, white);
        line(f.regular, l1, 330, 47, Rgba{225, 228, 234, 255});
        line(f.regular, l2, 395, 47, muted);
        line(f.regular, foot, 545, 40, muted);
    }
    static void banner(Canvas& c, const std::string& title, const std::string& sub) {
        c.fill(0, 0, kBannerW, kBannerH, Rgba{0, 0, 0, 0});
        const UiFonts& f = UiFonts::get();
        paint::rrect(c, 0, 0, kBannerW, kBannerH, 30, Rgba{20, 22, 28, 235});
        float ts = 50;
        while (ts > 30 && f.bold.width(title, ts) > kBannerW - 80) ts -= 1;
        float ss = 32;
        while (ss > 20 && f.regular.width(sub, ss) > kBannerW - 80) ss -= 1;
        f.bold.draw(c, 40, 72, title, ts, Rgba{255, 255, 255, 255});
        f.regular.draw(c, 40, 132, sub, ss, Rgba{170, 176, 184, 255});
    }
};

}  // namespace zonepeek
