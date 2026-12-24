// zonepeek-holes: the Zonepeek app on the Steam Frame. Like Handpeek: an entry in SteamVR's menu (started only by
// the user), a panel in the dashboard, an icon in the dashboard's bar with the PC link's colour, "Close" in the bar
// to quit, "Start with SteamVR" off unless the user turns it on, SteamVR on the PC through vrboot.
// The zone editor: "Edit zones" in the panel, then the zones are drawn with the controller (trigger), each one shown
// as a glowing violet outline in the room; A switches between passthrough and the game, B undoes.
#include <dirent.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <openvr.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <cmath>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "app/editor.h"
#include "app/hand_inside.h"
#include "app/room_keeper.h"
#include "app/settings.h"
#include "app/vrboot_link.h"
#include "app/zones_panel.h"
#include "holes/holes_shm.h"
#include "holes/shaders.h"
#include "vr/vk_textures.h"
#include "zones/zones.h"

using namespace zonepeek;

namespace {

std::atomic<bool> g_stop{false};
std::atomic<bool> g_signalled{false};
void on_signal(int) { g_stop = true, g_signalled = true; }

void log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void log(const char* fmt, ...) {
    char ts[32];
    time_t t = time(nullptr);
    strftime(ts, sizeof ts, "%H:%M:%S", localtime(&t));
    fprintf(stderr, "%s zonepeek-holes: ", ts);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

int64_t mono_ns() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}
std::string home() {
    const char* h = getenv("HOME");
    return h ? h : "/home/steamos";
}
std::string run_dir() { return "/run/user/" + std::to_string(getuid()); }
std::string exe_dir_path() {
    char b[4096];
    const ssize_t n = readlink("/proc/self/exe", b, sizeof b - 1);
    if (n <= 0) return ".";
    b[n] = 0;
    std::string p(b);
    return p.substr(0, p.rfind('/'));
}

// The pid of a process with this exact name (like pgrep -x), or 0.
int find_process(const char* name) {
    DIR* d = opendir("/proc");
    if (!d) return 0;
    int found = 0;
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[64], comm[64] = {};
        snprintf(path, sizeof path, "/proc/%s/comm", e->d_name);
        if (FILE* f = fopen(path, "r")) {
            if (fgets(comm, sizeof comm, f)) comm[strcspn(comm, "\n")] = 0;
            fclose(f);
        }
        if (!strcmp(comm, name)) { found = atoi(e->d_name); break; }
    }
    closedir(d);
    return found;
}

// ---- the SteamVR app (menu entry), as Handpeek ----
constexpr const char* kAppKey = "zonepeek.holes";
bool register_app() {
    const std::string dir = home() + "/.local/share/zonepeek";
    const std::string manifest = dir + "/zonepeek.vrmanifest";
    const std::string bin = dir + "/current/bin/zonepeek-holes";
    FILE* f = fopen(manifest.c_str(), "w");
    if (!f) return false;
    fprintf(f,
            "{\n  \"source\": \"builtin\",\n  \"applications\": [{\n    \"app_key\": \"%s\",\n"
            "    \"launch_type\": \"binary\",\n    \"binary_path_linux\": \"%s\",\n"
            "    \"binary_path_linux_arm\": \"%s\",\n"
            "    \"is_dashboard_overlay\": true,\n    \"show_overlay_in_quicklaunch\": true,\n"
            "    \"image_path\": \"%s\",\n    \"strings\": { \"en_us\": { \"name\": \"Zonepeek\", "
            "\"description\": \"Passthrough zones you draw in your room\" } }\n  }]\n}\n",
            kAppKey, bin.c_str(), bin.c_str(), (dir + "/current/share/zonepeek/zonepeek.png").c_str());
    fclose(f);
    vr::EVRInitError err = vr::VRInitError_None;
    vr::VR_Init(&err, vr::VRApplication_Utility);
    if (err != vr::VRInitError_None) {
        log("SteamVR not reachable: %s", vr::VR_GetVRInitErrorAsEnglishDescription(err));
        return false;
    }
    vr::VRApplications()->RemoveApplicationManifest(manifest.c_str());
    const vr::EVRApplicationError ae = vr::VRApplications()->AddApplicationManifest(manifest.c_str(), false);
    vr::VRApplications()->SetApplicationAutoLaunch(kAppKey, false);  // started by the user only
    log("registered %s: %s", kAppKey, vr::VRApplications()->GetApplicationsErrorNameFromEnum(ae));
    vr::VR_Shutdown();
    return ae == vr::VRApplicationError_None;
}

// ---- passthrough while editing ----
// SteamVR's camera/forceSceneAlphaBlending shows the room wherever the picture's alpha is below 1. Zonepeek turns it
// on only while the editor is open, and off when it closes, unless something else had it on. If Handpeek is running
// when the editor closes, the setting is left on and handed to Handpeek (its own mark file), which turns it off when
// it quits.
std::string alpha_mark() { return home() + "/.config/zonepeek/alpha-blending-on"; }
void alpha_blending_on() {
    vr::EVRSettingsError se = vr::VRSettingsError_None;
    const bool on = vr::VRSettings()->GetBool("camera", "forceSceneAlphaBlending", &se);
    if (on && se == vr::VRSettingsError_None) return;
    mkdir(config_dir().c_str(), 0755);
    if (FILE* f = fopen(alpha_mark().c_str(), "w")) fclose(f);
    vr::VRSettings()->SetBool("camera", "forceSceneAlphaBlending", true, &se);
    log("turned on camera/forceSceneAlphaBlending (%d)", se);
}
void alpha_blending_off() {
    if (access(alpha_mark().c_str(), F_OK) != 0) return;
    if (find_process("handpeek-holes")) {
        mkdir((home() + "/.config/handpeek").c_str(), 0755);
        if (FILE* f = fopen((home() + "/.config/handpeek/alpha-blending-on").c_str(), "w")) fclose(f);
        unlink(alpha_mark().c_str());
        log("camera/forceSceneAlphaBlending left on for Handpeek");
        return;
    }
    vr::EVRSettingsError se = vr::VRSettingsError_None;
    vr::VRSettings()->SetBool("camera", "forceSceneAlphaBlending", false, &se);
    if (se == vr::VRSettingsError_None) unlink(alpha_mark().c_str());
    log("turned off camera/forceSceneAlphaBlending (%d)", se);
}

// The whole view in passthrough goes through Handpeek's compositor layer (already loaded by SteamVR when Handpeek
// is installed): one hole bigger than the picture. Only while Handpeek itself is closed (it writes there too).
// ---- the zones in the game ----
// The shared compositor layer (peekengine's, loaded by SteamVR) cuts the zones in the PC stream. Zonepeek gives it, for
// each eye, each open zone's shape as that eye sees it now: a thread works it out from the head pose predicted for
// when the picture is shown (the timing measured for the holes: within ~0.5 px), twice a frame, and writes it to
// /run/user/<uid>/zonepeek-zones. When zonepeek stops writing, the layer closes every zone within 250 ms.
class ZoneCutter {
public:
    struct Input {
        std::vector<Zone> zones;    // the first 4
        std::vector<bool> open;     // each: open now
        float feather_m = 0.03f, opacity = 1;
    };
    void start() {
        th_ = std::thread([this] { run(); });
    }
    void stop() {
        quit_ = true;
        if (th_.joinable()) th_.join();
    }
    void set(Input in) {
        std::lock_guard<std::mutex> l(m_);
        in_ = std::move(in);
    }
    ~ZoneCutter() { stop(); }

private:
    bool map() {
        const int fd = open(peek::zones_shm_path().c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (fd < 0) return false;
        void* p = MAP_FAILED;
        if (ftruncate(fd, sizeof(peek::ZonesShm)) == 0)
            p = mmap(nullptr, sizeof(peek::ZonesShm), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (p == MAP_FAILED) return false;
        shm_ = static_cast<peek::ZonesShm*>(p);
        shm_->magic = peek::kZonesMagic;
        return true;
    }
    void write(const peek::ZonesPush& z) {
        uint32_t s = __atomic_load_n(&shm_->seq, __ATOMIC_RELAXED);
        if (s & 1) ++s;
        __atomic_store_n(&shm_->seq, s + 1, __ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_RELEASE);
        std::memcpy((void*)&shm_->zones, &z, sizeof z);
        shm_->written_ns = mono_ns();
        __atomic_store_n(&shm_->seq, s + 2, __ATOMIC_RELEASE);
    }
    void run() {
        if (!map()) {
            log("can't write %s: no zones in the game", peek::zones_shm_path().c_str());
            return;
        }
        vr::IVRSystem* sys = vr::VRSystem();
        vr::HmdMatrix34_t eye_to_head[2];
        float proj[2][4];
        for (int e = 0; e < 2; ++e) {
            eye_to_head[e] = sys->GetEyeToHeadTransform(static_cast<vr::EVREye>(e));
            sys->GetProjectionRaw(static_cast<vr::EVREye>(e), &proj[e][0], &proj[e][1], &proj[e][2], &proj[e][3]);
        }
        const float to_photons = sys->GetFloatTrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_SecondsFromVsyncToPhotons_Float);
        const float hz = std::max(30.0f, sys->GetFloatTrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_DisplayFrequency_Float));
        const float vsync = 1.0f / hz;
        log("zones in the game: %.0f Hz, %.1f ms to photons", hz, to_photons * 1000);
        int64_t last_log = 0;
        while (!quit_ && !g_stop) {
            Input in;
            {
                std::lock_guard<std::mutex> l(m_);
                in = in_;
            }
            peek::ZonesPush out;
            peek::zones_off(out);
            out.feather_m = std::max(0.001f, in.feather_m), out.opacity = in.opacity;
            bool any = false;
            for (size_t i = 0; i < in.zones.size() && i < static_cast<size_t>(peek::kZones); ++i) any = any || in.open[i];
            float since = 0;
            uint64_t frame = 0;
            vr::TrackedDevicePose_t hp{};
            if (any) {
                sys->GetTimeSinceLastVsync(&since, &frame);
                sys->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseRawAndUncalibrated, vsync - since + to_photons, &hp, 1);
            }
            if (any && hp.bPoseIsValid) {
                const vr::HmdMatrix34_t& h = hp.mDeviceToAbsoluteTracking;
                for (int e = 0; e < 2; ++e) {
                    // room from eye = room from head * head from eye; the eye view is its inverse
                    const vr::HmdMatrix34_t& he = eye_to_head[e];
                    double R[3][3], T[3];
                    for (int i = 0; i < 3; ++i) {
                        for (int j = 0; j < 3; ++j) R[i][j] = h.m[i][0] * he.m[0][j] + h.m[i][1] * he.m[1][j] + h.m[i][2] * he.m[2][j];
                        T[i] = h.m[i][0] * he.m[0][3] + h.m[i][1] * he.m[1][3] + h.m[i][2] * he.m[2][3] + h.m[i][3];
                    }
                    EyeView v;
                    for (int i = 0; i < 3; ++i) {
                        for (int j = 0; j < 3; ++j) v.rot[i][j] = R[j][i];
                        v.pos[i] = -(R[0][i] * T[0] + R[1][i] * T[1] + R[2][i] * T[2]);
                    }
                    // the PC picture is upside down to the Frame's numbers: t and b flipped
                    v.l = proj[e][0], v.r = proj[e][1], v.t = -proj[e][3], v.b = -proj[e][2];
                    for (size_t i = 0; i < in.zones.size() && i < static_cast<size_t>(peek::kZones); ++i) {
                        ZoneCut k;
                        if (!in.open[i] || !zone_cut(in.zones[i], v, k)) continue;
                        float* a = out.zone[e][2 * i];
                        float* b = out.zone[e][2 * i + 1];
                        a[0] = k.h[0][0], a[1] = k.h[0][1], a[2] = k.h[0][2], a[3] = k.h[1][0];
                        b[0] = k.h[1][1], b[1] = k.h[1][2], b[2] = k.h[2][0], b[3] = k.h[2][1];
                        out.h22[e][i] = k.h[2][2];
                        out.size[e][i / 2][2 * (i % 2)] = k.hw, out.size[e][i / 2][2 * (i % 2) + 1] = k.hh;
                    }
                }
            }
            write(out);
            const int64_t now = mono_ns();
            if (now - last_log > 60000000000LL) {
                int n = 0;
                for (size_t i = 0; i < in.open.size(); ++i) n += in.open[i];
                log("zones in the game: %d open", n);
                last_log = now;
            }
            // twice a frame while a zone is open; else 10 times a second (the file stays fresh, nothing to work out)
            usleep(any ? static_cast<useconds_t>(vsync * 500000) : 100000);
        }
        peek::ZonesPush off;
        peek::zones_off(off);
        write(off);
    }
    std::thread th_;
    std::atomic<bool> quit_{false};
    std::mutex m_;
    Input in_;
    peek::ZonesShm* shm_ = nullptr;
};

