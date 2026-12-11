#pragma once

#include "core/types.h"
#include "imgui.h"
#include <vector>

namespace md::ui {

struct TopBarActions {
    bool refresh_disks   = false;
    int  select_disk_idx = -1; // >= 0 if user switched disks
    bool start_test      = false;
    bool pause_test      = false;
    bool resume_test     = false;
    bool stop_test       = false;
    bool open_unlock_modal     = false;
    bool relock_safe_mode      = false;
    bool open_settings_modal   = false;
    bool toggle_theme          = false; // Light <-> Dark Mode
};

TopBarActions render_top_bar(const std::vector<DiskInfo>& disks,
                             int selected_disk_idx,
                             TestConfig& config,
                             bool is_running,
                             bool is_paused,
                             bool is_bench_unlocked,
                             ImFont* brand_font = nullptr);

} // namespace md::ui
