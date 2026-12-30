// "Fill the GamePad screen" (Settings > Picture > GamePad screen): on a second screen taller than 16:9 (the AYN
// Thor's 31:27) the GamePad's own picture is drawn at the screen's shape instead of 16:9 between bars. Nothing is
// stretched: as the TV picture at 4:3 (aspect.cpp), the 854x480 targets get taller, layouts keep their proportions,
// centred, and only the parts with a rule (below) move or grow into the new space.
//
//   - the size: the presenter asks for the second screen's shape (request), aspect::on_swap latches it for the game's
//     next frame and OP_SWAP hands it to the render thread one swap later, with the frame that was built for it;
//   - layouts: rules by pane name (kRules, then gamepad-fill.txt in the settings folder, read again when it changes);
//   - touch: the game tests a finger against the panes where they are drawn, in layout units from the centre, so only
//     its scale changes (pointer_y). The port's own touch rules keep the 16:9 picture's 0..1 (native_y / full_y);
//   - gamepad-panes.txt in the same folder lists every GamePad layout with its places, to write rules from.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace gamepad_fill {
inline constexpr const char* kSettingKey = "gamepad-fill-screen";
inline constexpr float kBase = 16.0f / 9.0f;
inline constexpr float kMaxTall = 1.8f;  // (a little past 1:1)

inline std::atomic<bool> enabled{false};
inline std::atomic<float> screen_aspect{0};  // the second screen's width / height; 0: none shows the GamePad picture
inline std::atomic<float> shown{1};          // how much taller the GamePad picture on the screen is (its touches)
inline float render_ky = 1;                  // render thread: the current frame's targets

// how many times taller than 16:9 a picture of this shape is; 1: 16:9, wider, or no such screen
inline float tall(float aspect) {
    if (!(aspect > 0.1f && aspect < 10.0f)) return 1;
    const float ky = std::min(kBase / aspect, kMaxTall);
    return ky < 1.01f ? 1.0f : ky;
}
inline float requested() {
    static const float test = [] { const char* e = getenv("WWHD_GAMEPAD_FILL_ASPECT"); return e && *e ? strtof(e, nullptr) : 0.0f; }();
    if (test > 0) return tall(test);
    return enabled.load(std::memory_order_relaxed) ? tall(screen_aspect.load(std::memory_order_relaxed)) : 1.0f;
}

// the GamePad's own targets: 854x480 and its halves (surfaces.cpp screen_shaped leaves them to this)
inline bool gamepad_target(uint32_t width, uint32_t height) {
    for (uint32_t w = 854, h = 480; w >= 32; w >>= 1, h >>= 1)
        if ((width == w || width == w + 1) && height == h) return true;
    return false;
}

// ---- touch. full: 0..1 down the picture on the screen; native: 0..1 down its 16:9 middle (outside: above, below)
inline float native_y(float full, float ky) { return 0.5f + (full - 0.5f) * ky; }
inline float full_y(float native, float ky) { return std::clamp(0.5f + (native - 0.5f) / (ky > 0 ? ky : 1), 0.0f, 1.0f); }
inline float pointer_y(float y, float ky) { return y * ky; }  // layout units from the centre

