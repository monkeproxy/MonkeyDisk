#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <array>

namespace md {

enum class InterfaceKind : uint8_t {
    Unknown = 0,
    SATA,
    NVMe,
    USB_SATA,
    USB_NVMe,
    USB_Generic,
    SAS_SCSI,
    Virtual
};

inline const char* interface_kind_label(InterfaceKind k) {
    switch (k) {
        case InterfaceKind::SATA:        return "SATA";
        case InterfaceKind::NVMe:        return "NVMe";
        case InterfaceKind::USB_SATA:    return "SATA via USB";
        case InterfaceKind::USB_NVMe:    return "NVMe via USB";
        case InterfaceKind::USB_Generic: return "USB";
        case InterfaceKind::SAS_SCSI:    return "SAS/SCSI";
        case InterfaceKind::Virtual:     return "Virtual";
        default:                         return "Desconhecido";
    }
}

inline bool is_usb_interface(InterfaceKind k) {
    return k == InterfaceKind::USB_SATA ||
           k == InterfaceKind::USB_NVMe ||
           k == InterfaceKind::USB_Generic;
}

inline bool is_nvme_like(InterfaceKind k) {
    return k == InterfaceKind::NVMe || k == InterfaceKind::USB_NVMe;
}

struct VolumeInfo {
    std::string letter;         // e.g. "C:"
    std::string label;
    std::string fs_type;        // e.g. "NTFS"
    uint64_t start_offset = 0;  // Starting byte offset on physical disk
    uint64_t total_bytes  = 0;
    uint64_t free_bytes   = 0;
};

struct PartitionInfo {
    uint32_t number       = 0;
    uint64_t start_offset = 0;
    uint64_t length_bytes = 0;
    std::string type_label;     // e.g. "Sistema EFI", "MSR", "Dados", "Recuperação", "Linux"
    std::string letter;         // e.g. "C:" (empty if unmounted/system)
    std::string label;          // Volume label if mounted
    std::string fs_type;        // e.g. "NTFS", "FAT32", "exFAT"
    bool has_space        = false;
    uint64_t total_bytes  = 0;
    uint64_t free_bytes   = 0;
};

struct DiskInfo {
    int disk_number = -1;       // PhysicalDriveN
    std::string device_path;    // \\.\PhysicalDriveN
    std::string model;
    std::string serial;
    std::string firmware;

    InterfaceKind interface_kind = InterfaceKind::Unknown;
    std::string bus_detail;     // e.g. "PCIe NVMe" or "USB 3.x Bridge"
    bool is_ssd_likely = true;
    bool is_removable  = false;

    uint64_t total_bytes   = 0;
    uint32_t sector_size   = 512;
    uint64_t total_lbas    = 0;

    // Partition / volume aggregation
    std::string partition_style; // "GPT", "MBR", "RAW"
    std::vector<PartitionInfo> partitions;
    std::vector<VolumeInfo> volumes;
    bool has_partitions    = false;
    uint64_t vol_total_bytes = 0;
    uint64_t vol_used_bytes  = 0;
    uint64_t vol_free_bytes  = 0;

    // Hard safety flags (permanent locks)
    bool is_os_disk        = false; // Houses running Windows (C:\Windows)
    bool is_winpe_ramdisk  = false; // Houses X: WinPE RAMDisk
    bool is_self_boot_disk = false; // Houses MonkeyDisk.exe (protects portable USB boot stick!)

    bool is_permanently_protected() const {
        return is_os_disk || is_winpe_ramdisk || is_self_boot_disk;
    }

    std::string volumes_summary() const {
        if (volumes.empty()) return "Sem partição / RAW";
        std::string out;
        for (size_t i = 0; i < volumes.size(); ++i) {
            if (i > 0) out += ", ";
            out += volumes[i].letter;
        }
        return out;
    }
};

enum class TempSensorStatus : uint8_t {
    Unknown = 0,
    Absent,
    WaitingLoad,
    RealVarying,
    PossiblyFixed
};

struct SmartAttribute {
    uint8_t id = 0;
    std::string name;
    uint8_t current = 0;
    uint8_t worst   = 0;
    uint8_t threshold = 0;
    uint64_t raw_value = 0;
    bool critical = false;
};

struct TelemetrySnapshot {
    bool available = false;
    bool is_nvme_native = false;
    std::string source_protocol; // "NVMe Health Log", "ATA S.M.A.R.T.", "Indisponível"

    // Core sidebar metrics
    bool has_temperature = false;
    int temperature_c = 0;
    int temp_min_observed_c = 999;
    int temp_max_observed_c = -999;
    int temp_samples_under_load = 0;
    TempSensorStatus temp_status = TempSensorStatus::Unknown;

    bool has_power_on_hours = false;
    uint64_t power_on_hours = 0;

    bool has_power_cycles = false;
    uint64_t power_cycles = 0;

    bool has_total_written = false;
    double total_written_gb = 0.0;

    bool has_total_read = false;
    double total_read_gb = 0.0;

    bool has_health_percent = false;
    int health_percent = 100; // 100 = brand new, 0 = worn out

    bool has_available_spare = false;
    int available_spare_percent = 100;

    uint64_t media_errors = 0;
    uint64_t unsafe_shutdowns = 0;
    uint8_t nvme_critical_warning = 0;

