// zonepeek's settings (the panel writes them): ~/.config/zonepeek/settings.conf, "key = value" lines.
// The zones themselves are in ~/.config/zonepeek/zones.txt (zones/zones.h).
#pragma once
#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace zonepeek {

struct Settings {
    bool enabled = true;      // "Zones on"
    int feather_pct = 30;     // soft edge, share of the zone's size
    int opacity_pct = 100;    // how much of the room shows in a zone
    int show_after_ms = 200;  // a hand must be in a "Hand inside" zone this long before it opens
    int hold_ms = 1500;       // a "Hand inside" zone stays open this long after the hand leaves
    bool ghost_zones = false; // "Glowing zones": the zones' violet outlines shown all the time (like Glowing hands)
    void clamp() {
        feather_pct = std::clamp(feather_pct, 0, 90);
        opacity_pct = std::clamp(opacity_pct, 10, 100);
        show_after_ms = std::clamp(show_after_ms, 0, 1000);
        hold_ms = std::clamp(hold_ms, 0, 10000);
    }
};
inline const int kHoldSteps[] = {0, 250, 500, 1000, 1500, 2000, 3000, 5000, 10000};

inline std::string config_dir() {
    const char* h = getenv("HOME");
    return std::string(h ? h : "/home/steamos") + "/.config/zonepeek";
}
inline std::string settings_path() { return config_dir() + "/settings.conf"; }
inline std::string zones_path() { return config_dir() + "/zones.txt"; }

inline bool load_settings(const std::string& path, Settings& s) {
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return false;
    char k[64], v[64];
    while (fscanf(f, " %63[a-z_] = %63s", k, v) == 2) {
        const int x = atoi(v);
        if (!strcmp(k, "enabled")) s.enabled = x != 0;
        else if (!strcmp(k, "feather_pct")) s.feather_pct = x;
        else if (!strcmp(k, "opacity_pct")) s.opacity_pct = x;
        else if (!strcmp(k, "show_after_ms")) s.show_after_ms = x;
        else if (!strcmp(k, "hold_ms")) s.hold_ms = x;
        else if (!strcmp(k, "ghost_zones")) s.ghost_zones = x != 0;
    }
    fclose(f);
    s.clamp();
    return true;
}
inline bool save_settings(const std::string& path, const Settings& s) {
    mkdir(config_dir().c_str(), 0755);
    const std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "w");
    if (!f) return false;
    fprintf(f, "# zonepeek settings (the panel writes this file)\nenabled = %d\nfeather_pct = %d\nopacity_pct = %d\n"
               "show_after_ms = %d\nhold_ms = %d\nghost_zones = %d\n",
            s.enabled ? 1 : 0, s.feather_pct, s.opacity_pct, s.show_after_ms, s.hold_ms, s.ghost_zones ? 1 : 0);
    fclose(f);
    return rename(tmp.c_str(), path.c_str()) == 0;
}
// Writes a text file through a temporary file, so a crash never leaves half a file.
inline bool write_text(const std::string& path, const std::string& text) {
    mkdir(config_dir().c_str(), 0755);
    const std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "w");
    if (!f) return false;
    const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    fclose(f);
    return ok && rename(tmp.c_str(), path.c_str()) == 0;
}
inline std::string read_text(const std::string& path) {
    std::string s;
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return s;
    char b[4096];
    size_t n;
    while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
    fclose(f);
    return s;
}
inline long long file_mtime_ns(const std::string& path) {
    struct stat st {};
    if (stat(path.c_str(), &st) != 0) return 0;
    return static_cast<long long>(st.st_mtim.tv_sec) * 1000000000LL + st.st_mtim.tv_nsec;
}

}  // namespace zonepeek
