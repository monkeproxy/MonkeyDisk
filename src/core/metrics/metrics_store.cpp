#include "core/metrics/metrics_store.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace md {

namespace {

int lat_to_hist_bin(double lat_ms) {
    if (lat_ms <= 0.05) return 0;
    // Log scale from 0.05ms to 500ms across 128 bins
    double ratio = std::log(lat_ms / 0.05) / std::log(500.0 / 0.05);
    int b = static_cast<int>(ratio * 127.0);
    return std::clamp(b, 0, 127);
}

double hist_bin_to_lat(int bin) {
    double ratio = static_cast<double>(bin) / 127.0;
    return 0.05 * std::pow(500.0 / 0.05, ratio);
}

int speed_to_hist_bin(double speed_mbps) {
    if (speed_mbps <= 1.0) return 0;
    // Log scale from 1 MB/s to 16000 MB/s across 128 bins
    double ratio = std::log(speed_mbps / 1.0) / std::log(16000.0 / 1.0);
    int b = static_cast<int>(ratio * 127.0);
    return std::clamp(b, 0, 127);
}

double hist_bin_to_speed(int bin) {
    double ratio = static_cast<double>(bin) / 127.0;
    return 1.0 * std::pow(16000.0 / 1.0, ratio);
}

constexpr size_t lat_to_archive_bin(double lat_ms) {
    if (lat_ms <= 0.0) return 0;
    double scaled = lat_ms * 10.0; // 0.1ms buckets
    if (scaled >= 1001.0) return MetricsStore::kArchiveHistBins - 1;
    return static_cast<size_t>(scaled);
}

LatencyBucket classify_lat_ms(double lat, const LatencyThresholds& t) {
    if (lat < t.optimal_ms)  return LatencyBucket::Optimal;
    if (lat < t.good_ms)     return LatencyBucket::Good;
    if (lat < t.mild_ms)     return LatencyBucket::MildDelay;
    if (lat < t.moderate_ms) return LatencyBucket::ModerateDelay;
    return LatencyBucket::SevereSlowdown;
}

void accumulate_cell(TimingMapCell& cell,
                     double latency_ms,
                     double cmd_speed_mbps,
                     bool is_zeroed,
                     bool is_error,
                     bool is_integrity_error) {
    cell.cmd_count++;
    if (is_zeroed) cell.zeroed_count++;
    if (is_error || is_integrity_error) cell.error_count++;
    if (!is_zeroed) {
        if (latency_ms < cell.min_lat_ms) cell.min_lat_ms = latency_ms;
        if (latency_ms > cell.max_lat_ms) cell.max_lat_ms = latency_ms;
        cell.sum_lat_ms += latency_ms;
    } else if (cell.cmd_count == cell.zeroed_count) {
        if (latency_ms < cell.min_lat_ms) cell.min_lat_ms = latency_ms;
        if (latency_ms > cell.max_lat_ms) cell.max_lat_ms = latency_ms;
        cell.sum_lat_ms += latency_ms;
    }
    cell.sum_speed_mbps += cmd_speed_mbps;
}

} // namespace

MetricsStore::MetricsStore() {
    reset(1, 0, 1, 512, 1, false, 128ULL * 1024, true);
}

void MetricsStore::init_stream_window_locked(uint64_t base_lba) {
    stream_base_lba_ = base_lba;
    stream_cells_.assign(kMapCells, TimingMapCell{});
    const uint64_t cap_lba = std::max<uint64_t>(1, summary_.disk_total_lbas);
    for (int i = 0; i < kMapCells; ++i) {
        uint64_t s = base_lba + static_cast<uint64_t>(i) * stream_lbas_per_cell_;
        uint64_t e = s + stream_lbas_per_cell_;
        if (s > cap_lba) s = cap_lba;
        if (e > cap_lba) e = cap_lba;
        stream_cells_[i].start_lba = s;
        stream_cells_[i].end_lba   = e;
    }
    summary_.stream_window_start_lba = base_lba;
    summary_.stream_window_end_lba   = std::min(cap_lba, base_lba + static_cast<uint64_t>(kMapCells) * stream_lbas_per_cell_);
    summary_.stream_cursor_idx       = -1;
}

