#include "core/io_engine/io_engine.h"
#include "core/io_engine/modes/test_modes.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>

#include <algorithm>
#include <chrono>
#include <cstring>

namespace md {

bool AlignedBufferPool::allocate(size_t count, size_t bytes_per_slot) {
    release();
    if (count == 0 || bytes_per_slot == 0) return false;
    // Round slot size up to 4096 bytes for FILE_FLAG_NO_BUFFERING page alignment
    size_t aligned_slot = (bytes_per_slot + 4095) & ~static_cast<size_t>(4095);
    size_t total = aligned_slot * count;
    void* mem = VirtualAlloc(nullptr, total, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mem) return false;
    base = static_cast<uint8_t*>(mem);
    slot_size = aligned_slot;
    slot_count = count;
    return true;
}

void AlignedBufferPool::release() {
    if (base) {
        VirtualFree(base, 0, MEM_RELEASE);
        base = nullptr;
    }
    slot_size = 0;
    slot_count = 0;
}

double IoRunContext::elapsed_sec() const {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    int64_t active_ticks = std::max<int64_t>(0, now.QuadPart - start_qpc - paused_qpc_total);
    return (static_cast<double>(active_ticks) * qpc_inv_freq_ms) / 1000.0;
}

void IoRunContext::wait_if_paused() const {
    if (!pause_flag->load() || stop_flag->load()) return;
    LARGE_INTEGER p0{}, p1{};
    QueryPerformanceCounter(&p0);
    while (pause_flag->load() && !stop_flag->load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
    QueryPerformanceCounter(&p1);
    if (p1.QuadPart > p0.QuadPart) {
        paused_qpc_total += (p1.QuadPart - p0.QuadPart);
    }
}

bool IoRunContext::is_uniform_zero_or_ff(const uint8_t* buf, size_t len) {
    if (len == 0) return true;
    uint8_t first = buf[0];
    if (first != 0x00 && first != 0xFF) return false;

    const uint64_t pattern = (first == 0x00) ? 0ULL : ~0ULL;
    const size_t n64 = len / sizeof(uint64_t);
    const auto* p64 = reinterpret_cast<const uint64_t*>(buf);
    for (size_t i = 0; i < n64; ++i) {
        if (p64[i] != pattern) return false;
    }
    for (size_t i = n64 * sizeof(uint64_t); i < len; ++i) {
        if (buf[i] != first) return false;
    }
    return true;
}

namespace {
inline uint64_t splitmix64(uint64_t& x) {
    uint64_t z = (x += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}
} // namespace

void IoRunContext::fill_lba_pattern(uint8_t* buf, size_t len, uint64_t lba, uint64_t session_salt) {
    // Non-compressible deterministic 64-bit stream bound to exact LBA + session salt
    uint64_t state = (lba ^ 0xA5A55A5AF0F00F0FULL) + session_salt * 0x9E3779B97F4A7C15ULL;
    const size_t n64 = len / sizeof(uint64_t);
    auto* p64 = reinterpret_cast<uint64_t*>(buf);
    for (size_t i = 0; i < n64; ++i) {
        p64[i] = splitmix64(state);
    }
}

bool IoRunContext::verify_lba_pattern(const uint8_t* buf, size_t len, uint64_t lba, uint64_t session_salt) {
    uint64_t state = (lba ^ 0xA5A55A5AF0F00F0FULL) + session_salt * 0x9E3779B97F4A7C15ULL;
    const size_t n64 = len / sizeof(uint64_t);
    const auto* p64 = reinterpret_cast<const uint64_t*>(buf);
    for (size_t i = 0; i < n64; ++i) {
        if (p64[i] != splitmix64(state)) return false;
    }
    return true;
}

bool IoRunContext::sample_os_noise(void* disk_handle, uint32_t active_qd) {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    double dt_ms = static_cast<double>(now.QuadPart - last_noise_qpc_) * qpc_inv_freq_ms;
    if (last_noise_qpc_ != 0 && dt_ms < 200.0) {
        return cached_os_noise_;
    }
    last_noise_qpc_ = now.QuadPart;

    bool noisy = false;

    // 1. Check host CPU saturation (> 85% total CPU usage)
    FILETIME ft_idle{}, ft_kernel{}, ft_user{};
    if (GetSystemTimes(&ft_idle, &ft_kernel, &ft_user)) {
        auto to_u64 = [](FILETIME ft) -> uint64_t {
            return (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
        };
        uint64_t idle = to_u64(ft_idle);
        uint64_t kern = to_u64(ft_kernel);
        uint64_t user = to_u64(ft_user);
        if (prev_kernel_ != 0 || prev_user_ != 0) {
            uint64_t d_idle = idle - prev_idle_;
            uint64_t d_tot  = (kern - prev_kernel_) + (user - prev_user_);
            if (d_tot > 0) {
                double cpu_pct = 100.0 * (1.0 - static_cast<double>(d_idle) / static_cast<double>(d_tot));
                if (cpu_pct > 92.0) noisy = true;
            }
        }
        prev_idle_ = idle;
        prev_kernel_ = kern;
        prev_user_ = user;
    }

    // 2. Check external queue depth on the physical disk (only flag heavy external contention)
    if (disk_handle && disk_handle != INVALID_HANDLE_VALUE) {
        DISK_PERFORMANCE dp{};
        DWORD br = 0;
        if (DeviceIoControl(static_cast<HANDLE>(disk_handle), IOCTL_DISK_PERFORMANCE,
                            nullptr, 0, &dp, sizeof(dp), &br, nullptr)) {
            if (dp.QueueDepth > active_qd + 6) {
                noisy = true;
            }
        }
    }

    cached_os_noise_ = noisy;
    return noisy;
}

IoEngine::IoEngine(MetricsStore& metrics, SafetyGuard& safety)
    : metrics_(metrics), safety_(safety) {}

IoEngine::~IoEngine() {
    stop();
}

bool IoEngine::start(const DiskInfo& disk, const TestConfig& config, std::string& out_error) {
    if (active_.load()) {
        out_error = "Já existe um teste em andamento.";
        return false;
    }

    // Engine-level safety enforcement (cannot be bypassed by UI!)
    if (is_destructive_mode(config.mode)) {
        if (disk.is_permanently_protected()) {
            out_error = "BLOQUEIO PERMANENTE: Não é permitido executar testes destrutivos no disco do SO, WinPE (X:) ou pendrive do MonkeyDisk.";
            return false;
        }
        if (!safety_.is_unlocked_for(disk)) {
            out_error = "Modo Seguro ativo! Desbloqueie o Modo Bancada com o código de confirmação antes de iniciar testes destrutivos.";
            return false;
        }
    }

    if (config.mode == TestMode::SafeMixedTempFile && config.safe_temp_volume.empty()) {
        out_error = "Este SSD não possui partição montada com espaço livre para o Teste Misto Seguro em arquivo temporário.";
        return false;
    }

    if (worker_.joinable()) worker_.join();

    stop_req_.store(false);
    paused_.store(false);
    active_.store(true);

    worker_ = std::thread(&IoEngine::worker_entry, this, disk, config);
    return true;
}

void IoEngine::pause() {
    if (active_.load()) {
        paused_.store(true);
        metrics_.set_state(EngineState::Paused, "Pausado");
    }
}

void IoEngine::resume() {
    if (active_.load()) {
        paused_.store(false);
        metrics_.set_state(EngineState::Running, "");
    }
}

void IoEngine::stop() {
    stop_req_.store(true);
    paused_.store(false);
    if (worker_.joinable()) {
        worker_.join();
    }
    active_.store(false);
}

void IoEngine::worker_entry(DiskInfo disk, TestConfig config) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);

    LARGE_INTEGER freq{}, t0{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    // Clamp LBA range
    uint64_t end_lba = config.end_lba;
    if (end_lba == 0 || end_lba > disk.total_lbas) {
        end_lba = disk.total_lbas;
    }
    uint64_t start_lba = std::min(config.start_lba, end_lba > 0 ? end_lba - 1 : 0);
    config.start_lba = start_lba;
    config.end_lba   = end_lba;

    const bool is_partial_retest = (config.mode == TestMode::RangeRetest);
    const bool is_linear = (config.mode != TestMode::RandomReadFTL && config.mode != TestMode::SafeMixedTempFile);
    // Match PC-3000 DiskAnalyzer 1:1 block granularity (128 KB default / selected block size, min 128 KB)
    const uint64_t stream_bytes = std::max<uint64_t>(128ULL * 1024, static_cast<uint64_t>(config.block_size_kb) * 1024ULL);

    metrics_.reset(disk.total_lbas, start_lba, end_lba, disk.sector_size, 1, is_partial_retest, stream_bytes, is_linear);
    metrics_.set_state(EngineState::Running, test_mode_label(config.mode));

    IoRunContext ctx;
    ctx.disk            = disk;
    ctx.config          = config;
    ctx.metrics         = &metrics_;
    ctx.safety          = &safety_;
    ctx.stop_flag       = &stop_req_;
    ctx.pause_flag      = &paused_;
    ctx.qpc_inv_freq_ms = 1000.0 / static_cast<double>(freq.QuadPart);
    ctx.start_qpc       = t0.QuadPart;

    switch (config.mode) {
        case TestMode::SequentialRead:
        case TestMode::RangeRetest:
            modes::run_sequential_read(ctx, 1);
            break;
        case TestMode::RandomReadFTL:
            modes::run_random_read_ftl(ctx);
            break;
        case TestMode::SafeMixedTempFile:
            modes::run_safe_mixed_temp_file(ctx);
            break;
        case TestMode::FullBenchCycle:
            modes::run_full_bench_cycle(ctx);
            break;
        case TestMode::SlcTransitionWrite:
            modes::run_slc_transition_write(ctx);
            break;
    }

    metrics_.flush_slice(ctx.elapsed_sec());
    active_.store(false);
    paused_.store(false);
}

} // namespace md
