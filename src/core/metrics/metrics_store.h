#pragma once

#include "core/types.h"
#include <array>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace md {

struct TimeSlicePoint {
    double elapsed_sec    = 0.0;
    double speed_mbps     = 0.0;
    double max_latency_ms = 0.0;
    double avg_latency_ms = 0.0;
    double jitter_ms      = 0.0;
    double progress_pct   = 0.0;
    uint64_t lba          = 0;
    bool os_noise         = false;
    bool is_write         = false;
    bool is_mostly_trim   = false;
};

struct GeneralBin {
    bool populated        = false;
    double lba_center_pct = 0.0;   // 0..100% of scanned range
    uint64_t lba_start    = 0;
    uint64_t lba_end      = 0;
    double speed_mbps     = 0.0;
    double max_latency_ms = 0.0;
    bool has_error        = false;
    bool mostly_zeroed    = false;
    uint32_t sample_count = 0;
};

struct TimingMapCell {
    uint64_t start_lba    = 0;
    uint64_t end_lba      = 0;
    uint32_t cmd_count    = 0;
    uint32_t zeroed_count = 0;
    uint32_t error_count  = 0;
    double min_lat_ms     = 1e9;
    double max_lat_ms     = 0.0;
    double sum_lat_ms     = 0.0;
    double sum_speed_mbps = 0.0;

    bool tested() const { return cmd_count > 0; }
    double avg_lat_ms() const { return cmd_count > 0 ? (sum_lat_ms / cmd_count) : 0.0; }
    double avg_speed_mbps() const { return cmd_count > 0 ? (sum_speed_mbps / cmd_count) : 0.0; }
    bool is_all_zeroed() const { return cmd_count > 0 && zeroed_count == cmd_count && error_count == 0; }
};

struct MetricsSummary {
    EngineState state = EngineState::Idle;
    std::string phase_label = "Pronto";
    std::string status_detail;

    uint64_t disk_total_lbas = 1;     // Full disk capacity in LBAs (minimap & timing map coordinate space)
    bool is_partial_retest   = false; // True when running/displaying a selected-range retest
    uint64_t range_start_lba = 0;
    uint64_t range_end_lba   = 0;
    uint32_t sector_size     = 512;
    uint64_t current_lba     = 0;
    uint64_t bytes_processed = 0;
    double progress_pct      = 0.0;
    double elapsed_sec       = 0.0;

    double current_speed_mbps = 0.0;
    double avg_speed_mbps     = 0.0;
    double median_speed_mbps  = 0.0;
    double peak_speed_mbps    = 0.0;

    double current_lat_ms     = 0.0;
    double median_lat_ms      = 0.0;
    double max_lat_ms         = 0.0;
    double live_jitter_ms     = 0.0;

    uint64_t total_cmds       = 0;
    uint64_t zeroed_cmds      = 0;
    uint64_t error_cmds       = 0;
    uint64_t integrity_errors = 0;

    int active_pass           = 0;
    int total_passes          = 1;

    // SLC cache drop detection (for write modes)
    bool slc_drop_detected    = false;
    double slc_drop_at_gb     = 0.0;
    double slc_pre_speed_mbps = 0.0;
    double slc_post_speed_mbps = 0.0;

    bool current_os_noise     = false;

    // Real-time Timing Map stream metadata (DiskAnalyzer-style sliding window)
    uint64_t stream_block_bytes      = 4ULL * 1024 * 1024;
    uint64_t stream_window_start_lba = 0;
    uint64_t stream_window_end_lba   = 0;
    int stream_cursor_idx            = -1;
};

struct MetricsSnapshot {
    MetricsSummary summary;
    std::vector<TimeSlicePoint> time_slices;
    std::array<std::vector<GeneralBin>, 3> pass_bins; // Up to 3 overlaid passes
    std::vector<TimingMapCell> map_cells;             // General 0..100% full-disk map (80x22 = 1760 cells)
    std::vector<TimingMapCell> stream_cells;          // Live sliding window map (80x22 = 1760 cells)
    std::array<uint64_t, 8> stream_archived_counts{}; // Counts of blocks already scrolled off top of Live grid
    int map_cols = 80;
    int map_rows = 22;
    std::vector<std::string> event_log;
};

