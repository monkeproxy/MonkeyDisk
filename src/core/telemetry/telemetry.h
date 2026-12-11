#pragma once

#include "core/types.h"
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace md {

class TelemetryService {
public:
    TelemetryService();
    ~TelemetryService();

    // Sets the active disk to monitor (resets temperature history & polls immediately including Identify once).
    void set_target_disk(const DiskInfo& disk);
    void clear_target();

    // Inform whether an active I/O test is currently stressing the SSD.
    // When transitioning from under_load=true -> false, triggers an immediate post-load poll!
    void set_under_load(bool under_load);

    // When true (default), pauses periodic SMART/NVMe polling during active scans
    // so Admin commands never create artificial latency spikes on DRAM-less NVMe SSDs.
    void set_pause_during_scan(bool pause);
    bool pause_during_scan() const { return pause_during_scan_.load(); }

    // Trigger an immediate one-shot refresh (e.g. user clicks Att).
    void request_refresh();

    // Thread-safe copy of the latest telemetry snapshot.
    TelemetrySnapshot snapshot() const;

    // One-shot direct query (fetch_identify=false skips heavy 4KB Identify Controller on periodic polls).
    static TelemetrySnapshot query_once(const DiskInfo& disk, bool fetch_identify = true);

private:
    void worker_loop();

    mutable std::mutex mtx_;
    DiskInfo target_disk_;
    bool has_target_ = false;
    bool need_identify_ = true;
    std::string cached_identify_summary_;
    TelemetrySnapshot latest_;

    // Persistent thermal tracking across polls for current disk
    int tracked_min_temp_ = 999;
    int tracked_max_temp_ = -999;
    int tracked_load_samples_ = 0;

    std::atomic<bool> running_{false};
    std::atomic<bool> under_load_{false};
    std::atomic<bool> pause_during_scan_{true};
    std::atomic<bool> refresh_now_{false};
    std::thread worker_;
};

} // namespace md
