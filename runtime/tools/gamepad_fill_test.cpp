// The filled GamePad screen (gamepad_fill.h): sizes, touches and rules, then the layout hooks of aspect.cpp on
// synthetic panes: a background covers, a tab stays on its edge, content stays, the TV's layouts are untouched.
#include "gamepad_fill.h"
#include "aspect.h"
#include "runtime.h"
#include "gx2/gx2_cmd.h"
#include "mods/hud_layout_parts.h"
#include <cassert>
#include <sys/mman.h>

void log_msg(const char*, ...) {}
namespace framegen { bool requested() { return false; } }
namespace hud_layout { bool marked() { return false; } }
static std::vector<uint32_t> contents;
static unsigned roots = 0;
static uint32_t target_regs[0xB000];
namespace gx2 {
void emit(Op op, const uint32_t* w, uint32_t n) {
    if (op == OP_LAYOUT_CONTENT && n > 1 && w[1]) contents.push_back(w[0]);
    if (op == OP_LAYOUT_ROOT) roots++;
}
bool recording_display_list() { return false; }
uint32_t* regs() { return target_regs; }
}
namespace mods::cemu { float aspect_ratio() { return 0; } }
namespace mods {
void play_context_pane(uint32_t) {}
bool play_context_logs_panes() { return false; }
float hud_fade_alpha_of(uint32_t) { return 1; }
int hud_pane_hide(uint32_t) { return 0; }
hudparts::Place hud_part_place(int) { return {}; }
bool hud_parts_used() { return false; }
int hud_part_of(uint32_t) { return -1; }
bool one_screen_off_tv() { return false; }
}
namespace mods::coop { void particle(Cpu*) {} namespace sync { bool hud_hidden() { return false; } } }
namespace button_glyphs { void calculate_pane(Cpu* c, PpcFunc fn) { fn(c); } void draw_pane(Cpu* c, PpcFunc fn) { fn(c); } }
namespace guestmods::maphud { bool hide_pane(uint32_t) { return false; } }

static constexpr uint32_t base = 0x20000000, pad = base + 0x1000, tv = base + 0x2000, pointer = base + 0x3000, projection = base + 0x3800;
static uint32_t pane(uint32_t root, int i) { return root + 0x100 * (i + 1); }
extern "C" {
void hook_028766CC(Cpu*); void hook_02877100(Cpu*); void hook_02618EDC(Cpu*); void hook_0282D9C0(Cpu*); void site_0287714C(Cpu*); void site_02877150(Cpu*);
void f_02874038_orig(Cpu*) {} void f_028F8250_orig(Cpu*) {} void f_025A847C_orig(Cpu*) {} void f_02704D2C_orig(Cpu*) {}
void f_02618EDC_orig(Cpu*) {}
static float effect_y;
void f_0282D9C0_orig(Cpu* c) { effect_y = ldf32(c->r[5] + 20); }
void f_02877100_orig(Cpu*) {}
void f_028766CC_orig(Cpu* c) {  // global = parent's global * own scale and translation; only dirty panes
    const uint32_t p = c->r[3], parent = ld32(p + 0x0C);
    const bool dirty = c->r[5] || (ld8(p + 0x44) & 0x10);
    if (dirty) {
        const float ps = parent ? (float)ldf32(parent + 0x5C) : 1, px = parent ? (float)ldf32(parent + 0x54) : 0, py = parent ? (float)ldf32(parent + 0x64) : 0;
        stf32(p + 0x48, ps * (float)ldf32(p + 0x34)); stf32(p + 0x5C, ps * (float)ldf32(p + 0x38));
        stf32(p + 0x54, px + ps * (float)ldf32(p + 0x1C)); stf32(p + 0x64, py + ps * (float)ldf32(p + 0x20));
        st8(p + 0x44, ld8(p + 0x44) & ~0x10);
    }
    for (uint32_t ch = ld32(p + 0x14); ch != p + 0x14; ch = ld32(ch)) { c->r[3] = ch; c->r[5] = dirty; hook_028766CC(c); }
    c->r[3] = p;
}
}
static void make(uint32_t p, const char* name, uint32_t parent, float x, float y, float w, float h) {
    strcpy((char*)mem::ptr(p + 0x80), name);
    st32(p + 0x0C, parent); st32(p + 0x14, p + 0x14); st32(p, 0);
    stf32(p + 0x1C, x); stf32(p + 0x20, y); stf32(p + 0x34, 1); stf32(p + 0x38, 1); stf32(p + 0x3C, w); stf32(p + 0x40, h);
    st8(p + 0x44, 0x11); st8(p + 0x45, 255);
    if (parent) {  // first in the list
        const uint32_t first = ld32(parent + 0x14);
        st32(p, first); st32(parent + 0x14, p);
    }
}
static void calc(uint32_t root) { Cpu c{}; c.r[3] = root; hook_028766CC(&c); }
static float gy(uint32_t p) { return ldf32(p + 0x64); }
static float gs(uint32_t p) { return ldf32(p + 0x5C); }
static bool about(float a, float b) { return std::abs(a - b) < 0.01f; }
static uint32_t content_of(uint32_t p) { Cpu c{}; c.r[3] = p; contents.clear(); site_0287714C(&c); site_02877150(&c); assert(contents.size() == 1); return contents[0]; }