class FullPassthrough {
public:
    static bool layer_there() {
        return access((home() + "/.local/share/vulkan/implicit_layer.d/handpeek_holes.json").c_str(), F_OK) == 0;
    }
    bool write(bool on) {
        if (!shm_) {
            if (!on) return true;
            const std::string path = run_dir() + "/handpeek-holes";
            const int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
            if (fd < 0) return false;
            if (ftruncate(fd, sizeof(peek::HolesShm)) != 0) { close(fd); return false; }
            void* p = mmap(nullptr, sizeof(peek::HolesShm), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            close(fd);
            if (p == MAP_FAILED) return false;
            shm_ = static_cast<peek::HolesShm*>(p);
            shm_->magic = peek::kHolesMagic;
        }
        peek::HolesPush out;
        peek::holes_off(out);
        if (on) {
            for (auto& e : out.hand) e[0] = 0.5f, e[1] = 0.5f, e[2] = 0.2f, e[3] = 0.2f;  // radius 5 pictures
            out.params[0] = 0.97f, out.params[1] = 1.0f;
        }
        __atomic_store_n(&shm_->seq, shm_->seq + 1, __ATOMIC_RELEASE);
        __atomic_thread_fence(__ATOMIC_RELEASE);
        shm_->push = out;
        shm_->written_ns = on ? mono_ns() : 0;
        __atomic_store_n(&shm_->seq, shm_->seq + 1, __ATOMIC_RELEASE);
        if (!on) munmap(shm_, sizeof(peek::HolesShm)), shm_ = nullptr;
        return true;
    }

private:
    peek::HolesShm* shm_ = nullptr;
};

// ---- Room View: the whole view in passthrough, exactly as the eye in SteamVR's menu ----
// SteamVR's compositor takes a message on its "vrcompositor_systemlayer" mailbox (IVRMailbox_001, not in openvr.h;
// found and tested on the Frame): set_camera_roomview_enabled_forsceneapps {enabled}. It shows the room over the game
// (VREvent_RoomViewShown 526 / Hidden 527 follow within 20 ms) and is not saved: nothing persists after a restart.
// Called through its vtable (slots 0 Register, 2 Send), not a C++ interface: GCC sees that nothing in this program
// implements an interface declared here and drops the calls as unreachable.
using MbRegister = uint32_t (*)(void* self, const char* name, uint64_t* handle);
using MbSend = uint32_t (*)(void* self, uint64_t handle, const char* target, const char* json);
inline void* vslot(void* self, int i) { return (*static_cast<void***>(self))[i]; }
constexpr uint32_t kRoomViewShown = 526, kRoomViewHidden = 527;
class RoomView {
public:
    // eye: the message the eye in SteamVR's menu sends (set_camera_roomview_enabled). The compositor picks: over the
    // game if one is running, else the room around the empty scene (the saved setting camera/enableConstructRoomView).
    // !eye: over the game only, never saved.
    bool set(bool on, bool eye = false) {
        if (!mb_) {
            vr::EVRInitError e = vr::VRInitError_None;
            mb_ = vr::VR_GetGenericInterface("IVRMailbox_001", &e);
            if (!mb_ || e != vr::VRInitError_None) return mb_ = nullptr, false;
            const std::string name = "zonepeek_roomview_" + std::to_string(getpid());
            if (reinterpret_cast<MbRegister>(vslot(mb_, 0))(mb_, name.c_str(), &h_) != 0) return mb_ = nullptr, false;
        }
        const std::string msg = std::string("{\"type\":\"") +
                                (eye ? "set_camera_roomview_enabled" : "set_camera_roomview_enabled_forsceneapps") +
                                "\",\"enabled\":" + (on ? "true}" : "false}");
        const uint32_t r = reinterpret_cast<MbSend>(vslot(mb_, 2))(mb_, h_, "vrcompositor_systemlayer", msg.c_str());
        log("room view %s%s (sent %u)", on ? "on" : "off", eye ? ", as the eye" : "", r);
        return r == 0;
    }
    bool shown = false;  // from the compositor's events

private:
    void* mb_ = nullptr;
    uint64_t h_ = 0;
};

// ---- bar icon, as Handpeek: one PNG file per state ----
enum class Dot { None, Green, Orange, Red };
constexpr int kIconW = 96, kIconPad = 20;
std::vector<uint8_t> bar_icon(Dot dot) {
    using P = ZonesPanel;
    auto sq = P::icon(kIconW, dot == Dot::Green ? P::kIconGreen : dot == Dot::Orange ? P::kIconOrange : dot == Dot::Red ? P::kIconRed : P::kIconNone);
    std::vector<uint8_t> out(static_cast<size_t>(kIconW) * (kIconW + kIconPad) * 4, 0);
    std::copy(sq.begin(), sq.end(), out.begin() + static_cast<size_t>(kIconW) * kIconPad * 4);
    return out;
}
// A PNG file of an RGBA picture (stored, not compressed), for SetOverlayFromFile and the menu picture.
bool write_png(const std::string& path, const uint8_t* rgba, int w, int h) {
    static uint32_t table[256];
    if (!table[1])
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
    std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    auto be32 = [](std::vector<uint8_t>& v, uint32_t x) {
        for (int s = 24; s >= 0; s -= 8) v.push_back(static_cast<uint8_t>(x >> s));
    };
    auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
        be32(out, static_cast<uint32_t>(data.size()));
        const size_t from = out.size();
        out.insert(out.end(), type, type + 4);
        out.insert(out.end(), data.begin(), data.end());
        uint32_t c = 0xFFFFFFFFu;
        for (size_t i = from; i < out.size(); ++i) c = table[(c ^ out[i]) & 0xFF] ^ (c >> 8);
        be32(out, c ^ 0xFFFFFFFFu);
    };
    std::vector<uint8_t> hdr;
    be32(hdr, static_cast<uint32_t>(w)), be32(hdr, static_cast<uint32_t>(h));
    hdr.insert(hdr.end(), {8, 6, 0, 0, 0});
    chunk("IHDR", hdr);
    std::vector<uint8_t> raw;
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba + static_cast<size_t>(y) * w * 4, rgba + static_cast<size_t>(y + 1) * w * 4);
    }
    std::vector<uint8_t> z = {0x78, 0x01};
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) a = (a + v) % 65521, b = (b + a) % 65521;
    for (size_t i = 0; i < raw.size();) {
        const size_t n = std::min<size_t>(65535, raw.size() - i);
        z.push_back(i + n == raw.size() ? 1 : 0);
        z.push_back(static_cast<uint8_t>(n)), z.push_back(static_cast<uint8_t>(n >> 8));
        z.push_back(static_cast<uint8_t>(~n)), z.push_back(static_cast<uint8_t>(~n >> 8));
        z.insert(z.end(), raw.begin() + i, raw.begin() + i + n);
        i += n;
    }
    be32(z, (b << 16) | a);
    chunk("IDAT", z);
    chunk("IEND", {});
    FILE* f = fopen((path + ".tmp").c_str(), "wb");
    if (!f) return false;
    const bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok && rename((path + ".tmp").c_str(), path.c_str()) == 0;
}

// ---- "Start with SteamVR", as Handpeek: off unless the user turns it on ----
std::string autostart_unit() { return home() + "/.config/systemd/user/zonepeek-autostart.service"; }
bool autostart_on() {
    return access(autostart_unit().c_str(), F_OK) == 0 &&
           system("/usr/bin/systemctl --user -q is-enabled zonepeek-autostart.service 2>/dev/null") == 0;
}
bool set_autostart(bool on) {
    const std::string unit = autostart_unit();
    if (!on) {
        system("/usr/bin/systemctl --user disable --now zonepeek-autostart.service >/dev/null 2>&1");
        unlink(unit.c_str());
        system("/usr/bin/systemctl --user daemon-reload >/dev/null 2>&1");
        log("Start with SteamVR: off");
        return true;
    }
    system(("/usr/bin/mkdir -p '" + unit.substr(0, unit.rfind('/')) + "'").c_str());
    FILE* f = fopen(unit.c_str(), "w");
    if (!f) return false;
    // Once per SteamVR start (a new compositor): not again after the user closes Zonepeek in the same session.
    fprintf(f,
            "[Unit]\nDescription=Start Zonepeek with SteamVR (turned on in Zonepeek's panel)\n\n"
            "[Service]\nExecStart=/bin/sh -c 'last=; while :; do p=$$(pgrep -x vrcompositor | head -n1); "
            "if [ -n \"$$p\" ] && [ \"$$p\" != \"$$last\" ]; then last=$$p; sleep 5; "
            "systemctl --user -q is-active zonepeek-holes.service || /usr/bin/systemd-run --user --unit=zonepeek-holes "
            "--collect --setenv=ZONEPEEK_RELAUNCHED=1 %%h/.local/share/zonepeek/current/bin/zonepeek-holes; fi; sleep 3; done'\n"
            "Restart=always\nRestartSec=5\n\n[Install]\nWantedBy=default.target\n");
    fclose(f);
    const int r = system("/usr/bin/systemctl --user daemon-reload && /usr/bin/systemctl --user enable --now "
                         "zonepeek-autostart.service >/dev/null 2>&1");
    log("Start with SteamVR: on%s", r == 0 ? "" : " (could not enable the service)");
    return r == 0;
}