void MetricsStore::archive_cell_locked(const TimingMapCell& cell) {
    if (!cell.tested()) return;
    if (cell.error_count > 0) {
        archived_error_count_++;
        archived_bucket_counts_[static_cast<size_t>(LatencyBucket::Error)]++;
    } else if (cell.is_all_zeroed()) {
        archived_trim_count_++;
        archived_bucket_counts_[static_cast<size_t>(LatencyBucket::ZeroedTrim)]++;
    } else {
        size_t bin = lat_to_archive_bin(cell.max_lat_ms);
        archived_lat_hist_[bin]++;
        LatencyBucket b = classify_lat_ms(cell.max_lat_ms, active_thresholds_);
        archived_bucket_counts_[static_cast<size_t>(b)]++;
    }
}

void MetricsStore::slide_stream_half_locked() {
    // Archive top half (rows 0..10 = 880 blocks) before shifting
    for (int i = 0; i < kHalfMapCells; ++i) {
        archive_cell_locked(stream_cells_[i]);
    }
    // Move bottom half (rows 11..21) up to top half (rows 0..10)
    for (int i = 0; i < kHalfMapCells; ++i) {
        stream_cells_[i] = stream_cells_[i + kHalfMapCells];
    }
    stream_base_lba_ += static_cast<uint64_t>(kHalfMapCells) * stream_lbas_per_cell_;
    const uint64_t cap_lba = std::max<uint64_t>(1, summary_.disk_total_lbas);
    // Clear bottom half (rows 11..21) for incoming blocks
    for (int i = kHalfMapCells; i < kMapCells; ++i) {
        TimingMapCell c{};
        uint64_t s = stream_base_lba_ + static_cast<uint64_t>(i) * stream_lbas_per_cell_;
        uint64_t e = s + stream_lbas_per_cell_;
        if (s > cap_lba) s = cap_lba;
        if (e > cap_lba) e = cap_lba;
        c.start_lba = s;
        c.end_lba   = e;
        stream_cells_[i] = c;
    }
    summary_.stream_window_start_lba = stream_base_lba_;
    summary_.stream_window_end_lba   = std::min(cap_lba, stream_base_lba_ + static_cast<uint64_t>(kMapCells) * stream_lbas_per_cell_);
    // Shift live cursor index up with the moved blocks so it NEVER gets stuck at the last block!
    if (summary_.stream_cursor_idx >= kHalfMapCells) {
        summary_.stream_cursor_idx -= kHalfMapCells;
    } else {
        summary_.stream_cursor_idx = -1;
    }
}

void MetricsStore::recompute_archived_counts_locked() {
    archived_bucket_counts_.fill(0);
    archived_bucket_counts_[static_cast<size_t>(LatencyBucket::Error)]      = archived_error_count_;
    archived_bucket_counts_[static_cast<size_t>(LatencyBucket::ZeroedTrim)] = archived_trim_count_;
    for (size_t i = 0; i < kArchiveHistBins; ++i) {
        uint64_t cnt = archived_lat_hist_[i];
        if (cnt == 0) continue;
        double rep_ms = (i + 1 >= kArchiveHistBins) ? 105.0 : ((static_cast<double>(i) + 0.05) / 10.0);
        LatencyBucket b = classify_lat_ms(rep_ms, active_thresholds_);
        archived_bucket_counts_[static_cast<size_t>(b)] += cnt;
    }
}

void MetricsStore::set_thresholds(const LatencyThresholds& t) {
    std::lock_guard<std::mutex> lk(mtx_);
    bool changed = (t.optimal_ms != active_thresholds_.optimal_ms ||
                    t.good_ms != active_thresholds_.good_ms ||
                    t.mild_ms != active_thresholds_.mild_ms ||
                    t.moderate_ms != active_thresholds_.moderate_ms);
    if (changed) {
        active_thresholds_ = t;
        recompute_archived_counts_locked();
    }
}

