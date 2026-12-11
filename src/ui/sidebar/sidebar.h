#pragma once

#include "core/types.h"

namespace md::ui {

struct SidebarActions {
    bool open_smart_modal = false;
    bool refresh_telemetry = false;
};

SidebarActions render_sidebar(const DiskInfo* disk,
                              const TelemetrySnapshot& telemetry,
                              float width,
                              bool& pause_telemetry_during_scan,
                              bool is_scanning_active);

} // namespace md::ui
