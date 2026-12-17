#pragma once

#include "core/types.h"
#include "core/safety/safety_guard.h"
#include "core/metrics/metrics_store.h"
#include "core/updater/update_checker.h"
#include "imgui.h"
#include <string>

namespace md::ui {

struct ModalsState {
    bool open_unlock_req     = false;
    bool open_smart_req      = false;
    bool open_settings_req   = false;

    // Unlock modal state
    std::string generated_code;
    char user_code_buf[32]   = {};
    bool wipe_partitions     = true;
    std::string unlock_feedback;
    bool unlock_feedback_err = false;

    // S.M.A.R.T. table filter
    bool smart_only_alerts   = false;

    // Thresholds & Options draft state (opened from inside Settings modal)
    LatencyThresholds draft_thresholds;
    bool              draft_detect_trim_zeros = true;
    bool              draft_trim_after_bench  = true;
    double            draft_slc_test_limit_gb = 64.0;
    std::string       draft_safe_temp_volume;
    uint32_t          draft_safe_temp_size_mb = 512;
    bool              thresholds_default_used = false;

    // Startup automatic update prompt state (shown at most once per session)
    bool              startup_update_prompt_done = false;
};

struct ModalActions {
    bool unlocked_and_wiped = false;
    bool unlocked_only      = false;
    bool thresholds_saved   = false;
};

ModalActions render_modals(ModalsState& st,
                           const DiskInfo* disk,
                           const TelemetrySnapshot& telemetry,
                           const MetricsSnapshot& metrics,
                           SafetyGuard& safety,
                           LatencyThresholds& thresholds,
                           TestConfig& config,
                           UpdateChecker& updater,
                           const char* renderer_name,
                           bool test_running,
                           ImFont* big_font);

} // namespace md::ui