void MetricsStore::reset(uint64_t disk_total_lbas,
                         uint64_t start_lba,
                         uint64_t end_lba,
                         uint32_t sector_size,
                         int total_passes,
                         bool is_partial_retest,
                         uint64_t stream_block_bytes,
                         bool linear_stream) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (disk_total_lbas == 0) disk_total_lbas = std::max<uint64_t>(1, end_lba);
    if (end_lba == 0 || end_lba > disk_total_lbas) end_lba = disk_total_lbas;
    if (start_lba >= end_lba) start_lba = (end_lba > 0) ? (end_lba - 1) : 0;
    if (sector_size == 0) sector_size = 512;
    if (stream_block_bytes < 128ULL * 1024) stream_block_bytes = 128ULL * 1024;

    const bool preserve_full_disk_map =
        is_partial_retest &&
        summary_.disk_total_lbas == disk_total_lbas &&
        pass_bins_[0].size() == static_cast<size_t>(kGeneralBins) &&
        cells_.size() == static_cast<size_t>(kMapCells);

    summary_ = MetricsSummary{};
    summary_.disk_total_lbas    = disk_total_lbas;
    summary_.is_partial_retest  = is_partial_retest;
    summary_.range_start_lba    = start_lba;
    summary_.range_end_lba      = end_lba;
    summary_.sector_size        = sector_size;
    summary_.current_lba        = start_lba;
    summary_.total_passes       = std::clamp(total_passes, 1, 3);
    summary_.active_pass        = 0;
    summary_.stream_block_bytes = stream_block_bytes;

    slices_.clear();
    if (!preserve_full_disk_map) {
        log_.clear();
    }

    if (preserve_full_disk_map) {
        // Keep full-disk minimap & General timing map intact; refresh only bins/cells inside [start_lba, end_lba]
        for (int i = 0; i < kGeneralBins; ++i) {
            auto& b = pass_bins_[0][i];
            if (b.lba_end > start_lba && b.lba_start < end_lba) {
                b.populated      = false;
                b.speed_mbps     = 0.0;
                b.max_latency_ms = 0.0;
                b.has_error      = false;
                b.mostly_zeroed  = false;
                b.sample_count   = 0;
            }
        }
        for (int i = 0; i < kMapCells; ++i) {
            auto& c = cells_[i];
            if (c.end_lba > start_lba && c.start_lba < end_lba) {
                c.cmd_count      = 0;
                c.zeroed_count   = 0;
                c.error_count    = 0;
                c.min_lat_ms     = 1e9;
                c.max_lat_ms     = 0.0;
                c.sum_lat_ms     = 0.0;
                c.sum_speed_mbps = 0.0;
            }
        }
    } else {
        // Full-disk coordinate space: 0 .. disk_total_lbas
        for (int p = 0; p < 3; ++p) {
            pass_bins_[p].assign(kGeneralBins, GeneralBin{});
            for (int i = 0; i < kGeneralBins; ++i) {
                auto& b = pass_bins_[p][i];
                b.lba_center_pct = (static_cast<double>(i) + 0.5) * (100.0 / kGeneralBins);
                b.lba_start = (disk_total_lbas * static_cast<uint64_t>(i)) / kGeneralBins;
                b.lba_end   = (disk_total_lbas * static_cast<uint64_t>(i + 1)) / kGeneralBins;
            }
        }

        cells_.assign(kMapCells, TimingMapCell{});
        for (int i = 0; i < kMapCells; ++i) {
            cells_[i].start_lba = (disk_total_lbas * static_cast<uint64_t>(i)) / kMapCells;
            cells_[i].end_lba   = (disk_total_lbas * static_cast<uint64_t>(i + 1)) / kMapCells;
        }
    }

    // Initialize Real-Time sliding stream window starting at start_lba
    linear_stream_           = linear_stream;
    stream_lbas_per_cell_    = std::max<uint64_t>(1, stream_block_bytes / sector_size);
    stream_last_pass_        = 0;
    stream_nonlin_bytes_acc_ = 0;
    stream_nonlin_cursor_    = 0;
    archived_lat_hist_.fill(0);
    archived_trim_count_     = 0;
    archived_error_count_    = 0;
    archived_bucket_counts_.fill(0);
    init_stream_window_locked(start_lba);

    slice_start_sec_   = 0.0;
    slice_bytes_       = 0;
    slice_cmds_        = 0;
    slice_zeroed_cmds_ = 0;
    slice_sum_lat_    = 0.0;
    slice_max_lat_    = 0.0;
    slice_jitter_sum_ = 0.0;
    prev_cmd_lat_ms_  = -1.0;
    slice_os_noise_   = false;
    slice_is_write_   = false;
    slice_last_prog_  = 0.0;
    slice_last_lba_   = start_lba;

    lat_hist_.fill(0);
    lat_hist_total_ = 0;
    speed_hist_.fill(0);
    speed_hist_total_ = 0;
    write_peak_sustained_mbps_ = 0.0;
    low_speed_streak_ = 0;
}