// ---- layout rules
struct Rule {
    std::string name, in;      // the pane; only below a pane of this name (empty: anywhere)
    bool edge = false;         // moves with the edge it sits near (more than 200 units from the centre)
    float up = 0;              // moved by this part of the extra half height (1: with the top edge, -1: the bottom)
    float dx = 0, dy = 0;      // and by layout units (+y up)
    float scale = 1;           // its size, both ways alike
    bool tall = false;         // as much taller as the picture, about its middle (tints and gradients, not pictures)
};
inline const std::vector<Rule>& built_in() {
    // the three tabs (MenuBtns_00) stay on the edge they are drawn at
    static const std::vector<Rule> rules{
        {"N_MenuBtn_00", "", true}, {"N_MenuBtn_01", "", true}, {"N_MenuBtn_02", "", true},
    };
    return rules;
}
// one rule a line: NAME [in PARENT] [edge] [tall] [up=1] [dx=0] [dy=0] [scale=1]; # starts a comment. A line with an
// unknown word or number is left out and named in errors.
inline std::vector<Rule> parse(std::istream& in, std::vector<std::string>* errors = nullptr) {
    std::vector<Rule> out;
    std::string line;
    for (int n = 1; std::getline(in, line); n++) {
        std::istringstream words(line.substr(0, line.find('#')));
        Rule r;
        if (!(words >> r.name)) continue;
        bool good = r.name.size() <= 24;
        for (std::string w; good && words >> w;) {
            if (w == "edge") { r.edge = true; continue; }
            if (w == "tall") { r.tall = true; continue; }
            if (w == "in") { good = bool(words >> r.in); continue; }
            const size_t eq = w.find('=');
            float* to = nullptr;
            if (eq != std::string::npos) {
                const std::string key = w.substr(0, eq);
                to = key == "up" ? &r.up : key == "dx" ? &r.dx : key == "dy" ? &r.dy : key == "scale" ? &r.scale : nullptr;
            }
            char* end = nullptr;
            const float v = to ? strtof(w.c_str() + eq + 1, &end) : 0;
            good = to && end && end != w.c_str() + eq + 1 && !*end && std::isfinite(v) && std::fabs(v) <= 2000;
            if (good) *to = v;
        }
        if (good && r.scale >= 0.1f && r.scale <= 5) out.push_back(std::move(r));
        else if (errors) errors->push_back("line " + std::to_string(n) + ": " + line);
    }
    return out;
}
struct Move { float dx = 0, dy = 0, scale = 1; };
// root_y: where the pane is, in layout units from the centre
inline Move move(const Rule& r, float root_y, float ky) {
    const float extra = 360 * (ky - 1);
    float up = r.up;
    if (r.edge) up += root_y >= 200 ? 1.0f : root_y <= -200 ? -1.0f : 0.0f;
    return {r.dx, r.dy + up * extra, r.scale};
}
// a full-screen background covers the taller picture at its own proportions (its sides go past the edges)
inline float background_scale(float ky, float height) { return height > 0 ? std::max(1.0f, ky * 720 / height) : 1.0f; }

// ---- curtains: the small layouts the game lays over the whole GamePad (NoOperateDRC_00 darkens it whenever it
// cannot be used: cutscenes, talking, doors). Their panes have no known names, so they are known by their shape: a
// layout of few panes, and in it a tint, or a half or quarter of one, that reaches the 16:9 picture's top or bottom.
// They get as much taller as the picture. Captured pictures (PF_) and text (T_) never do.
inline constexpr int kCurtainPanes = 24;
inline bool curtain(std::string_view name, float y, float width, float height) {
    if (name.starts_with("PF_") || name.starts_with("T_")) return false;
    return width >= 600 && height >= 300 && std::fabs(y) + height / 2 >= 355;
}

// ---- the rules file
inline std::string& folder() { static std::string f; return f; }  // set once at the start (load_options)
using Rules = std::shared_ptr<const std::vector<Rule>>;
inline std::atomic<uint32_t> epoch{1};  // counts rule changes: every layout calculates again
inline std::mutex& rules_mutex() { static std::mutex m; return m; }
inline Rules& stored() { static Rules r; return r; }
inline void store(Rules r) {
    { std::lock_guard<std::mutex> lk(rules_mutex()); stored() = std::move(r); }
    epoch++;
}
// the file's rules (null: none), kept per thread until they change: asked for every pane
inline const std::vector<Rule>* from_file() {
    thread_local uint32_t seen = 0;
    thread_local Rules mine;
    if (const uint32_t now = epoch.load(std::memory_order_acquire); now != seen) {
        std::lock_guard<std::mutex> lk(rules_mutex());
        mine = stored(), seen = now;
    }
    return mine.get();
}
// game thread, now and then: true when the file changed
inline bool reload(std::vector<std::string>* errors = nullptr) {
    static std::filesystem::file_time_type last{};
    static bool had = false;
    if (folder().empty()) return false;
    std::error_code ec;
    const auto path = std::filesystem::path(folder()) / "gamepad-fill.txt";
    const auto time = std::filesystem::last_write_time(path, ec);
    if (ec) {
        if (!had) return false;
        had = false;
        store({});
        return true;
    }
    if (had && time == last) return false;
    had = true, last = time;
    std::ifstream in(path);
    store(std::make_shared<const std::vector<Rule>>(parse(in, errors)));
    return true;
}
}  // namespace gamepad_fill