int main() {
    using namespace gamepad_fill;
    // the Thor's bottom screen
    const float ky = tall(1240.f / 1080);
    assert(about(854 * 1080 / 1240.f, 480 * ky * (854.f / 480) / kBase));
    assert(tall(16.f / 9) == 1 && tall(2.2f) == 1 && tall(0) == 1 && tall(1.7778f) == 1);
    assert(gamepad_target(854, 480) && gamepad_target(427, 240) && gamepad_target(214, 120) && !gamepad_target(1280, 720) && !gamepad_target(1920, 1080));
    // touch: the screen's top edge, its middle, and the way through the port's 16:9 rules and back
    for (float t : {0.f, .1f, .5f, .9f, 1.f}) assert(about(full_y(native_y(t, ky), ky), t));
    assert(about(pointer_y(360, ky), 360 * ky));
    // rules
    std::istringstream text("# test\nL_Map_00 scale=1.2 dy=-10\nN_All_00 in RootPane up=1\n bad words here\nP_X scale=99\nT_A edge # tail\n");
    std::vector<std::string> errors;
    auto rules = parse(text, &errors);
    assert(rules.size() == 3 && errors.size() == 2 && rules[0].scale == 1.2f && rules[1].in == "RootPane" && rules[2].edge);

    const int flags = MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED;
    assert(mmap(mem::ptr(base), 0x10000, PROT_READ | PROT_WRITE, flags, -1, 0) == mem::ptr(base));
    for (uint32_t root : {pad, tv}) {
        make(root, "RootPane", 0, 0, 0, 1280, 720);
        make(pane(root, 0), "P_BgPattern_00", root, 0, 0, 1280, 720);
        make(pane(root, 1), "N_MenuBtn_00", root, -300, -320, 200, 60);
        make(pane(root, 2), "L_BtnItemIcon_00", root, 100, 250, 90, 90);
        make(pane(root, 3), "T_Btn_00", pane(root, 1), 0, 5, 90, 20);
    }
    const auto on = [](uint32_t w, uint32_t h) { target_regs[0xA030] = w; target_regs[0xA038] = h; };
    const auto draw = [&](uint32_t root, bool to_tv) {
        Cpu c{}; c.r[3] = root; roots = 0; hook_02877100(&c);
        to_tv ? on(1280, 720) : on(854, 480);
        aspect::layout_root_target(root, false);  // (as gx2_core at 16:9: no TV factors)
    };
    const auto authored = [&] {
        for (uint32_t r : {pad, tv}) { calc(r); assert(gy(pane(r, 1)) == -320 && gy(pane(r, 2)) == 250 && gs(pane(r, 0)) == 1); }
    };
    // off: nothing is emitted for layouts, nothing moves
    aspect::on_swap(); draw(pad, false); assert(roots == 0); authored();
    screen_aspect = 1240.f / 1080;
    aspect::on_swap(); authored();
    // on: the targets follow one swap later
    enabled = true;
    aspect::on_swap(); assert(aspect::pad_swap() == 1);
    draw(pad, false); draw(tv, true); assert(roots == 1);
    aspect::on_swap(); assert(aspect::pad_swap() == ky);
    draw(pad, false); draw(tv, true);
    calc(pad); calc(tv);
    const float extra = 360 * (ky - 1);
    assert(about(gy(pane(pad, 1)), -320 - extra) && about(gy(pane(pad, 3)), -315 - extra));  // the tab and its text
    assert(gy(pane(pad, 2)) == 250 && gs(pane(pad, 2)) == 1);                                // content
    assert(about(gs(pane(pad, 0)), ky));                                                       // the background covers
    assert(gy(pane(tv, 1)) == -320 && gs(pane(tv, 0)) == 1);                                 // the TV is as it was
    assert(ldf32(pane(pad, 1) + 0x20) == -320 && ldf32(pane(pad, 0) + 0x38) == 1);           // the game's own values
    assert(content_of(pane(pad, 2)) == 1 && content_of(pane(pad, 3)) == 0 && content_of(pane(pad, 0)) == 0);
    // the layer that darkens the GamePad: a full tint, quarters of one, a sign in the middle and a captured picture
    {
        const uint32_t dim = base + 0x4000;
        make(dim, "RootPane", 0, 0, 0, 1280, 720);
        make(pane(dim, 0), "N_All_00", dim, 0, 0, 0, 0);
        make(pane(dim, 1), "W_Any_00", pane(dim, 0), 0, 0, 1280, 720);
        make(pane(dim, 2), "P_Any_00", pane(dim, 0), -320, 180, 640, 360);
        make(pane(dim, 3), "P_Any_01", pane(dim, 0), 0, 0, 200, 200);
        make(pane(dim, 4), "PF_Pictograph_00", pane(dim, 0), 0, 0, 1280, 720);
        draw(dim, false); calc(dim);
        assert(about(gs(pane(dim, 1)), ky) && gy(pane(dim, 1)) == 0 && content_of(pane(dim, 1)) == 0);
        assert(about(gs(pane(dim, 2)), ky) && about(gy(pane(dim, 2)), 180 * ky) && content_of(pane(dim, 2)) == 0);
        assert(gs(pane(dim, 3)) == 1 && content_of(pane(dim, 3)) == 1);
        assert(gs(pane(dim, 4)) == 1 && content_of(pane(dim, 4)) == 1);
        assert(ldf32(pane(dim, 2) + 0x20) == 180 && ldf32(pane(dim, 2) + 0x38) == 1 && ldf32(pane(dim, 1) + 0x34) == 1);
        // the same pane in a large layout is a menu's own part: as it was
        for (int i = 5; i < 32; i++) make(dim + 0x2000 + 0x100 * i, "P_Icon_00", pane(dim, 0), 0, 0, 50, 50);
        assert(content_of(pane(dim, 1)) == 1);
        st8(dim + 0x44, 0x11); st8(pane(dim, 1) + 0x44, 0x11); calc(dim);
        assert(gs(pane(dim, 1)) == 1);
    }
    // a picture the game took of the whole (taller) screen lies exactly over it: wider would double the menu
    {
        const uint32_t pause = base + 0x8000, shot = pane(pause, 0);
        make(pause, "RootPane", 0, 0, 0, 1280, 720);
        make(shot, "PF_PauseDRC_00", pause, 0, 0, 1280, 720);
        draw(pause, false); calc(pause);
        assert(ldf32(shot + 0x48) == 1 && about(gs(shot), ky) && content_of(shot) == 0);
        assert(about(ldf32(pane(pad, 0) + 0x48), ky));  // a drawn background keeps its proportions
    }
    // the player's own rules win, and a layout that was calculated follows them
    store(std::make_shared<const std::vector<Rule>>(std::vector<Rule>{{"L_BtnItemIcon_00", "", false, 0.5f, 0, 0, 1.25f}, {"N_MenuBtn_00", "", false}}));
    calc(pad);
    assert(about(gy(pane(pad, 2)), 250 + extra / 2) && gs(pane(pad, 2)) == 1.25f && gy(pane(pad, 1)) == -320);
    store({}); calc(pad);
    assert(gy(pane(pad, 2)) == 250 && gs(pane(pad, 2)) == 1 && about(gy(pane(pad, 1)), -320 - extra));
    // a finger on the bottom edge of the screen: on the moved tab
    st32(pointer + 0xC, 1); stf32(pointer + 0x1A0, -330 / ky - 20); shown = ky;
    { Cpu c{}; c.r[3] = pointer; hook_02618EDC(&c); }
    assert(about(ldf32(pointer + 0x1A0), -330 - 20 * ky) && int32_t(ld32(pointer + 0x198)) == int32_t(-330 - 20 * ky));
    st32(pointer + 0xC, 0); stf32(pointer + 0x1A0, 7); { Cpu c{}; c.r[3] = pointer; hook_02618EDC(&c); } assert(ldf32(pointer + 0x1A0) == 7);
    // effects: the GamePad's stay round, the world's are untouched
    stf32(projection + 20, 1);
    for (int group : {11, 0}) {
        st8(base + 0x262, group);
        Cpu c{}; c.r[3] = base + 0x9C; c.r[5] = projection; hook_0282D9C0(&c);
        assert(about(effect_y, group == 11 ? 1 / ky : 1) && ldf32(projection + 20) == 1);
    }
    // off again
    enabled = false; shown = 1;
    aspect::on_swap(); assert(aspect::pad_swap() == ky);
    aspect::on_swap(); assert(aspect::pad_swap() == 1);
    authored();
    puts("gamepad fill: ok");
}