void MetricsStore::set_state(EngineState st, const std::string& phase, const std::string& detail) {
    std::lock_guard<std::mutex> lk(mtx_);
    summary_.state = st;
    if (!phase.empty()) summary_.phase_label = phase;
    summary_.status_detail = detail;
}

void MetricsStore::set_phase(const std::string& phase, int active_pass) {
    std::lock_guard<std::mutex> lk(mtx_);
    summary_.phase_label = phase;
    summary_.active_pass = std::clamp(active_pass, 0, 2);
}

void MetricsStore::add_log(const std::string& line) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (log_.size() >= 120) log_.pop_front();
    log_.push_back(line);
}

void MetricsStore::record_latency_hist(double lat_ms) {
    lat_hist_[lat_to_hist_bin(lat_ms)]++;
    lat_hist_total_++;
}

double MetricsStore::compute_median_lat_locked() const {
    if (lat_hist_total_ == 0) return 0.0;
    uint64_t target = lat_hist_total_ / 2;
    uint64_t acc = 0;
    for (int i = 0; i < 128; ++i) {
        acc += lat_hist_[i];
        if (acc >= target) return hist_bin_to_lat(i);
    }
    return 0.0;
}

void MetricsStore::record_speed_hist(double speed_mbps) {
    if (speed_mbps <= 0.1) return;
    speed_hist_[speed_to_hist_bin(speed_mbps)]++;
    speed_hist_total_++;
}

double MetricsStore::compute_median_speed_locked() const {
    if (speed_hist_total_ == 0) return 0.0;
    uint64_t target = speed_hist_total_ / 2;
    uint64_t acc = 0;
    for (int i = 0; i < 128; ++i) {
        acc += speed_hist_[i];
        if (acc >= target) return hist_bin_to_speed(i);
    }
    return 0.0;
}

