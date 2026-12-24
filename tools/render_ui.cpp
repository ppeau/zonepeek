// Draws zonepeek's pictures on a PC, to check them: the panel, the editor's toolbar, a zone outline, the bar icons
// and the menu picture (raw RGBA files, and assets/zonepeek.png).
#include <cstdio>
#include <vector>
#include "app/editor.h"
#include "app/zones_panel.h"
#include "calib/calib_card.h"
using namespace zonepeek;
static void save(const char* f, const uint8_t* d, size_t n) { FILE* o = fopen(f, "wb"); fwrite(d, 1, n, o); fclose(o); }
int main(int argc, char** argv) {
    const char* out = argc > 1 ? argv[1] : ".";
    char p[512];
    Store st;
    Zone a; a.id = 1; a.name = "Zone 1"; a.shape = Shape::Rect;
    a.corner[0] = {-0.3, 0.75, -0.55}; a.corner[1] = {0.12, 0.75, -0.55}; a.corner[2] = {0.12, 0.75, -0.37}; a.corner[3] = {-0.3, 0.75, -0.37};
    Zone b; b.id = 2; b.name = "Zone 2"; b.shape = Shape::Circle; b.opens = Opens::Always; b.centre = {0.35, 0.8, -0.5}; b.radius = 0.15; b.facing = {0, 0.4, 0.9};
    st.zones = {a, b};
    Settings s; PanelStatus ps; ps.link = 0; ps.room = 3; PcCard pc; pc.installed = true; pc.state = "running";
    ZonesPanel panel; panel.version = "v0.1.0";
    const Canvas& c = panel.draw(s, st, {false, false}, ps, pc, false);
    snprintf(p, sizeof p, "%s/panel_%dx%d.rgba", out, c.width(), c.height()); save(p, c.data(), (size_t)c.width() * c.height() * 4);
    { PanelStatus e = ps; e.editing = true; const Canvas& c1 = panel.draw(s, st, {false, false}, e, pc, false);
      snprintf(p, sizeof p, "%s/panel-edit1_%dx%d.rgba", out, c1.width(), c1.height()); save(p, c1.data(), (size_t)c1.width() * c1.height() * 4);
      e.drawn = true; const Canvas& c2 = panel.draw(s, st, {false, false}, e, pc, false);
      snprintf(p, sizeof p, "%s/panel-edit2_%dx%d.rgba", out, c2.width(), c2.height()); save(p, c2.data(), (size_t)c2.width() * c2.height() * 4);
      PanelStatus d = ps; d.delete_armed = 1; const Canvas& c3 = panel.draw(s, st, {false, false}, d, pc, false);
      snprintf(p, sizeof p, "%s/panel-del_%dx%d.rgba", out, c3.width(), c3.height()); save(p, c3.data(), (size_t)c3.width() * c3.height() * 4); }
    { Canvas b(Bits::kBall, Bits::kBall); Bits::ball(b, 0.6f); snprintf(p, sizeof p, "%s/ball_%dx%d.rgba", out, Bits::kBall, Bits::kBall); save(p, b.data(), b.width() * b.height() * 4ul);
      Canvas l(Bits::kLabelW, Bits::kLabelH); Bits::label(l, "Rectangle · corner 3 of 4", false); snprintf(p, sizeof p, "%s/label_%dx%d.rgba", out, l.width(), l.height()); save(p, l.data(), l.width() * l.height() * 4ul);
      Canvas g(Bits::kLegendW, Bits::kLegendH); Bits::legend(g, {{"Trigger", "place the corner here"}, {"B", "take back the last corner"}, {"B hold", "cancel this zone"}, {"A", "see the game"}});
      snprintf(p, sizeof p, "%s/legend_%dx%d.rgba", out, g.width(), g.height()); save(p, g.data(), g.width() * g.height() * 4ul);
      Canvas n(Bits::kBannerW, Bits::kBannerH); Bits::banner(n, "Touch the next corner with the violet ball, pull the trigger", "A corner in the wrong place? Press B to take it back.");
      snprintf(p, sizeof p, "%s/banner_%dx%d.rgba", out, n.width(), n.height()); save(p, n.data(), n.width() * n.height() * 4ul); }
    for (int i = 1; i <= 6; ++i) {  // the room chip's states
        PanelStatus r = ps; r.room = i; const Canvas& c4 = panel.draw(s, st, {false, false}, r, pc, false);
        snprintf(p, sizeof p, "%s/panel-room%d_%dx%d.rgba", out, i, c4.width(), c4.height()); save(p, c4.data(), (size_t)c4.width() * c4.height() * 4); }
    { PanelStatus r = ps; r.room = 3; r.unlearned = true; const Canvas& c5 = panel.draw(s, st, {false, false}, r, pc, false);
      snprintf(p, sizeof p, "%s/panel-unlearned_%dx%d.rgba", out, c5.width(), c5.height()); save(p, c5.data(), (size_t)c5.width() * c5.height() * 4); }
    { const Rgba violet{156, 123, 255, 255}, green{89, 191, 64, 255}, amber{229, 179, 59, 255};
      Canvas k(peek::CalibCard::kW, peek::CalibCard::kH);
      auto put = [&](const char* n, const char* title, const char* line, Rgba edge) {
          peek::CalibCard d; d.title = title, d.line = line, d.edge = edge, d.draw(k);
          snprintf(p, sizeof p, "%s/card-%s_%dx%d.rgba", out, n, k.width(), k.height()); save(p, k.data(), k.width() * k.height() * 4ul); };
      put("finding", "Finding your room", "Turn your head slowly.", violet), put("done", "Room recognised", "Your zones are back.", green);
      put("handpeek", "Close Handpeek", "It is using the cameras Zonepeek needs.", amber), put("camera", "No camera picture", "Restart SteamVR, then try again.", amber); }
    { PanelStatus r = ps; r.calib.state = peek::RoomCard::State::Here, r.calib.parts = 15, r.calib.things = 1, r.calib.stopped = 6; r.room = 3;
      const Canvas& c6 = panel.draw(s, st, {false, false}, r, pc, false);
      snprintf(p, sizeof p, "%s/panel-calibrated_%dx%d.rgba", out, c6.width(), c6.height()); save(p, c6.data(), (size_t)c6.width() * c6.height() * 4);
      r.editing = r.drawn = r.calibrating = true; const Canvas& c7 = panel.draw(s, st, {false, false}, r, pc, false);
      snprintf(p, sizeof p, "%s/panel-paused_%dx%d.rgba", out, c7.width(), c7.height()); save(p, c7.data(), (size_t)c7.width() * c7.height() * 4); }
    Outline o;
    o.draw({a.corner, a.corner + 4}, 0, true, false, "Zone 1 · Hand inside", {0, 1.2, 0}, 9);
    snprintf(p, sizeof p, "%s/outline_%dx%d.rgba", out, o.pic.width(), o.pic.height()); save(p, o.pic.data(), (size_t)o.pic.width() * o.pic.height() * 4);
    Outline ci;
    ci.draw({{0, 1.0, -0.5}}, 0.2, true, false, "Zone 2 - Always open", {0, 1.2, 0});
    snprintf(p, sizeof p, "%s/circle_%dx%d.rgba", out, ci.pic.width(), ci.pic.height()); save(p, ci.pic.data(), (size_t)ci.pic.width() * ci.pic.height() * 4);
    Outline d;
    d.draw({a.corner[0], a.corner[1], {0.1, 0.75, -0.4}}, 0, false, true, "", {0, 1.2, 0});
    snprintf(p, sizeof p, "%s/draft_%dx%d.rgba", out, d.pic.width(), d.pic.height()); save(p, d.pic.data(), (size_t)d.pic.width() * d.pic.height() * 4);
    const Rgba badge[4] = {ZonesPanel::kIconGreen, ZonesPanel::kIconOrange, ZonesPanel::kIconRed, ZonesPanel::kIconNone};
    for (int i = 0; i < 4; ++i) { auto v = ZonesPanel::icon(192, badge[i]); snprintf(p, sizeof p, "%s/icon%d_192x192.rgba", out, i); save(p, v.data(), v.size()); }
    auto m = ZonesPanel::menu_picture(); snprintf(p, sizeof p, "%s/menu_256x256.rgba", out); save(p, m.data(), m.size());
}