class MetricsStore {
public:
    static constexpr int kMapCols  = 80;
    static constexpr int kMapRows  = 22;
    static constexpr int kMapCells = kMapCols * kMapRows; // 1760 high-density crisp blocks
    static constexpr int kHalfMapCells = (kMapRows / 2) * kMapCols; // 880 blocks (half-screen slide)
    static constexpr int kGeneralBins = 800;
    static constexpr size_t kMaxTimeSlices = 3600; // ~144s at 25Hz
    static constexpr size_t kArchiveHistBins = 1002; // 0..1000 => [0.0..100.0ms), 1001 => >=100ms

    MetricsStore();

    void reset(uint64_t disk_total_lbas,
               uint64_t start_lba,
               uint64_t end_lba,
               uint32_t sector_size,
               int total_passes = 1,
               bool is_partial_retest = false,
               uint64_t stream_block_bytes = 4ULL * 1024 * 1024,
               bool linear_stream = true);
    void set_thresholds(const LatencyThresholds& t);
    void set_state(EngineState st, const std::string& phase, const std::string& detail = {});
    void set_phase(const std::string& phase, int active_pass = 0);
    void add_log(const std::string& line);

    // Called from I/O worker for every completed block command
    void record_command(uint64_t lba,
                        uint32_t bytes,
                        double latency_ms,
                        double elapsed_sec,
                        double progress_pct,
                        bool is_zeroed,
                        bool is_error,
                        bool is_integrity_error,
                        bool is_write,
                        int pass_index,
                        bool os_noise_flag);

    // Flushes any pending slice (called at end of test)
    void flush_slice(double elapsed_sec);

    // Thread-safe snapshot for UI rendering (called at 30-60 Hz)
    MetricsSnapshot snapshot() const;

    // Pure classification helper (works live when user tweaks ms thresholds)
    static LatencyBucket classify_cell(const TimingMapCell& cell,
                                       const LatencyThresholds& t);

private:
    void record_latency_hist(double lat_ms);
    double compute_median_lat_locked() const;
    void record_speed_hist(double speed_mbps);
    double compute_median_speed_locked() const;

    void init_stream_window_locked(uint64_t base_lba);
    void archive_cell_locked(const TimingMapCell& cell);
    void slide_stream_half_locked();
    void recompute_archived_counts_locked();

    mutable std::mutex mtx_;
    MetricsSummary summary_;
    LatencyThresholds active_thresholds_;
    std::deque<TimeSlicePoint> slices_;
    std::array<std::vector<GeneralBin>, 3> pass_bins_;
    std::vector<TimingMapCell> cells_;        // General full-disk 80x22 cells
    std::vector<TimingMapCell> stream_cells_; // Live sliding-window 80x22 cells
    std::deque<std::string> log_;

    // Stream window tracking
    bool linear_stream_              = true;
    uint64_t stream_lbas_per_cell_   = 8192;
    uint64_t stream_base_lba_        = 0;
    int stream_last_pass_            = 0;
    uint64_t stream_nonlin_bytes_acc_ = 0;
    int stream_nonlin_cursor_        = 0;
    // Fixed-memory (8KB) archive of scrolled-off blocks (0.1ms resolution up to 100ms + >100ms + TRIM + Error)
    // Supports millions of 128KB blocks across multi-TB SSDs with zero RAM growth and live threshold updates!
    std::array<uint64_t, kArchiveHistBins> archived_lat_hist_{};
    uint64_t archived_trim_count_  = 0;
    uint64_t archived_error_count_ = 0;
    std::array<uint64_t, 8> archived_bucket_counts_{};

    // Slice accumulator (flushed every ~40ms for 25 Hz smooth oscilloscope!)
    double slice_start_sec_   = 0.0;
    uint64_t slice_bytes_      = 0;
    uint32_t slice_cmds_       = 0;
    uint32_t slice_zeroed_cmds_ = 0;
    double slice_sum_lat_     = 0.0;
    double slice_max_lat_     = 0.0;
    double slice_jitter_sum_  = 0.0;
    double prev_cmd_lat_ms_   = -1.0;
    bool slice_os_noise_      = false;
    bool slice_is_write_      = false;
    double slice_last_prog_   = 0.0;
    uint64_t slice_last_lba_  = 0;

    // Fast 128-bin logarithmic histograms for median latency (0.05..500ms) and median speed (1..16000 MB/s)
    std::array<uint64_t, 128> lat_hist_{};
    uint64_t lat_hist_total_ = 0;
    std::array<uint64_t, 128> speed_hist_{};
    uint64_t speed_hist_total_ = 0;

    // SLC drop tracker
    double write_peak_sustained_mbps_ = 0.0;
    int low_speed_streak_ = 0;
};

} // namespace md