    std::vector<SmartAttribute> attributes;
    std::string identify_summary;
    std::string last_error;
};

// Test modes strictly tailored to modern SATA & NVMe SSDs
enum class TestMode : uint8_t {
    // --- Safe Mode (Read-Only / Non-destructive) ---
    SequentialRead = 0,     // Linear read with TRIM/zero detection
    RandomReadFTL,          // Random/spaced small-block read over real data areas (100% read-only)
    SafeMixedTempFile,      // Read+Write confined strictly inside a temporary file on free space
    RangeRetest,            // Interactive range retest (1 pass, click again to repeat)

    // --- Bench Mode (Destructive — requires unlock + random code) ---
    FullBenchCycle,         // Write (non-compressible LBA pattern) -> Integrity Read -> Optional TRIM
    SlcTransitionWrite      // Continuous write to expose Cache SLC -> Native NAND drop
};

inline bool is_destructive_mode(TestMode m) {
    return m == TestMode::FullBenchCycle || m == TestMode::SlcTransitionWrite;
}

inline const char* test_mode_label(TestMode m) {
    switch (m) {
        case TestMode::SequentialRead:     return "Leitura Sequencial (Filtro TRIM)";
        case TestMode::RandomReadFTL:      return "Leitura Aleatória / FTL";
        case TestMode::SafeMixedTempFile:  return "Teste Misto Seguro (Arquivo Temp.)";
        case TestMode::RangeRetest:        return "Testar Seleção";
        case TestMode::FullBenchCycle:     return "Ciclo Completo (Escrita → Integridade → TRIM)";
        case TestMode::SlcTransitionWrite: return "Transição Cache SLC → NAND Nativa";
        default:                           return "Desconhecido";
    }
}

enum class ChartViewMode : uint8_t {
    Live = 0,       // Unified Real-Time view (Performance Win11 + optional Latency, Jitter & OS Noise layers)
    General         // Classic 0% -> 100% full-disk view (+ overlaid retest passes)
};

// Latency classification for Timing Map (SSD-optimized sub-ms thresholds)
enum class LatencyBucket : uint8_t {
    Untested = 0,
    ZeroedTrim,     // Block was all 0x00 or 0xFF (likely TRIM / unmapped)
    Optimal,        // Dark green: < t_optimal_ms
    Good,           // Light green: < t_good_ms
    MildDelay,      // Yellow: < t_mild_ms
    ModerateDelay,  // Orange: < t_moderate_ms
    SevereSlowdown, // Purple: >= t_moderate_ms
    Error           // Red: I/O error or integrity mismatch
};

struct LatencyThresholds {
    double optimal_ms  = 0.5;   // NVMe default: 0.5ms | SATA default: 1.0ms
    double good_ms     = 2.0;   // NVMe default: 2.0ms | SATA default: 3.0ms
    double mild_ms     = 5.0;   // NVMe default: 5.0ms | SATA default: 8.0ms
    double moderate_ms = 20.0;  // NVMe/SATA: 20.0ms (> 20ms = Purple)

    static LatencyThresholds for_interface(InterfaceKind k) {
        LatencyThresholds t;
        if (is_nvme_like(k) && !is_usb_interface(k)) {
            t.optimal_ms  = 0.5;
            t.good_ms     = 2.0;
            t.mild_ms     = 5.0;
            t.moderate_ms = 20.0;
        } else {
            // SATA or USB bridge
            t.optimal_ms  = 1.0;
            t.good_ms     = 3.0;
            t.mild_ms     = 8.0;
            t.moderate_ms = 20.0;
        }
        return t;
    }
};

struct TestConfig {
    TestMode mode = TestMode::SequentialRead;
    uint32_t block_size_kb = 128;   // 4, 64, 128, 256, 512, 1024 KB
    uint32_t queue_depth   = 1;     // 1, 2, 4, 8, 16
    uint64_t start_lba     = 0;
    uint64_t end_lba       = 0;     // 0 = full disk
    bool detect_trim_zeros = true;
    bool trim_after_bench  = true;  // Send TRIM at end of FullBenchCycle
    double slc_test_limit_gb = 64.0; // Max GB to write in SlcTransitionWrite (0 = full disk)
    std::string safe_temp_volume;   // e.g. "D:" for SafeMixedTempFile
    uint32_t safe_temp_size_mb = 512;
};

enum class EngineState : uint8_t {
    Idle = 0,
    Running,
    Paused,
    Completed,
    Stopped,
    Failed
};

// Helper for human-readable byte sizes
inline std::string format_bytes(uint64_t bytes) {
    char buf[64];
    const double kb = 1024.0;
    const double mb = kb * 1024.0;
    const double gb = mb * 1024.0;
    const double tb = gb * 1024.0;
    if (bytes >= static_cast<uint64_t>(tb))
        snprintf(buf, sizeof(buf), "%.2f TB", bytes / tb);
    else if (bytes >= static_cast<uint64_t>(gb))
        snprintf(buf, sizeof(buf), "%.1f GB", bytes / gb);
    else if (bytes >= static_cast<uint64_t>(mb))
        snprintf(buf, sizeof(buf), "%.1f MB", bytes / mb);
    else
        snprintf(buf, sizeof(buf), "%llu KB", static_cast<unsigned long long>(bytes / 1024));
    return buf;
}

inline std::string format_speed(double mb_per_sec) {
    char buf[64];
    if (mb_per_sec >= 1000.0)
        snprintf(buf, sizeof(buf), "%.2f GB/s", mb_per_sec / 1000.0);
    else
        snprintf(buf, sizeof(buf), "%.1f MB/s", mb_per_sec);
    return buf;
}

} // namespace md