void MetricsStore::record_command(uint64_t lba,
                                  uint32_t bytes,
                                  double latency_ms,
                                  double elapsed_sec,
                                  double progress_pct,
                                  bool is_zeroed,
                                  bool is_error,
                                  bool is_integrity_error,
                                  bool is_write,
                                  int pass_index,
                                  bool os_noise_flag) {
    std::lock_guard<std::mutex> lk(mtx_);

    summary_.elapsed_sec = elapsed_sec;
    summary_.current_lba = lba;
    summary_.progress_pct = std::clamp(progress_pct, 0.0, 100.0);
    summary_.bytes_processed += bytes;
    summary_.total_cmds++;
    summary_.current_lat_ms = latency_ms;
    summary_.current_os_noise = os_noise_flag;

    if (is_zeroed) summary_.zeroed_cmds++;
    if (is_error) summary_.error_cmds++;
    if (is_integrity_error) summary_.integrity_errors++;
    if (latency_ms > summary_.max_lat_ms) summary_.max_lat_ms = latency_ms;

    if (!is_zeroed && !is_error) {
        record_latency_hist(latency_ms);
        summary_.median_lat_ms = compute_median_lat_locked();
    }

    if (elapsed_sec > 0.001) {
        summary_.avg_speed_mbps = (static_cast<double>(summary_.bytes_processed) / (1024.0 * 1024.0)) / elapsed_sec;
        if (speed_hist_total_ == 0) {
            summary_.median_speed_mbps = summary_.avg_speed_mbps;
        }
    }

    // Command instantaneous speed (MB/s)
    double cmd_speed_mbps = (latency_ms > 0.0005)
        ? (static_cast<double>(bytes) / (1024.0 * 1024.0)) / (latency_ms / 1000.0)
        : 0.0;

    // 1. Update General Timing Map cell (always indexed against full disk 0 .. disk_total_lbas!)
    double disk_span = static_cast<double>(std::max<uint64_t>(1, summary_.disk_total_lbas));
    double disk_frac = std::clamp(static_cast<double>(lba) / disk_span, 0.0, 0.9999999);
    size_t cell_idx = static_cast<size_t>(disk_frac * static_cast<double>(kMapCells));
    if (cell_idx >= cells_.size()) cell_idx = cells_.size() - 1;
    accumulate_cell(cells_[cell_idx], latency_ms, cmd_speed_mbps, is_zeroed, is_error, is_integrity_error);

    // 2. Update Real-Time Sliding Stream Timing Map (DiskAnalyzer-style half-screen auto-slide!)
    if (linear_stream_) {
        if (pass_index != stream_last_pass_) {
            // New full pass (e.g. FullBenchCycle Phase 2 integrity read): restart stream from range start
            for (const auto& sc : stream_cells_) archive_cell_locked(sc);
            stream_last_pass_ = pass_index;
            init_stream_window_locked(summary_.range_start_lba);
        }
        if (lba >= stream_base_lba_) {
            uint64_t rel = (lba - stream_base_lba_) / stream_lbas_per_cell_;
            // Slide half-screen up whenever cursor passes the last visible block!
            int safety_slides = 0;
            while (rel >= static_cast<uint64_t>(kMapCells) && safety_slides < 8) {
                slide_stream_half_locked();
                rel = (lba >= stream_base_lba_) ? ((lba - stream_base_lba_) / stream_lbas_per_cell_) : 0;
                safety_slides++;
            }
            if (rel >= static_cast<uint64_t>(kMapCells)) {
                // Large jump: archive current window and reposition directly
                for (const auto& sc : stream_cells_) archive_cell_locked(sc);
                uint64_t aligned_base = (lba / stream_lbas_per_cell_) * stream_lbas_per_cell_;
                init_stream_window_locked(aligned_base);
                rel = 0;
            }
            int sidx = static_cast<int>(rel);
            accumulate_cell(stream_cells_[sidx], latency_ms, cmd_speed_mbps, is_zeroed, is_error, is_integrity_error);
            if (sidx > summary_.stream_cursor_idx) {
                summary_.stream_cursor_idx = sidx;
            } else if (summary_.stream_cursor_idx < 0 || summary_.stream_cursor_idx >= kMapCells) {
                summary_.stream_cursor_idx = sidx;
            }
        }
    } else {
        // Non-linear modes (RandomReadFTL / SafeMixed): advance sequential stream blocks smoothly
        if (stream_nonlin_cursor_ >= kMapCells) {
            slide_stream_half_locked();
            stream_nonlin_cursor_ = kHalfMapCells;
        }
        auto& sc = stream_cells_[stream_nonlin_cursor_];
        if (sc.cmd_count == 0 || latency_ms > sc.max_lat_ms) {
            sc.start_lba = lba;
            sc.end_lba   = std::min(summary_.disk_total_lbas, lba + std::max<uint64_t>(1, bytes / summary_.sector_size));
        }
        accumulate_cell(sc, latency_ms, cmd_speed_mbps, is_zeroed, is_error, is_integrity_error);
        summary_.stream_cursor_idx = stream_nonlin_cursor_;
        stream_nonlin_bytes_acc_ += bytes;
        if (stream_nonlin_bytes_acc_ >= summary_.stream_block_bytes) {
            stream_nonlin_bytes_acc_ = 0;
            stream_nonlin_cursor_++;
        }
    }

    // Accumulate 40ms time slice (25 Hz smooth oscilloscope!)
    if (slice_cmds_ == 0) {
        slice_start_sec_ = elapsed_sec;
    }
    slice_bytes_ += bytes;
    slice_cmds_++;
    if (is_zeroed) slice_zeroed_cmds_++;
    slice_sum_lat_ += latency_ms;
    if (latency_ms > slice_max_lat_) slice_max_lat_ = latency_ms;
    if (prev_cmd_lat_ms_ >= 0.0) {
        slice_jitter_sum_ += std::abs(latency_ms - prev_cmd_lat_ms_);
    }
    prev_cmd_lat_ms_ = latency_ms;
    slice_os_noise_ = slice_os_noise_ || os_noise_flag;
    slice_is_write_ = is_write;
    slice_last_prog_ = summary_.progress_pct;
    slice_last_lba_ = lba;

    double dt = elapsed_sec - slice_start_sec_;
    if (dt >= 0.040) { // ~25 Hz update resolution
        TimeSlicePoint pt;
        pt.elapsed_sec    = elapsed_sec;
        pt.speed_mbps     = (static_cast<double>(slice_bytes_) / (1024.0 * 1024.0)) / dt;
        pt.max_latency_ms = slice_max_lat_;
        pt.avg_latency_ms = slice_sum_lat_ / static_cast<double>(slice_cmds_);
        pt.jitter_ms      = slice_jitter_sum_ / static_cast<double>(slice_cmds_);
        pt.progress_pct   = slice_last_prog_;
        pt.lba            = slice_last_lba_;
        pt.os_noise       = slice_os_noise_;
        pt.is_write       = slice_is_write_;
        pt.is_mostly_trim = (!slice_is_write_ && (slice_zeroed_cmds_ * 2 >= slice_cmds_));

        summary_.current_speed_mbps = pt.speed_mbps;
        summary_.live_jitter_ms     = pt.jitter_ms;
        if (pt.speed_mbps > summary_.peak_speed_mbps) {
            summary_.peak_speed_mbps = pt.speed_mbps;
        }
        record_speed_hist(pt.speed_mbps);
        summary_.median_speed_mbps = compute_median_speed_locked();

        // Update General Chart / Global Minimap bin (always indexed against full disk 0 .. disk_total_lbas!)
        int p = std::clamp(pass_index, 0, 2);
        size_t bin_idx = static_cast<size_t>(disk_frac * static_cast<double>(kGeneralBins));
        if (bin_idx >= pass_bins_[p].size()) bin_idx = pass_bins_[p].size() - 1;
        auto& bin = pass_bins_[p][bin_idx];
        double n = static_cast<double>(bin.sample_count);
        bin.speed_mbps = (bin.speed_mbps * n + pt.speed_mbps) / (n + 1.0);
        if (pt.max_latency_ms > bin.max_latency_ms) bin.max_latency_ms = pt.max_latency_ms;
        if (is_error || is_integrity_error) bin.has_error = true;
        bin.mostly_zeroed = pt.is_mostly_trim;
        bin.sample_count++;
        bin.populated = true;

        // Detect SLC Cache -> Native NAND speed drop during write modes
        if (is_write && !summary_.slc_drop_detected) {
            double written_gb = static_cast<double>(summary_.bytes_processed) / (1024.0 * 1024.0 * 1024.0);
            if (written_gb < 2.0) {
                if (pt.speed_mbps > write_peak_sustained_mbps_) {
                    write_peak_sustained_mbps_ = pt.speed_mbps;
                }
            } else if (write_peak_sustained_mbps_ > 150.0) {
                if (pt.speed_mbps < write_peak_sustained_mbps_ * 0.55) {
                    low_speed_streak_++;
                    if (low_speed_streak_ >= 15) { // sustained for ~0.6s
                        summary_.slc_drop_detected   = true;
                        summary_.slc_drop_at_gb      = written_gb;
                        summary_.slc_pre_speed_mbps  = write_peak_sustained_mbps_;
                        summary_.slc_post_speed_mbps = pt.speed_mbps;
                        char msg[160];
                        snprintf(msg, sizeof(msg),
                                 "[SLC -> NAND] Queda detectada em %.1f GB gravados (%.0f MB/s -> %.0f MB/s)",
                                 written_gb, write_peak_sustained_mbps_, pt.speed_mbps);
                        if (log_.size() >= 120) log_.pop_front();
                        log_.push_back(msg);
                    }
                } else {
                    low_speed_streak_ = 0;
                    if (pt.speed_mbps > write_peak_sustained_mbps_) {
                        write_peak_sustained_mbps_ = pt.speed_mbps;
                    }
                }
            }
        }

        if (slices_.size() >= kMaxTimeSlices) slices_.pop_front();
        slices_.push_back(pt);

        // Reset slice accumulator
        slice_start_sec_   = elapsed_sec;
        slice_bytes_       = 0;
        slice_cmds_        = 0;
        slice_zeroed_cmds_ = 0;
        slice_sum_lat_     = 0.0;
        slice_max_lat_     = 0.0;
        slice_jitter_sum_  = 0.0;
        slice_os_noise_    = false;
    }
}

