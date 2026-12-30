#pragma once
#include "gamepad_fill.h"
#include "overlay/hostui.h"
#include "platform/host.h"

namespace gamepad_fill {
inline void load_options() {
    std::string saved;
    enabled.store(hostui::get(kSettingKey, saved) && saved == "1", std::memory_order_relaxed);
    folder() = host::config_dir();
}
inline void set_option(bool on) {
    enabled.store(on, std::memory_order_relaxed);
    hostui::set(kSettingKey, on ? "1" : "0");
}
}  // namespace gamepad_fill
