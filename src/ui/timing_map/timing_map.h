#pragma once

#include "core/types.h"
#include "core/metrics/metrics_store.h"
#include "ui/perf_chart/perf_chart.h"

namespace md::ui {

struct TimingMapState {
    ChartViewMode view_mode = ChartViewMode::Live; // Live (DiskAnalyzer sliding stream) <-> General (0-100%)
    int drag_start_cell     = -1;
    bool dragging           = false;
    bool dragging_minimap   = false;
};

RetestRequest render_timing_map(const MetricsSnapshot& snap,
                                const LatencyThresholds& thresholds,
                                TimingMapState& state,
                                RangeSelection& selection,
                                const ChartFonts& fonts,
                                bool is_running);

} // namespace md::ui
