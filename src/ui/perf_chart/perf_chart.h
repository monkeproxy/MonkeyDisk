#pragma once

#include "core/types.h"
#include "core/metrics/metrics_store.h"
#include "imgui.h"

namespace md::ui {

struct RetestRequest {
    bool triggered     = false;
    uint64_t start_lba = 0;
    uint64_t end_lba   = 0;
};

struct RangeSelection {
    bool active          = false;
    double start_pct     = 0.0;   // 0..100% of full disk
    double end_pct       = 0.0;   // 0..100% of full disk
    bool dragging_any    = false; // True while dragging in Minimap, General Plot, or Timing Map
    bool keep_this_frame = false; // Set true when mouse is over any selection area or "Testar seleção"
};

struct PerfChartState {
    ChartViewMode view_mode = ChartViewMode::Live;
    int timebase_idx        = 0;       // 5 steps (10 horizontal divs): 1.5s, 2s, 3s, 4.5s, 6s per div (15s..60s total)

    // Optional oscilloscope overlay layers in Live mode
    bool show_latency       = true;  // Purple peak latency line (ms)
    bool show_os_noise      = true;  // Subtle amber bottom ribbon
    float y2_cap_ms         = 100.0f;  // Fixed 100ms default; 0 = Auto zoom

    bool dragging_general   = false;

    // Calm ~3 Hz display state for Live real-time speed & latency pills (sliding window over plotted slices)
    double pill_speed_mbps         = 0.0;
    double pill_lat_ms             = 0.0;
    double pill_last_update_ui_sec = -1.0;
    double pill_last_slice_elapsed = -1.0;
    size_t pill_last_slice_count   = 0;
};

struct ChartFonts {
    ImFont* regular    = nullptr;
    ImFont* med_bold   = nullptr; // Slightly bolder for main speed tracker text & panel titles
    ImFont* small_thin = nullptr; // Thin/smaller for latency/jitter trackers & compact pills
};

void render_perf_chart(const MetricsSnapshot& snap,
                       PerfChartState& state,
                       RangeSelection& selection,
                       const ChartFonts& fonts,
                       bool is_running,
                       float height);

} // namespace md::ui