void MetricsStore::flush_slice(double elapsed_sec) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (slice_cmds_ == 0) return;
    double dt = std::max(0.005, elapsed_sec - slice_start_sec_);
    TimeSlicePoint pt;
    pt.elapsed_sec    = elapsed_sec;
    pt.speed_mbps     = (static_cast<double>(slice_bytes_) / (1024.0 * 1024.0)) / dt;
    pt.max_latency_ms = slice_max_lat_;
    pt.avg_latency_ms = slice_sum_lat_ / static_cast<double>(slice_cmds_);
    pt.jitter_ms      = slice_jitter_sum_ / static_cast<double>(slice_cmds_);
    pt.progress_pct   = slice_last_prog_;
    pt.lba            = slice_last_lba_;
    pt.os_noise       = slice_os_noise_;
    pt.is_write       = slice_is_write_;
    pt.is_mostly_trim = (!slice_is_write_ && (slice_zeroed_cmds_ * 2 >= slice_cmds_));

    summary_.current_speed_mbps = pt.speed_mbps;
    if (pt.speed_mbps > summary_.peak_speed_mbps) {
        summary_.peak_speed_mbps = pt.speed_mbps;
    }
    record_speed_hist(pt.speed_mbps);
    summary_.median_speed_mbps = compute_median_speed_locked();

    double disk_span = static_cast<double>(std::max<uint64_t>(1, summary_.disk_total_lbas));
    double disk_frac = std::clamp(static_cast<double>(slice_last_lba_) / disk_span, 0.0, 0.9999999);
    size_t bin_idx = static_cast<size_t>(disk_frac * static_cast<double>(kGeneralBins));
    int p = std::clamp(summary_.active_pass, 0, 2);
    if (bin_idx < pass_bins_[p].size()) {
        auto& bin = pass_bins_[p][bin_idx];
        double n = static_cast<double>(bin.sample_count);
        bin.speed_mbps = (bin.speed_mbps * n + pt.speed_mbps) / (n + 1.0);
        if (pt.max_latency_ms > bin.max_latency_ms) bin.max_latency_ms = pt.max_latency_ms;
        bin.sample_count++;
        bin.populated = true;
    }

    if (slices_.size() >= kMaxTimeSlices) slices_.pop_front();
    slices_.push_back(pt);
    slice_cmds_ = 0;
    slice_bytes_ = 0;
}

