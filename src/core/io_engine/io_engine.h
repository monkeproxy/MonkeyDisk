#pragma once

#include "core/types.h"
#include "core/metrics/metrics_store.h"
#include "core/safety/safety_guard.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace md {

// Low-level aligned buffer pool (VirtualAlloc, 4KB-aligned, zero heap/GC jitter)
struct AlignedBufferPool {
    uint8_t* base = nullptr;
    size_t slot_size = 0;
    size_t slot_count = 0;

    bool allocate(size_t count, size_t bytes_per_slot);
    void release();
    uint8_t* slot(size_t i) const { return base + i * slot_size; }
    ~AlignedBufferPool() { release(); }
};

// Shared context passed to individual modular test modes
struct IoRunContext {
    DiskInfo disk;
    TestConfig config;
    MetricsStore* metrics = nullptr;
    SafetyGuard* safety = nullptr;
    std::atomic<bool>* stop_flag = nullptr;
    std::atomic<bool>* pause_flag = nullptr;

    double qpc_inv_freq_ms = 0.0;
    int64_t start_qpc = 0;
    mutable int64_t paused_qpc_total = 0;

    double elapsed_sec() const;
    void wait_if_paused() const;
    bool should_stop() const { return stop_flag->load(); }

    // Ultra-fast 64-bit check: true if entire buffer is 0x00 or 0xFF (likely TRIM/unmapped)
    static bool is_uniform_zero_or_ff(const uint8_t* buf, size_t len);

    // Non-compressible deterministic LBA-bound pattern for write + integrity verification
    static void fill_lba_pattern(uint8_t* buf, size_t len, uint64_t lba, uint64_t session_salt);
    static bool verify_lba_pattern(const uint8_t* buf, size_t len, uint64_t lba, uint64_t session_salt);

    // Samples Windows host CPU / disk queue to detect OS interference during test
    bool sample_os_noise(void* disk_handle, uint32_t active_qd);

private:
    int64_t last_noise_qpc_ = 0;
    uint64_t prev_idle_ = 0;
    uint64_t prev_kernel_ = 0;
    uint64_t prev_user_ = 0;
    bool cached_os_noise_ = false;
};

class IoEngine {
public:
    IoEngine(MetricsStore& metrics, SafetyGuard& safety);
    ~IoEngine();

    // Starts a test asynchronously on a dedicated high-priority worker thread.
    // Returns false and populates `out_error` if safety rules block execution.
    bool start(const DiskInfo& disk, const TestConfig& config, std::string& out_error);

    void pause();
    void resume();
    void stop();

    bool is_running() const { return active_.load(); }
    bool is_paused() const { return paused_.load(); }

private:
    void worker_entry(DiskInfo disk, TestConfig config);

    MetricsStore& metrics_;
    SafetyGuard& safety_;

    std::atomic<bool> active_{false};
    std::atomic<bool> stop_req_{false};
    std::atomic<bool> paused_{false};
    std::thread worker_;
};

} // namespace md