// The PC stream is here: the compositor layer (Zonepeek's, or Handpeek's while Zonepeek has none) drew it lately.
bool stream_live(int64_t now) {
    for (const char* app : {"zonepeek", "handpeek"}) {
        const int fd = open((run_dir() + "/" + app + "-holes-beat").c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        peek::HolesBeat b{};
        const bool ok = pread(fd, &b, sizeof b, 0) == static_cast<ssize_t>(sizeof b);
        close(fd);
        if (ok && b.magic == peek::kBeatMagic && b.stream_ns > 0 && now - b.stream_ns < 1500000000LL) return true;
    }
    return false;
}

vr::VRNotificationId notify(vr::VROverlayHandle_t owner, const char* text) {
    if (owner == vr::k_ulOverlayHandleInvalid || !vr::VRNotifications()) return 0;
    vr::VRNotificationId id = 0;
    const auto r = vr::VRNotifications()->CreateNotification(owner, 0, vr::EVRNotificationType_Transient, text,
                                                              vr::EVRNotificationStyle_Application, nullptr, &id);
    return r == vr::VRNotificationError_OK ? id : 0;
}

// ---- small maths with OpenVR's matrices ----
V3 pos_of(const vr::HmdMatrix34_t& m) { return {m.m[0][3], m.m[1][3], m.m[2][3]}; }
V3 fwd_of(const vr::HmdMatrix34_t& m) { return {-m.m[0][2], -m.m[1][2], -m.m[2][2]}; }
vr::HmdMatrix34_t matrix_of(const Frame& f) {
    vr::HmdMatrix34_t m{};
    const V3 cols[3] = {f.x, f.y, f.n};
    for (int c = 0; c < 3; ++c)
        m.m[0][c] = static_cast<float>(cols[c].x), m.m[1][c] = static_cast<float>(cols[c].y), m.m[2][c] = static_cast<float>(cols[c].z);
    m.m[0][3] = static_cast<float>(f.c.x), m.m[1][3] = static_cast<float>(f.c.y), m.m[2][3] = static_cast<float>(f.c.z);
    return m;
}
// Where a ray meets a frame's plane: (x, y) in metres from its centre; false if it points away.
bool ray_hit(const Frame& f, V3 o, V3 d, double& x, double& y, double& t) {
    const double den = dot(d, f.n);
    if (std::fabs(den) < 1e-6) return false;
    t = dot(f.c - o, f.n) / den;
    if (t < 0) return false;
    const V3 p = o + d * t;
    x = f.px(p), y = f.py(p);
    return true;
}
std::string zone_label(const Zone& z) {
    return z.name + (z.opens == Opens::Always ? " · Always open" : " · Hand inside");
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--register")) return register_app() ? 0 : 1;
        if (!strcmp(argv[i], "--unregister")) {
            vr::EVRInitError err = vr::VRInitError_None;
            vr::VR_Init(&err, vr::VRApplication_Utility);
            if (err != vr::VRInitError_None) return 1;
            alpha_blending_off();
            vr::VRApplications()->RemoveApplicationManifest((home() + "/.local/share/zonepeek/zonepeek.vrmanifest").c_str());
            vr::VR_Shutdown();
            return 0;
        }
        if (!strcmp(argv[i], "--make-shaders")) {  // the installer: the layer's variants of SteamVR's shaders
            bool made = false;
            const bool ok = peek::ensure_shaders(made);
            std::printf("%s\n", ok ? (made ? "shaders made" : "shaders already there") : "could not make the shaders");
            return ok ? 0 : 1;
        }
        if (!strcmp(argv[i], "--write-icon") && i + 1 < argc) {  // the menu picture, for the build
            auto m = ZonesPanel::menu_picture();
            return write_png(argv[++i], m.data(), 256, 256) ? 0 : 1;
        }
    }
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    setvbuf(stderr, nullptr, _IOLBF, 0);

    const bool relaunched = getenv("ZONEPEEK_RELAUNCHED") != nullptr;
    unsetenv("ZONEPEEK_RELAUNCHED");
    vr::EVRInitError err = vr::VRInitError_None;
    for (int tries = relaunched ? 30 : 1;;) {
        vr::VR_Init(&err, vr::VRApplication_Overlay);
        if (err == vr::VRInitError_None || --tries <= 0 || g_signalled) break;
        sleep(2);
    }
    if (err != vr::VRInitError_None) {
        log("SteamVR not reachable: %s", vr::VR_GetVRInitErrorAsEnglishDescription(err));
        return 1;
    }
    if (relaunched) log("started with SteamVR");

    Settings set;
    load_settings(settings_path(), set);
    long long set_mtime = file_mtime_ns(settings_path());
    Store store;
    store.load(read_text(zones_path()));
    log("%zu zones loaded", store.zones.size());
    // Where the zones are now: they are saved in the space of the room's fingerprint; in memory they are moved to
    // SteamVR's raw space, by what the room keeper finds with the cameras (map_now: raw space -> fingerprint).
    RoomKeeper room;
    room.zones_exist(!store.zones.empty());
    room.start(config_dir() + "/room.map", [](const std::string& s) { log("%s", s.c_str()); });
    unsigned long long universe = 0, room_now = 0;
    peek::Rigid map_now;  // what store's zones of room_now are moved by
    RoomKeeper::Status room_st;
    Store backup;                 // the zones when the editor opened (Cancel puts them back)
    int room_seen = -1;
    auto check_room = [&]() -> bool {  // true if something changed
        room_st = room.status();
        const unsigned long long u =
            vr::VRSystem()->GetUint64TrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_CurrentUniverseId_Uint64);
        bool changed = u != universe || room_st.change != room_seen;
        universe = u, room_seen = room_st.change;
        if (!changed) return false;
        if (room_st.usable()) {
            if (room_st.room != room_now) {  // another fingerprint: the zones of the last one go back to its space
                move_zones(store, map_now, room_now), move_zones(backup, map_now, room_now);
                map_now = peek::Rigid{}, room_now = room_st.room;
            }
            const peek::Rigid m = room_st.map_from_room.inverse() * map_now;
            move_zones(store, m, room_now), move_zones(backup, m, room_now);
            map_now = room_st.map_from_room;
        }
        for (Zone& z : store.zones)
            z.here = z.room ? room_st.usable() && z.room == room_now : z.universe != 0 && z.universe == u;
        return true;
    };
    check_room();
    auto save_zones = [&]() {
        Store s = store;
        move_zones(s, map_now, room_now);
        if (!write_text(zones_path(), s.save())) log("can't save %s", zones_path().c_str());
    };

    // Controller input (only used while the editor is open)
    const std::string share = exe_dir_path() + "/../share/zonepeek";
    vr::VRActionSetHandle_t act_set = 0;
    vr::VRActionHandle_t act_click = 0, act_toggle = 0, act_undo = 0, act_tip = 0, act_shape = 0;
    vr::VRInputValueHandle_t hand_src[2] = {0, 0};
    {
        char real[PATH_MAX];
        const std::string m = share + "/input/actions.json";
        const auto e = vr::VRInput()->SetActionManifestPath(realpath(m.c_str(), real) ? real : m.c_str());
        vr::VRInput()->GetActionSetHandle("/actions/zones", &act_set);
        vr::VRInput()->GetActionHandle("/actions/zones/in/click", &act_click);
        vr::VRInput()->GetActionHandle("/actions/zones/in/toggle", &act_toggle);
        vr::VRInput()->GetActionHandle("/actions/zones/in/undo", &act_undo);
        vr::VRInput()->GetActionHandle("/actions/zones/in/tip", &act_tip);
        vr::VRInput()->GetActionHandle("/actions/zones/in/shape", &act_shape);
        vr::VRInput()->GetInputSourceHandle("/user/hand/left", &hand_src[0]);
        vr::VRInput()->GetInputSourceHandle("/user/hand/right", &hand_src[1]);
        log("controller actions: %d", static_cast<int>(e));
    }

    // Dashboard panel and bar icon
    vr::IVROverlay* ov = vr::VROverlay();
    std::string e;
    peek::VkTextures vk;
    const bool have_vk = vk.init(e);
    if (!have_vk) log("no panel: %s", e.c_str());
    peek::VkTextures::Target panel_tex;
    std::array<peek::VkTextures::Target, Store::kMaxZones + 1> zone_tex;  // the zones, then the one being drawn
    if (have_vk) {
        vk.own(panel_tex);
        for (auto& t : zone_tex) vk.own(t);
    }
    vr::VROverlayHandle_t panel_ov = vr::k_ulOverlayHandleInvalid, thumb_ov = vr::k_ulOverlayHandleInvalid;
    bool icon_written[4] = {};
    auto show_icon = [&](Dot dot) {
        if (thumb_ov == vr::k_ulOverlayHandleInvalid) return false;
        const std::string file = run_dir() + "/zonepeek-icon-" + std::to_string(static_cast<int>(dot)) + ".png";
        bool& done = icon_written[static_cast<int>(dot)];
        if (!done) {
            auto icon = bar_icon(dot);
            done = write_png(file, icon.data(), kIconW, kIconW + kIconPad);
        }
        return done && ov->SetOverlayFromFile(thumb_ov, file.c_str()) == vr::VROverlayError_None;
    };
    int panel_h = ZonesPanel::height(static_cast<int>(store.zones.size()));
    auto panel_size = [&]() {
        ov->SetOverlayWidthInMeters(panel_ov, 2.0f * ZonesPanel::kW / 900.0f);
        vr::HmdVector2_t scale{static_cast<float>(ZonesPanel::kW), static_cast<float>(panel_h)};
        ov->SetOverlayMouseScale(panel_ov, &scale);
    };
    if (have_vk) {
        if (ov->CreateDashboardOverlay("zonepeek.holes.panel", "Zonepeek", &panel_ov, &thumb_ov) == vr::VROverlayError_None) {
            panel_size();
            ov->SetOverlayInputMethod(panel_ov, vr::VROverlayInputMethod_Mouse);
            ov->SetOverlayFlag(panel_ov, vr::VROverlayFlags_EnableControlBarClose, true);  // "Close" in the bar
            show_icon(Dot::Orange);
        } else {
            log("can't add the dashboard panel");
        }
    }
    ZonesPanel panel;
    if (FILE* vf = fopen((exe_dir_path() + "/../VERSION").c_str(), "r")) {
        char vb[64] = {};
        if (fgets(vb, sizeof vb, vf)) panel.version = vb;
        fclose(vf);
        while (!panel.version.empty() && (panel.version.back() == '\n' || panel.version.back() == ' ')) panel.version.pop_back();
    }
    VrbootLink vrboot;
    vrboot.start();
    VrbootLink::Status pc_status;
    int64_t restart_armed_until = 0;
    int restart_left_shown = 0;
    bool autostart = autostart_on();
    PanelStatus status;
    Dot shown_dot = Dot::None;
    // The bar sometimes misses an icon change (two in the same second: it then shows a question mark until the next
    // change, seen with Handpeek 2026-12-21): the icon is set again 2 s after each change and when the dashboard opens.
    int64_t icon_again_ns = 0;
    bool panel_dirty = true, panel_drawn = false;
    int64_t last_status = 0, stream_seen_ns = 0, stream_warned_ns = 0;
    const int64_t started_ns = mono_ns();
    vr::VRNotificationId stream_note = 0;

    // ---- the editor ----
    // Everything is done with the controllers, nothing to aim at: a violet ball at the top of each controller (top
    // left on the right one, top right on the left one) is where the next corner goes. A label next to the ball says
    // what happens, a legend lists the buttons that do something right now, a banner at the top says what to do.
    bool editing = false, drawn = false, passthrough = true;
    Shape shape = Shape::Rect;
    std::vector<V3> draft;        // corners so far (rectangle) or {centre} (circle)
    V3 draft_facing;
    int draft_hand = -1;          // the controller drawing the zone in progress
    int redraw = -1;              // the zone being drawn again ("Redraw" in the panel), or -1: a new zone
    int drag_zone = -1, drag_corner = -1, drag_hand = -1;  // a corner (4: a circle's edge) moved with the trigger held
    int hover_zone = -1, hover_corner = -1;  // what the active ball touches (corner -1: inside the zone)
    int active = 1;               // the controller the label and legend follow (the last one used)
    int64_t b_down_ns = 0;        // B held since (0: not held)
    bool b_used = false;          // this B press already did its "hold" action
    int delete_armed = -1;        // panel: Delete pressed once on this zone
    int64_t delete_until = 0;
    std::array<vr::VROverlayHandle_t, Store::kMaxZones + 1> zone_ov;
    zone_ov.fill(vr::k_ulOverlayHandleInvalid);
    std::array<Outline, Store::kMaxZones + 1> outlines;
    vr::VROverlayHandle_t ball_ov[2] = {vr::k_ulOverlayHandleInvalid, vr::k_ulOverlayHandleInvalid};
    vr::VROverlayHandle_t label_ov = vr::k_ulOverlayHandleInvalid, legend_ov = vr::k_ulOverlayHandleInvalid,
                          banner_ov = vr::k_ulOverlayHandleInvalid, card_ov = vr::k_ulOverlayHandleInvalid;
    peek::VkTextures::Target ball_tex[2], label_tex, legend_tex, banner_tex, card_tex;
    if (have_vk) vk.own(ball_tex[0]), vk.own(ball_tex[1]), vk.own(label_tex), vk.own(legend_tex), vk.own(banner_tex), vk.own(card_tex);
    Canvas ball_pic(Bits::kBall, Bits::kBall), label_pic(Bits::kLabelW, Bits::kLabelH),
        legend_pic(Bits::kLegendW, Bits::kLegendH), banner_pic(Bits::kBannerW, Bits::kBannerH),
        card_pic(Bits::kCardW, Bits::kCardH);
    // The room step: before anything is drawn, a big card in the middle of the view until the room is learned (or
    // recognised). Skipped only on purpose (B held); the panel then says so until it is done.
    bool step = false, step_skipped = false, step_only = false, step_learned = false;
    int64_t step_done_ns = 0, step_moved_ns = 0;
    float step_progress = -1;
    int64_t card_ns = 0;
    std::string shown_card = "-";
    std::string shown_label = "-", shown_legend = "-", shown_banner = "-";
    float shown_ring = -1;
    bool zones_dirty = true;
    FullPassthrough full;  // (no longer used for the editor: Room View instead)
    ZoneCutter cutter;
    cutter.start();
    HandInside hand_inside;
    std::vector<bool> open_now;
    bool alpha_wanted = false;
    int64_t alpha_check = 0;
    RoomView room_view;
    // What the eye showed before the editor opened, put back when it closes: over the game (events), and around the
    // empty scene (camera/enableConstructRoomView, a saved setting: also kept in a file, so a crash can't leave it
    // changed: put back at the next start).
    bool room_view_before = false, construct_before = true, room_want = true;
    const std::string construct_mark = config_dir() + "/construct-roomview-before";
    auto construct_get = [&]() {
        vr::EVRSettingsError se = vr::VRSettingsError_None;
        const bool v = vr::VRSettings()->GetBool("camera", "enableConstructRoomView", &se);
        return se == vr::VRSettingsError_None ? v : true;
    };
    auto construct_restore = [&](bool v) {
        if (construct_get() != v) {
            vr::EVRSettingsError se = vr::VRSettingsError_None;
            vr::VRSettings()->SetBool("camera", "enableConstructRoomView", v, &se);
            log("camera/enableConstructRoomView put back to %d (%d)", v ? 1 : 0, se);
        }
        unlink(construct_mark.c_str());
    };
    {
        const std::string t = read_text(construct_mark);
        if (!t.empty()) construct_restore(t[0] == '1');  // left by a crash while editing
    }
    std::string note;  // a short message in the banner (why something didn't happen)
    int64_t note_until = 0;

    // Where the ball sits on each controller, from its "tip" pose (metres: x right, y up, z back): top left on the
    // right controller, top right on the left one. ~/.config/zonepeek/ball.conf ("left x y z", "right x y z")
    // moves it.
    V3 ball_at[2] = {{0.02, 0.015, 0.0}, {-0.02, 0.015, 0.0}};
    int64_t tip_relearn[2] = {0, 0};  // "Hand inside": when to check again where each controller's tip is
    if (FILE* f = fopen((config_dir() + "/ball.conf").c_str(), "r")) {
        char side[16];
        double x, y, z;
        while (fscanf(f, " %15s %lf %lf %lf", side, &x, &y, &z) == 4) ball_at[strcmp(side, "right") == 0 ? 1 : 0] = {x, y, z};
        fclose(f);
    }

    auto overlay = [&](const char* key, const char* name, float width, int order) {
        vr::VROverlayHandle_t h = vr::k_ulOverlayHandleInvalid;
        if (ov->CreateOverlay(key, name, &h) != vr::VROverlayError_None) return vr::k_ulOverlayHandleInvalid;
        ov->SetOverlayWidthInMeters(h, width);
        ov->SetOverlaySortOrder(h, order);
        return h;
    };
    // the zones' outlines: while editing, and all the time with "Glowing zones"
    auto make_zone_ovs = [&]() {
        if (!have_vk || zone_ov[0] != vr::k_ulOverlayHandleInvalid) return;
        for (size_t i = 0; i < zone_ov.size(); ++i)
            zone_ov[i] = overlay(("zonepeek.zone" + std::to_string(i)).c_str(), "Zonepeek: zone", 0.5f, 110);
        zones_dirty = true;
    };
    auto drop_zone_ovs = [&]() {
        for (auto& o : zone_ov)
            if (o != vr::k_ulOverlayHandleInvalid) ov->DestroyOverlay(o), o = vr::k_ulOverlayHandleInvalid;
    };
    // One zone's outline on its overlay (logged, to check where it goes).
    auto put_outline = [&](size_t i, const std::vector<V3>& pts, double radius, bool closed, bool dashed, const std::string& label,
                           V3 toward, int sel_corner, bool quiet) {
        Outline& o = outlines[i];
        o.draw(pts, radius, closed, dashed, label, toward, sel_corner);
        const vr::HmdMatrix34_t m = matrix_of(o.f);
        const auto e1 = ov->SetOverlayWidthInMeters(zone_ov[i], static_cast<float>(o.f.w));
        const auto e2 = ov->SetOverlayTransformAbsolute(zone_ov[i], vr::TrackingUniverseRawAndUncalibrated, &m);
        const bool up = vk.upload(zone_tex[i], o.pic.data(), o.pic.width(), o.pic.height(), ov, zone_ov[i]);
        const auto e3 = ov->ShowOverlay(zone_ov[i]);
        if (!quiet)
            log("outline %zu: centre (%+.2f %+.2f %+.2f), %.2f m wide, facing (%+.2f %+.2f %+.2f); errors %d %d %d, upload %d", i,
                o.f.c.x, o.f.c.y, o.f.c.z, o.f.w, o.f.n.x, o.f.n.y, o.f.n.z, static_cast<int>(e1), static_cast<int>(e2),
                static_cast<int>(e3), up ? 1 : 0);
    };
    auto make_overlays = [&]() {
        if (!have_vk || banner_ov != vr::k_ulOverlayHandleInvalid) return;
        make_zone_ovs();
        ball_ov[0] = overlay("zonepeek.editor.ball.left", "Zonepeek: ball", 0.04f, 130);
        ball_ov[1] = overlay("zonepeek.editor.ball.right", "Zonepeek: ball", 0.04f, 130);
        label_ov = overlay("zonepeek.editor.label", "Zonepeek: label", 0.16f, 131);
        legend_ov = overlay("zonepeek.editor.legend", "Zonepeek: buttons", 0.15f, 131);
        banner_ov = overlay("zonepeek.editor.banner", "Zonepeek: what to do", 0.95f, 132);
        vr::HmdMatrix34_t at{};  // the banner: 1.2 m ahead of the eyes, high in the view
        at.m[0][0] = at.m[1][1] = at.m[2][2] = 1;
        at.m[1][3] = 0.36f, at.m[2][3] = -1.2f;
        ov->SetOverlayTransformTrackedDeviceRelative(banner_ov, vr::k_unTrackedDeviceIndex_Hmd, &at);
        card_ov = overlay("zonepeek.editor.card", "Zonepeek: your room", 1.1f, 140);
        at.m[1][3] = -0.02f;  // in the middle
        ov->SetOverlayTransformTrackedDeviceRelative(card_ov, vr::k_unTrackedDeviceIndex_Hmd, &at);
        shown_label = shown_legend = shown_banner = shown_card = "-", shown_ring = -1;
    };
    auto drop_overlays = [&]() {
        auto drop = [&](vr::VROverlayHandle_t& h) {
            if (h != vr::k_ulOverlayHandleInvalid) ov->DestroyOverlay(h), h = vr::k_ulOverlayHandleInvalid;
        };
        if (!set.ghost_zones) drop_zone_ovs();
        zones_dirty = true;
        drop(ball_ov[0]), drop(ball_ov[1]), drop(label_ov), drop(legend_ov), drop(banner_ov), drop(card_ov);
    };
    auto show_editor = [&](bool on) {  // hidden while the menu is open
        for (auto h : {ball_ov[0], ball_ov[1], label_ov, legend_ov, banner_ov})
            if (h != vr::k_ulOverlayHandleInvalid) on && !step ? ov->ShowOverlay(h) : ov->HideOverlay(h);
        if (card_ov != vr::k_ulOverlayHandleInvalid) on && step ? ov->ShowOverlay(card_ov) : ov->HideOverlay(card_ov);
    };
    auto say = [&](const std::string& s) { note = s, note_until = mono_ns() + 4000000000LL; };
    auto resize_panel = [&]() {
        panel_h = ZonesPanel::height(static_cast<int>(store.zones.size()));
        if (panel_ov != vr::k_ulOverlayHandleInvalid) panel_size();
    };
    auto learn_new_room = [&]() {
        room.learn(true);
        check_room();
        for (Zone& z : store.zones)
            if (!z.room && z.universe && z.universe == universe) z.room = room_now, z.here = true;
        zones_dirty = panel_dirty = true;
    };
    auto start_editing = [&](int zone_to_redraw) {
        editing = true, drawn = false, passthrough = true, redraw = zone_to_redraw;
        step = true, step_skipped = step_only = step_learned = false, step_done_ns = 0, step_progress = -1;
        shape = redraw >= 0 ? store.zones[redraw].shape : Shape::Rect;
        draft.clear(), draft_hand = drag_zone = drag_corner = hover_zone = -1, b_down_ns = 0;
        // The room is learned while the zones are drawn. Zones that are here now (from before the fingerprints too)
        // go with it; with the room not found, it is learned from nothing and its old zones stay to be drawn again.
        backup = store;
        check_room();
        if (room_st.state == RoomKeeper::State::NoMap || room_st.state == RoomKeeper::State::NotFound) learn_new_room();
        else room.learn(false);  // known, or still being looked for (nothing can be drawn until it is found or not)
        room_view_before = room_view.shown, construct_before = construct_get(), room_want = true;
        mkdir(config_dir().c_str(), 0755);
        write_text(construct_mark, construct_before ? "1\n" : "0\n");
        room_view.set(true, true);
        make_overlays();
        zones_dirty = panel_dirty = true;
        log("editor: open%s", redraw >= 0 ? " (redraw)" : "");
    };
    auto stop_editing = [&](bool keep) {
        editing = false;
        room_view.set(room_view_before);  // over the game: as before
        construct_restore(construct_before);   // around the empty scene: as before
        drop_overlays();
        bool any = false;
        for (const Zone& z : store.zones) any = any || (z.room && z.room == room_now);
        if (!keep) store = backup;
        if (keep && any) room.keep_learned();  // (nothing drawn here: the last room's fingerprint stays)
        else room.forget_learned();
        check_room();
        save_zones();
        resize_panel();
        panel_dirty = true;
        log("editor: %s, %zu zones", keep ? "done" : "cancelled", store.zones.size());
    };
    auto add_zone = [&](Zone z) {
        if (redraw >= 0 && redraw < static_cast<int>(store.zones.size())) {  // the same zone, drawn again
            const Zone& old = store.zones[redraw];
            z.id = old.id, z.name = old.name, z.opens = old.opens, z.on = old.on;
            z.universe = universe, z.room = room_now, z.here = true;
            store.zones[redraw] = z;
            log("editor: %s drawn again", z.name.c_str());
            redraw = -1;
        } else {
            z.id = store.next_id();
            z.name = "Zone " + std::to_string(z.id);
            z.universe = universe, z.room = room_now, z.here = true;
            store.zones.push_back(z);
            log("editor: %s added (%s)", z.name.c_str(), z.shape == Shape::Rect ? "rectangle" : "circle");
        }
        save_zones();
        zones_dirty = true;
    };

    while (!g_stop) {
        const int64_t now = mono_ns();
        {
            const long long mt = file_mtime_ns(settings_path());
            if (mt != set_mtime) set_mtime = mt, load_settings(settings_path(), set), panel_dirty = true;
        }
        if (icon_again_ns && now > icon_again_ns) {
            icon_again_ns = 0;
            if (shown_dot != Dot::None) show_icon(shown_dot);
        }
        room.zones_exist(!store.zones.empty() || (editing && !backup.zones.empty()));
        if (check_room()) zones_dirty = true, panel_dirty = true, last_status = 0;
        vr::VREvent_t ev;
        while (vr::VRSystem()->PollNextEvent(&ev, sizeof ev))
        {
            if (ev.eventType == vr::VREvent_Quit) vr::VRSystem()->AcknowledgeQuit_Exiting(), g_stop = true;
            else if (ev.eventType == vr::VREvent_DashboardActivated && shown_dot != Dot::None) icon_again_ns = now + 500000000LL;
            if (ev.eventType == kRoomViewShown || ev.eventType == kRoomViewHidden) {
                room_view.shown = ev.eventType == kRoomViewShown;
                log("room view is %s", room_view.shown ? "shown" : "hidden");
            }
        }
        while (panel_ov != vr::k_ulOverlayHandleInvalid && ov->PollNextOverlayEvent(panel_ov, &ev, sizeof ev)) {
            if (ev.eventType == vr::VREvent_OverlayClosed) {  // "Close" in the bar: quit
                log("closed from the dashboard's bar");
                g_stop = true;
                continue;
            }
            if (ev.eventType != vr::VREvent_MouseButtonDown) continue;
            int zi = -1;
            const Action a = panel.hit(static_cast<int>(ev.data.mouse.x), panel_h - static_cast<int>(ev.data.mouse.y), zi);
            bool save_set = true;
            switch (a) {
                case Action::Toggle: set.enabled = !set.enabled; break;
                case Action::Ghost: set.ghost_zones = !set.ghost_zones, zones_dirty = true; break;
                case Action::FeatherDown: set.feather_pct -= 5; break;
                case Action::FeatherUp: set.feather_pct += 5; break;
                case Action::OpacityDown: set.opacity_pct -= 10; break;
                case Action::OpacityUp: set.opacity_pct += 10; break;
                case Action::ShowDown: set.show_after_ms -= 50; break;
                case Action::ShowUp: set.show_after_ms += 50; break;
                case Action::HoldDown:
                case Action::HoldUp: {
                    const int n = sizeof(kHoldSteps) / sizeof(int);
                    int i = 0;
                    while (i < n - 1 && kHoldSteps[i] < set.hold_ms) ++i;
                    i = a == Action::HoldUp ? std::min(i + 1, n - 1) : std::max(i - 1, 0);
                    set.hold_ms = kHoldSteps[i];
                    break;
                }
                case Action::Edit:  // "Edit zones", then "Done"
                    save_set = false;
                    if (editing) stop_editing(true);
                    else start_editing(-1);
                    break;
                case Action::LearnRoom:
                    save_set = false;
                    if (!editing) start_editing(-1), step_only = true;
                    break;
                case Action::Cancel: save_set = false, stop_editing(false); break;
                case Action::Redraw:
                    save_set = false;
                    if (zi >= 0 && zi < static_cast<int>(store.zones.size()) && !editing) start_editing(zi);
                    break;
                case Action::Delete:  // twice: "Delete", then "Sure?"
                    save_set = false;
                    if (zi >= 0 && zi < static_cast<int>(store.zones.size())) {
                        if (delete_armed == zi && delete_until > now) {
                            log("%s deleted from the panel", store.zones[zi].name.c_str());
                            store.zones.erase(store.zones.begin() + zi), save_zones(), resize_panel(), delete_armed = -1, zones_dirty = true;
                        } else {
                            delete_armed = zi, delete_until = now + 4000000000LL;
                        }
                    }
                    break;
                case Action::ZoneOn:
                case Action::ZoneAlways:
                case Action::ZoneHand:
                    save_set = false;
                    if (zi >= 0 && zi < static_cast<int>(store.zones.size())) {
                        Zone& z = store.zones[zi];
                        if (a == Action::ZoneOn) z.on = !z.on;
                        else z.opens = a == Action::ZoneAlways ? Opens::Always : Opens::HandInside;
                        save_zones();
                        zones_dirty = true;
                    }
                    break;
                case Action::Autostart: save_set = false, set_autostart(!autostart), autostart = autostart_on(); break;
                case Action::PcStart: save_set = false, vrboot.request("start"); break;
                case Action::PcRestart:
                    save_set = false;
                    if (restart_armed_until > now) vrboot.request("restart"), restart_armed_until = 0;
                    else restart_armed_until = now + 5000000000LL;
                    break;
                case Action::PcSetup: save_set = false, vrboot.request("setup"); break;
                case Action::PcPair: save_set = false, ov->ShowDashboard("vrboot.panel"); break;
                case Action::Realign:
                case Action::None: save_set = false; break;
            }
            if (save_set) set.clamp(), save_settings(settings_path(), set), set_mtime = file_mtime_ns(settings_path());
            panel_dirty = true;
            if (a != Action::Delete) delete_armed = -1;
            status.editing = editing, status.drawn = drawn, status.delete_armed = delete_armed;
        }

        if (now - last_status > 1000000000LL) {
            last_status = now;
            PanelStatus st = status;
            const bool live = stream_live(now);
            if (live) stream_seen_ns = now;
            const bool worn = vr::VRSystem()->GetTrackedDeviceActivityLevel(vr::k_unTrackedDeviceIndex_Hmd) ==
                              vr::k_EDeviceActivityLevel_UserInteraction;
            const bool lost = worn && now - std::max(stream_seen_ns, started_ns) > 40000000000LL;
            st.link = live ? 0 : lost ? 2 : 1;
            vr::EVRSettingsError cse = vr::VRSettingsError_None;
            const bool cam = vr::VRSettings()->GetBool("camera", "enableCamera", &cse);
            st.camera = cse != vr::VRSettingsError_None || cam;
            st.editing = editing, st.drawn = drawn, st.moved = false;
            st.hands = status.hands;
            st.room = static_cast<int>(room_st.state), st.learning = room_st.learning && !room_st.sides.done();
            if (st.learning && st.room == 3 && !room_st.cameras) st.room = 5;
            const bool waiting = !room_st.usable() && room_st.state != RoomKeeper::State::NoMap;
            // (NoMap: zones from before the fingerprints)
            st.unlearned = !st.learning && !room_st.sides.done() &&
                           (room_st.usable() || (room_st.state == RoomKeeper::State::NoMap && !store.zones.empty()));
            for (const Zone& z : store.zones) st.moved = st.moved || (!z.here && (!waiting || !z.room));
            if (delete_armed >= 0 && now > delete_until) delete_armed = -1;
            st.delete_armed = delete_armed;
            const Dot dot = !set.enabled ? Dot::None : st.link == 0 ? Dot::Green : st.link == 1 ? Dot::Orange : Dot::Red;
            if (dot != shown_dot) show_icon(dot), shown_dot = dot, icon_again_ns = now + 2000000000LL;
            if (st.link == 2) {
                if (!stream_warned_ns || now - stream_warned_ns > 300000000000LL) {
                    stream_note = notify(panel_ov, "Zonepeek: the Steam Frame is not connected to SteamVR on the PC.");
                    stream_warned_ns = now;
                }
            } else {
                stream_warned_ns = 0;
                if (stream_note && live) vr::VRNotifications()->RemoveNotification(stream_note), stream_note = 0;
            }
            if (st.link != status.link || st.camera != status.camera || st.editing != status.editing || st.drawn != status.drawn ||
                st.delete_armed != status.delete_armed || st.room != status.room || st.learning != status.learning || st.moved != status.moved || st.unlearned != status.unlearned)
                panel_dirty = true;
            status = st;
        }
        vrboot.set_visible(ov->IsDashboardVisible());
        if (vrboot.changed.exchange(false)) {
            const VrbootLink::Status ps = vrboot.status();
            if (ps != pc_status) pc_status = ps, panel_dirty = true;
        }
        {
            const int left = restart_armed_until > now ? static_cast<int>((restart_armed_until - now + 999999999LL) / 1000000000LL) : 0;
            if (left != restart_left_shown) restart_left_shown = left, panel_dirty = true;
        }
        if (panel_dirty && panel_ov != vr::k_ulOverlayHandleInvalid && (!panel_drawn || ov->IsDashboardVisible())) {
            panel_drawn = true;
            PcCard pc;
            pc.installed = pc_status.installed, pc.setting_up = pc_status.setting_up, pc.state = pc_status.state;
            pc.restart_armed = restart_left_shown;
            const Canvas& c = panel.draw(set, store, open_now, status, pc, autostart);
            vk.upload(panel_tex, c.data(), ZonesPanel::kW, c.height(), ov, panel_ov);
            panel_dirty = false;
        }

        // the zones in the game: open now, outside the editor ("Always open", or "Hand inside" with a hand or a
        // controller in it)
        bool hand_zones = false;
        {
            std::vector<bool> o(store.zones.size(), false), can(store.zones.size(), false);
            for (size_t i = 0; i < store.zones.size() && i < static_cast<size_t>(peek::kZones); ++i) {
                const Zone& z = store.zones[i];
                const bool may = !editing && set.enabled && z.on && z.here;
                o[i] = may && z.opens == Opens::Always;
                can[i] = may && z.opens == Opens::HandInside;
                hand_zones = hand_zones || can[i];
            }
            if (hand_zones && act_set) {  // where the ball sits on each controller (the tip "Hand inside" uses)
                vr::VRActiveActionSet_t as{};
                as.ulActionSet = act_set;
                vr::VRInput()->UpdateActionState(&as, sizeof as, 1);
                for (int h = 0; h < 2; ++h) {
                    vr::InputPoseActionData_t pd{};
                    vr::VRInput()->GetPoseActionDataForNextFrame(act_tip, vr::TrackingUniverseRawAndUncalibrated, &pd, sizeof pd, hand_src[h]);
                    if (!pd.bActive || !pd.pose.bPoseIsValid || (hand_inside.tip_known[h] && now < tip_relearn[h])) continue;
                    const auto& m = pd.pose.mDeviceToAbsoluteTracking.m;
                    const V3 bo = ball_at[h];
                    hand_inside.learn_tip(h, {m[0][3] + m[0][0] * bo.x + m[0][1] * bo.y + m[0][2] * bo.z,
                                              m[1][3] + m[1][0] * bo.x + m[1][1] * bo.y + m[1][2] * bo.z,
                                              m[2][3] + m[2][0] * bo.x + m[2][1] * bo.y + m[2][2] * bo.z});
                    tip_relearn[h] = now + 5000000000LL;
                }
            }
            bool may_open = false;
            for (size_t i = 0; i < o.size(); ++i) may_open = may_open || o[i] || can[i];
            room.zones_can_open(may_open);
            const std::vector<bool> by_hand = hand_inside.update(store.zones, can, hand_zones, set.show_after_ms, set.hold_ms, now);
            for (size_t i = 0; i < o.size(); ++i) o[i] = o[i] || by_hand[i];
            const int chip = static_cast<int>(hand_inside.chip);
            if (chip != status.hands) status.hands = chip, panel_dirty = true;
            if (o != open_now) {
                open_now = o, panel_dirty = true;
                int n = 0;
                for (bool b : o) n += b;
                log("zones open in the game: %d", n);
            }
            ZoneCutter::Input in;
            in.zones = store.zones, in.open = open_now;
            in.feather_m = set.feather_pct * 0.001f;  // 30 % -> 3 cm outside the zone's edge
            in.opacity = set.opacity_pct / 100.0f;
            cutter.set(std::move(in));
            // SteamVR shows the room through the holes only with camera/forceSceneAlphaBlending on (about 3 W). On
            // while a zone can open; checked every 2 s, as Handpeek may turn it off when it quits.
            bool want = false;
            for (bool b : open_now) want = want || b;
            if (want && (want != alpha_wanted || now > alpha_check)) alpha_blending_on(), alpha_check = now + 2000000000LL;
            if (!want && alpha_wanted && !editing) alpha_blending_off();
            alpha_wanted = want;
        }

        if (!editing) {
            // "Glowing zones": the outlines stay in the room, without labels, until it is turned off
            if (set.ghost_zones && have_vk) {
                make_zone_ovs();
                if (zones_dirty) {
                    vr::TrackedDevicePose_t gp{};
                    vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseRawAndUncalibrated, 0, &gp, 1);
                    const V3 head = pos_of(gp.mDeviceToAbsoluteTracking);
                    for (size_t i = 0; i < zone_ov.size(); ++i) {
                        if (i >= store.zones.size() || !store.zones[i].on || !store.zones[i].here) {
                            ov->HideOverlay(zone_ov[i]);
                            continue;
                        }
                        const Zone& z = store.zones[i];
                        if (z.shape == Shape::Rect) put_outline(i, {z.corner, z.corner + 4}, 0, true, false, "", head, -1, false);
                        else put_outline(i, {z.centre}, z.radius, true, false, "", z.centre + z.facing, -1, false);
                    }
                    zones_dirty = false;
                }
            } else if (zone_ov[0] != vr::k_ulOverlayHandleInvalid) {
                drop_zone_ovs();
            }
            usleep(hand_zones ? 20000 : 100000);  // a hand going in a "Hand inside" zone: seen within 20 ms
            continue;
        }

        // ---------------- the editor ----------------
        if (room_st.state == RoomKeeper::State::NotFound) learn_new_room();  // looked for since the editor opened
        vr::TrackedDevicePose_t hp{};
        vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseRawAndUncalibrated, 0, &hp, 1);
        const V3 head = pos_of(hp.mDeviceToAbsoluteTracking);
        const bool dash = ov->IsDashboardVisible();
        static bool was_dash = true;
        if (dash != was_dash) {
            show_editor(!dash);
            if (!dash && !drawn) drawn = true, panel_dirty = true;  // the menu was closed: step 2 next time it opens
            was_dash = dash;
        }
        passthrough = room_want;  // the same switch as the eye in SteamVR's menu
        if (dash) {
            usleep(30000);
            continue;
        }

        // the controllers: each one's ball, and its buttons
        const int64_t now2 = mono_ns();
        V3 ball[2];
        bool ok[2] = {false, false}, trig_down[2] = {false, false}, trig_held[2] = {false, false}, grip_down = false,
             a_down = false, b_held = false;
        if (act_set) {
            vr::VRActiveActionSet_t as{};
            as.ulActionSet = act_set;
            vr::VRInput()->UpdateActionState(&as, sizeof as, 1);
            for (int h = 0; h < 2; ++h) {
                vr::InputPoseActionData_t p{};
                vr::VRInput()->GetPoseActionDataForNextFrame(act_tip, vr::TrackingUniverseRawAndUncalibrated, &p, sizeof p, hand_src[h]);
                if (p.bActive && p.pose.bPoseIsValid) {
                    const auto& m = p.pose.mDeviceToAbsoluteTracking.m;
                    const V3 o = ball_at[h];
                    ball[h] = {m[0][3] + m[0][0] * o.x + m[0][1] * o.y + m[0][2] * o.z, m[1][3] + m[1][0] * o.x + m[1][1] * o.y + m[1][2] * o.z,
                               m[2][3] + m[2][0] * o.x + m[2][1] * o.y + m[2][2] * o.z};
                    ok[h] = true;
                }
                vr::InputDigitalActionData_t c{};
                vr::VRInput()->GetDigitalActionData(act_click, &c, sizeof c, hand_src[h]);
                trig_held[h] = c.bActive && c.bState;
                trig_down[h] = trig_held[h] && c.bChanged;
                if (trig_down[h]) active = h;
            }
            vr::InputDigitalActionData_t g{}, t{}, u{};
            vr::VRInput()->GetDigitalActionData(act_shape, &g, sizeof g, vr::k_ulInvalidInputValueHandle);
            vr::VRInput()->GetDigitalActionData(act_toggle, &t, sizeof t, vr::k_ulInvalidInputValueHandle);
            vr::VRInput()->GetDigitalActionData(act_undo, &u, sizeof u, vr::k_ulInvalidInputValueHandle);
            grip_down = g.bActive && g.bState && g.bChanged;
            a_down = t.bActive && t.bState && t.bChanged;
            b_held = u.bActive && u.bState;
            if (u.bActive && u.bChanged && u.bState) b_down_ns = now2, b_used = false;
        }
        if (draft_hand >= 0) active = draft_hand;
        if (drag_hand >= 0) active = drag_hand;
        if (!ok[active] && ok[1 - active]) active = 1 - active;
        const V3 tip = ball[active];
        const bool tip_ok = ok[active];
        const bool full_now = redraw < 0 && static_cast<int>(store.zones.size()) >= Store::kMaxZones;

        // the room step
        if (!room_st.usable() && !step) step = true, step_done_ns = 0, step_learned = false, show_editor(true);  // lost while drawing
        if (step) {
            const Rgba violet{156, 123, 255, 255}, green{89, 191, 64, 255}, amber{229, 179, 59, 255};
            using Sides = peek::RoomSides;
            const Sides& sides = room_st.sides;
            const float p = sides.progress() + 0.01f * sides.count(Sides::Bare);
            const bool learning = room_st.usable() && !sides.done() && !step_skipped;
            if (p != step_progress) step_progress = p, step_moved_ns = now2;
            // where the head looks, among the parts of the room
            const auto& hm = hp.mDeviceToAbsoluteTracking.m;
            const peek::Rigid& mr = room_st.map_from_room;
            std::array<double, 3> right{};
            for (int i = 0; i < 3; ++i) right[i] = mr.r[i][0] * hm[0][0] + mr.r[i][1] * hm[1][0] + mr.r[i][2] * hm[2][0];
            const double look = sides.have_front ? sides.look(right) : 0;
            if (!b_held) b_down_ns = 0;
            if (learning) {
                step_learned = true, step_done_ns = 0;
                if (b_down_ns && now2 - b_down_ns > 1000000000LL) step_skipped = b_used = true, log("editor: room step skipped at %.0f %%", sides.progress() * 100);
            }
            std::string t, l1, l2, foot;
            Rgba edge = violet;
            float ring_at = 0;
            bool arc = false;
            if (!room_st.cameras) {
                t = "Close Handpeek", l1 = "It is using the cameras.", l2 = "Zonepeek needs them to see your room.", edge = amber, ring_at = -1;
            } else if (!room_st.pictures) {
                t = "No camera picture", l1 = "Restart SteamVR, then try again.", edge = amber, ring_at = -1;
            } else if (!room_st.usable()) {
                t = "Finding your room", l1 = "Look towards your zones.", l2 = "Turn your head slowly.", ring_at = 0;
            } else if (learning) {
                arc = true;
                const int here = Sides::side(look);
                int next = -1;  // the nearest part still to see
                double far = 1e9, way = 0;
                for (int i = 0; i < Sides::kSides; ++i) {
                    const double d = (i + 0.5) / Sides::kSides * 2 - 1 - look;
                    if (sides.state[i] == Sides::ToSee && std::fabs(d) < far) far = std::fabs(d), way = d, next = i;
                }
                const bool still = now2 - step_moved_ns > 3000000000LL;
                t = "Look around", l1 = "Turn your head slowly", l2 = "until every part is green.";
                if (next < 0) {
                    t = "Not enough to see", l1 = "Turn on a light, or move a little,", l2 = "then look around again.", edge = amber;
                } else if (here >= 0 && sides.state[here] == Sides::ToSee) {
                    if (still && sides.poor) t = "Hard to see here", l1 = "Too dark, or a bare wall.", l2 = "Keep looking a few seconds.", edge = amber;
                } else if (still) {
                    t = way < 0 ? "Turn to the left" : "Turn to the right", edge = amber;
                    l1 = here < 0 ? "The rest of your room is there." : sides.state[here] == Sides::Learned ? "This part is learned already." : "Nothing to recognise in this part.";
                    l2 = "Zonepeek needs to see the rest.";
                }
            } else {
                if (!step_done_ns) {
                    step_done_ns = now2;
                    log("editor: room step done (%s, %.0f %%, %d bare)", step_skipped ? "skipped" : step_learned ? "learned" : "recognised",
                        sides.progress() * 100, sides.count(Sides::Bare));
                }
                t = step_learned ? "Room learned" : "Room recognised";
                l1 = step_only ? "Your zones will stay in place." : step_learned || store.zones.empty() ? "Now draw your zones." : "Your zones are back.";
                edge = green, ring_at = 2, arc = step_learned;
            }
            if (learning) foot = b_down_ns ? "Keep holding B to skip..." : "Hold B to skip";
            if (step_done_ns && (step_skipped || now2 - step_done_ns > 2000000000LL)) {
                step = false, b_down_ns = 0;
                shown_label = shown_legend = shown_banner = shown_card = "-", zones_dirty = true;
                show_editor(true);
                if (step_only) stop_editing(true);
                continue;
            }
            const std::string key = t + l1 + foot + std::to_string(static_cast<int>(ring_at * 100)) +
                                    (arc ? " " + std::to_string(std::lround(p * 100)) + " " + std::to_string(std::lround(std::clamp(look, -1.0, 1.0) * 20)) : "");
            if (have_vk && card_ov != vr::k_ulOverlayHandleInvalid && key != shown_card && now2 - card_ns > 80000000LL) {
                card_ns = now2;
                Bits::card(card_pic, t, l1, l2, foot, edge, ring_at, arc ? &sides : nullptr, static_cast<float>(look));
                vk.upload(card_tex, card_pic.data(), Bits::kCardW, Bits::kCardH, ov, card_ov);
                ov->ShowOverlay(card_ov);
                shown_card = key;
            }
            if (!room_st.usable())
                for (auto h : zone_ov)
                    if (h != vr::k_ulOverlayHandleInvalid) ov->HideOverlay(h);
            usleep(20000);
            continue;
        }

        // what the ball touches (only when no zone is being drawn)
        hover_zone = hover_corner = -1;
        if (tip_ok && draft.empty() && drag_zone < 0) {
            double best = 0.04;
            for (size_t i = 0; i < store.zones.size(); ++i) {
                const Zone& z = store.zones[i];
                if (!z.here) continue;
                if (z.shape == Shape::Rect) {
                    for (int k = 0; k < 4; ++k)
                        if (len(z.corner[k] - tip) < best) best = len(z.corner[k] - tip), hover_zone = static_cast<int>(i), hover_corner = k;
                } else if (std::fabs(len(z.centre - tip) - z.radius) < best) {
                    best = std::fabs(len(z.centre - tip) - z.radius), hover_zone = static_cast<int>(i), hover_corner = 4;
                }
            }
            for (size_t i = 0; i < store.zones.size() && hover_zone < 0; ++i) {  // inside a zone, within 5 cm of it
                const Zone& z = store.zones[i];
                if (!z.here) continue;
                const Outline& o = outlines[i];
                if (std::fabs(dot(tip - o.f.c, o.f.n)) > 0.05) continue;
                bool in = false;
                if (z.shape == Shape::Circle) {
                    in = len(tip - z.centre) < z.radius;
                } else {  // inside the corners, on the zone's plane
                    double X[4], Y[4];
                    for (int k = 0; k < 4; ++k) X[k] = o.f.px(z.corner[k]), Y[k] = o.f.py(z.corner[k]);
                    const double px = o.f.px(tip), py = o.f.py(tip);
                    for (int a = 0, b = 3; a < 4; b = a++)
                        if ((Y[a] > py) != (Y[b] > py) && px < (X[b] - X[a]) * (py - Y[a]) / (Y[b] - Y[a]) + X[a]) in = !in;
                }
                if (in) hover_zone = static_cast<int>(i);
            }
        }

        // A: passthrough / the game
        if (a_down) {
            log("A pressed: passthrough was %s", passthrough ? "on" : "off");
            if (!room_view.set(!room_want, true)) say("Could not switch the view");
            else room_want = !room_want;
        }
        // B: a tap takes back the last corner; held 1 s it cancels the zone being drawn, or deletes the zone the ball
        // is in
        float ring = 0;
        if (b_down_ns && !b_held) {  // let go
            if (!b_used && now2 - b_down_ns < 600000000LL && !draft.empty()) draft.pop_back(), zones_dirty = true;
            if (draft.empty()) draft_hand = -1;
            b_down_ns = 0;
        } else if (b_down_ns && !b_used) {
            const float held = (now2 - b_down_ns) / 1e9f;
            if (!draft.empty()) {
                if (held >= 1.0f) draft.clear(), draft_hand = -1, b_used = true, zones_dirty = true, say("Zone cancelled");
                else if (held > 0.3f) ring = (held - 0.3f) / 0.7f;
            } else if (hover_zone >= 0) {
                if (held >= 1.0f) {
                    log("editor: %s deleted", store.zones[hover_zone].name.c_str());
                    say(store.zones[hover_zone].name + " deleted");
                    store.zones.erase(store.zones.begin() + hover_zone);
                    hover_zone = -1, b_used = true, zones_dirty = true;
                    save_zones();
                } else {
                    ring = held;
                }
            }
        }
        // grip: on a zone, how it opens; elsewhere, rectangle or circle
        if (grip_down) {
            if (draft.empty() && hover_zone >= 0) {
                Zone& z = store.zones[hover_zone];
                z.opens = z.opens == Opens::Always ? Opens::HandInside : Opens::Always;
                save_zones(), zones_dirty = true;
            } else if (draft.empty() && redraw < 0) {
                shape = shape == Shape::Rect ? Shape::Circle : Shape::Rect;
            } else if (!draft.empty()) {
                say("Finish this zone first, or hold B to cancel it");
            }
        }
        // trigger: a corner to move, or the next point
        for (int h = 0; h < 2; ++h) {
            if (!trig_down[h] || !ok[h] || drag_zone >= 0) continue;
            const V3 p = ball[h];
            if (h == active && draft.empty() && hover_zone >= 0 && hover_corner >= 0) {
                drag_zone = hover_zone, drag_corner = hover_corner, drag_hand = h;
                continue;
            }
            if (draft_hand >= 0 && h != draft_hand) continue;  // one controller draws a zone
            if (draft.empty() && full_now) {
                say("4 zones: the most there can be. Hold B in one to delete it.");
                continue;
            }
            draft_hand = h;
            if (shape == Shape::Rect) {
                draft.push_back(p);
                if (draft.size() == 4) {
                    Zone z;
                    z.shape = Shape::Rect;
                    for (int k = 0; k < 4; ++k) z.corner[k] = draft[k], z.centre = z.centre + draft[k] * 0.25;
                    add_zone(z), draft.clear(), draft_hand = -1;
                }
            } else if (draft.size() < 2) {  // a circle: 3 points on its edge
                if (!draft.empty() && len(p - draft.back()) < 0.01) {
                    say("Too close to the last point: touch another spot on the edge");
                    continue;
                }
                draft.push_back(p);
            } else {
                Zone z;
                z.shape = Shape::Circle;
                if (!circle_from_3(draft[0], draft[1], p, head, z.centre, z.radius, z.facing) || z.radius < 0.02) {
                    say("These 3 points are in a line: touch a point further round the edge");
                    continue;
                }
                add_zone(z), draft.clear(), draft_hand = -1;
            }
            zones_dirty = true;
        }
        static int64_t drag_drawn = 0;
        if (drag_zone >= 0) {
            Zone& z = store.zones[drag_zone];
            if (trig_held[drag_hand] && ok[drag_hand]) {
                if (drag_corner < 4) z.corner[drag_corner] = ball[drag_hand];
                else z.radius = std::max(0.02, len(ball[drag_hand] - z.centre));
            } else {
                if (z.shape == Shape::Rect) {
                    z.centre = {};
                    for (const V3& c : z.corner) z.centre = z.centre + c * 0.25;
                }
                drag_zone = drag_corner = drag_hand = -1;
                save_zones(), zones_dirty = true;
            }
        }

        // the balls: one on each controller, facing you
        for (int h = 0; h < 2; ++h) {
            if (ball_ov[h] == vr::k_ulOverlayHandleInvalid) continue;
            if (!ok[h]) {
                ov->HideOverlay(ball_ov[h]);
                continue;
            }
            Frame f = frame_for({ball[h]}, head);
            f.c = ball[h];
            const vr::HmdMatrix34_t m = matrix_of(f);
            ov->SetOverlayTransformAbsolute(ball_ov[h], vr::TrackingUniverseRawAndUncalibrated, &m);
            const float r = h == active ? ring : 0;
            if (std::fabs(r - shown_ring) > 0.02f || ball_tex[h].w == 0 || (h != active && ball_tex[h].used && r == 0 && false)) {
                Bits::ball(ball_pic, r);
                vk.upload(ball_tex[h], ball_pic.data(), Bits::kBall, Bits::kBall, ov, ball_ov[h]);
                if (h == active) shown_ring = r;
            }
            ov->ShowOverlay(ball_ov[h]);
        }

        // the label next to the active ball, and the legend under it
        std::string lab;
        bool lab_red = false;
        std::vector<std::pair<std::string, std::string>> rows;
        const char* view = passthrough ? "see the game" : "see your room";
        if (ring > 0 && draft.empty() && hover_zone >= 0) {
            lab = "Delete " + store.zones[hover_zone].name + "? keep holding B", lab_red = true;
            rows = {{"B hold 1 s", "delete this zone"}, {"Let go", "keep it"}};
        } else if (drag_zone >= 0) {
            lab = store.zones[drag_zone].name + (drag_corner < 4 ? " · moving a corner" : " · resizing");
            rows = {{"Let go", "leave it here"}};
        } else if (!draft.empty()) {
            if (shape == Shape::Rect) {
                lab = "Rectangle · corner " + std::to_string(draft.size() + 1) + " of 4";
                rows = {{"Trigger", draft.size() == 3 ? "last corner: closes it" : "place the corner here"},
                        {"B", "take back the last corner"}, {"B hold", "cancel this zone"}, {"A", view}};
            } else {
                V3 c, fc;
                double r = 0;
                char b[64];
                if (draft.size() == 2 && circle_from_3(draft[0], draft[1], tip, head, c, r, fc))
                    std::snprintf(b, sizeof b, "Circle · point 3 of 3 · %.0f cm", 200 * r);
                else
                    std::snprintf(b, sizeof b, "Circle · point %zu of 3", draft.size() + 1);
                lab = b;
                rows = {{"Trigger", draft.size() == 2 ? "last point: closes it" : "place the point here"},
                        {"B", "take back the last point"}, {"B hold", "cancel this zone"}, {"A", view}};
            }
        } else if (hover_zone >= 0) {
            const Zone& z = store.zones[hover_zone];
            lab = z.name + (hover_corner >= 0 ? (hover_corner < 4 ? " · corner" : " · edge") : "") +
                  (z.opens == Opens::Always ? " · Always open" : " · Hand inside");
            if (hover_corner >= 0) rows.push_back({"Trigger hold", hover_corner < 4 ? "move this corner" : "resize it"});
            rows.push_back({"B hold", "delete " + z.name});
            rows.push_back({"Grip", z.opens == Opens::Always ? "open only with a hand in it" : "always open"});
            rows.push_back({"A", view});
        } else {
            lab = std::string(shape == Shape::Rect ? "Rectangle" : "Circle") + (redraw >= 0 ? " · " + store.zones[redraw].name : "") +
                  (shape == Shape::Rect ? " · corner 1 of 4" : " · point 1 of 3");
            rows = {{"Trigger", shape == Shape::Rect ? "place the first corner" : "a point on the edge"}};
            if (redraw < 0) rows.push_back({"Grip", shape == Shape::Rect ? "draw a circle instead" : "draw a rectangle instead"});
            rows.push_back({"A", view});
            if (full_now) lab = "4 zones: the most there can be";
        }
        std::string legend_key;
        for (auto& r : rows) legend_key += r.first + "|" + r.second + "|";
        if (have_vk && label_ov != vr::k_ulOverlayHandleInvalid && tip_ok) {
            if (lab + (lab_red ? "!" : "") != shown_label) {
                Bits::label(label_pic, lab, lab_red);
                vk.upload(label_tex, label_pic.data(), Bits::kLabelW, Bits::kLabelH, ov, label_ov);
                shown_label = lab + (lab_red ? "!" : "");
            }
            if (legend_key != shown_legend) {
                Bits::legend(legend_pic, rows);
                vk.upload(legend_tex, legend_pic.data(), Bits::kLegendW, Bits::kLegendH, ov, legend_ov);
                shown_legend = legend_key;
            }
            // beside the ball, on the outer side, facing you
            Frame f = frame_for({tip}, head);
            const double side = active == 1 ? 1 : -1;
            Frame lf = f, gf = f;
            // above the controller and to its outer side, so the controller never hides them (SteamVR draws the
            // controller over overlays): the label just above the ball, the legend above the label
            lf.c = tip + f.x * (side * 0.11) + f.y * 0.06;
            gf.c = tip + f.x * (side * 0.105) + f.y * 0.108;
            const vr::HmdMatrix34_t lm = matrix_of(lf), gm = matrix_of(gf);
            ov->SetOverlayTransformAbsolute(label_ov, vr::TrackingUniverseRawAndUncalibrated, &lm);
            ov->SetOverlayTransformAbsolute(legend_ov, vr::TrackingUniverseRawAndUncalibrated, &gm);
            ov->ShowOverlay(label_ov), ov->ShowOverlay(legend_ov);
        }

        // the banner: what to do now
        {
            std::string t, s;
            if (note_until > now2) {
                t = note, s = "";
            } else if (drag_zone >= 0) {
                t = "Move the ball: the corner follows it", s = "Let go of the trigger to leave it there.";
            } else if (!draft.empty() && shape == Shape::Rect) {
                t = "Touch the next corner with the violet ball, pull the trigger";
                s = "A corner in the wrong place? Press B to take it back.";
            } else if (!draft.empty()) {
                t = draft.size() == 1 ? "Touch a 2nd point on the edge of the round thing" : "Touch a 3rd point on the edge";
                s = "The circle follows the ball, at any angle. A point in the wrong place? Press B.";
            } else if (redraw >= 0) {
                t = "Draw " + store.zones[redraw].name + " again with the violet ball";
                s = "Finished? Open the menu (Steam button) and press Done.";
            } else {
                t = shape == Shape::Rect ? "Touch a corner with the violet ball, pull the trigger" : "Touch a point on the edge of the round thing, pull the trigger";
                s = "To fix a zone, put the ball on it. Finished? Steam button, then Done.";
            }
            const std::string key = t + s;
            if (have_vk && banner_ov != vr::k_ulOverlayHandleInvalid && key != shown_banner) {
                Bits::banner(banner_pic, t, s);
                vk.upload(banner_tex, banner_pic.data(), Bits::kBannerW, Bits::kBannerH, ov, banner_ov);
                ov->ShowOverlay(banner_ov);
                shown_banner = key;
            }
        }

        // the outlines: the zones (the one the ball touches with its corner larger), and the one being drawn
        static int64_t draft_drawn = 0;
        const bool moving = (!draft.empty() && tip_ok) || drag_zone >= 0;
        const bool due = moving && now2 - draft_drawn > 50000000LL;  // 20 times a second while something moves
        static int shown_hover = -2, shown_hover_corner = -2;
        if (hover_zone != shown_hover || hover_corner != shown_hover_corner) {
            shown_hover = hover_zone, shown_hover_corner = hover_corner, zones_dirty = true;
        }
        if (have_vk && (zones_dirty || due)) {
            if (due) draft_drawn = now2;
            for (size_t i = 0; i < zone_ov.size(); ++i) {
                if (zone_ov[i] == vr::k_ulOverlayHandleInvalid) continue;
                std::vector<V3> pts;
                double radius = 0;
                std::string label;
                bool closed = true, dashed = false;
                V3 toward = head;
                int sel_corner = -1;
                if (i < store.zones.size()) {
                    if (!zones_dirty && static_cast<int>(i) != drag_zone) continue;
                    if (static_cast<int>(i) == redraw || !store.zones[i].here) {  // drawn again, or another room map
                        ov->HideOverlay(zone_ov[i]);
                        continue;
                    }
                    const Zone& z = store.zones[i];
                    if (z.shape == Shape::Rect) pts.assign(z.corner, z.corner + 4);
                    else pts = {z.centre}, radius = z.radius, toward = z.centre + z.facing;
                    label = zone_label(z);
                    if (static_cast<int>(i) == drag_zone) sel_corner = drag_corner;
                    else if (static_cast<int>(i) == hover_zone) sel_corner = hover_corner >= 0 ? hover_corner : 9;
                } else if (i == zone_ov.size() - 1 && !draft.empty() && tip_ok) {  // the zone being drawn
                    if (shape == Shape::Rect) pts = draft, pts.push_back(tip), closed = pts.size() == 4, dashed = true;
                    else {
                        V3 c, fc;
                        double r = 0;
                        if (draft.size() == 2 && circle_from_3(draft[0], draft[1], tip, head, c, r, fc) && r >= 0.02)
                            pts = {c}, radius = r, toward = c + fc, dashed = true;
                        else
                            pts = draft, pts.push_back(tip), closed = false, dashed = true;
                    }
                } else {
                    ov->HideOverlay(zone_ov[i]);
                    continue;
                }
                put_outline(i, pts, radius, closed, dashed, label, toward, sel_corner, i >= store.zones.size() || moving);
            }
            zones_dirty = false;
        }
        usleep(11000);
    }

    if (editing) stop_editing(true);

    cutter.stop();
    hand_inside.stop();
    room.stop();
    full.write(false);
    if (panel_ov != vr::k_ulOverlayHandleInvalid) {
        ov->ClearOverlayTexture(panel_ov), ov->ClearOverlayTexture(thumb_ov);
        usleep(150000);
        ov->DestroyOverlay(panel_ov);
    }
    vrboot.stop();
    alpha_blending_off();
    vr::VR_Shutdown();
    if (have_vk) vk.destroy();
    log("stopped");
    return 0;
}