MetricsSnapshot MetricsStore::snapshot() const {
    std::lock_guard<std::mutex> lk(mtx_);
    MetricsSnapshot snap;
    snap.summary                = summary_;
    snap.time_slices.assign(slices_.begin(), slices_.end());
    snap.pass_bins              = pass_bins_;
    snap.map_cells              = cells_;
    snap.stream_cells           = stream_cells_;
    snap.stream_archived_counts = archived_bucket_counts_;
    snap.map_cols               = kMapCols;
    snap.map_rows               = kMapRows;
    snap.event_log.assign(log_.begin(), log_.end());
    return snap;
}

LatencyBucket MetricsStore::classify_cell(const TimingMapCell& cell,
                                          const LatencyThresholds& t) {
    if (!cell.tested()) return LatencyBucket::Untested;
    if (cell.error_count > 0) return LatencyBucket::Error;
    if (cell.is_all_zeroed()) return LatencyBucket::ZeroedTrim;

    double lat = cell.max_lat_ms; // Worst-case latency highlights micro-stutters!

    if (lat < t.optimal_ms)  return LatencyBucket::Optimal;
    if (lat < t.good_ms)     return LatencyBucket::Good;
    if (lat < t.mild_ms)     return LatencyBucket::MildDelay;
    if (lat < t.moderate_ms) return LatencyBucket::ModerateDelay;
    return LatencyBucket::SevereSlowdown;
}

} // namespace md
