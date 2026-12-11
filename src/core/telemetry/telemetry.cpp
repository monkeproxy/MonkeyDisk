#include "core/telemetry/telemetry.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>
#include <ntddscsi.h>
#include <nvme.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace md {

namespace {

uint64_t read_u128_low64(const uint8_t bytes[16]) {
    uint64_t val = 0;
    std::memcpy(&val, bytes, sizeof(uint64_t));
    return val;
}

uint64_t read_le48(const uint8_t bytes[6]) {
    uint64_t val = 0;
    for (int i = 5; i >= 0; --i) {
        val = (val << 8) | bytes[i];
    }
    return val;
}

const char* ata_smart_attr_name(uint8_t id) {
    switch (id) {
        case 0x01: return "Raw Read Error Rate";
        case 0x05: return "Reallocated Sectors Count";
        case 0x09: return "Power-On Hours";
        case 0x0C: return "Power Cycle Count";
        case 0xA0: return "Uncorrectable Sector Count";
        case 0xA1: return "Valid Spare Blocks";
        case 0xA3: return "Initial Invalid Blocks";
        case 0xA4: return "Total Erase Count";
        case 0xA5: return "Max Erase Count";
        case 0xA6: return "Min Erase Count";
        case 0xA7: return "Average Erase Count";
        case 0xA9: return "Remaining Lifetime Percentage";
        case 0xAA: return "Available Reserved Space";
        case 0xAB: return "SSD Program Fail Count";
        case 0xAC: return "SSD Erase Fail Count";
        case 0xAD: return "SSD Wear Leveling Count";
        case 0xAE: return "Unexpected Power Loss Count";
        case 0xAF: return "Power Loss Protection Failure";
        case 0xB1: return "Wear Leveling Count / Delta";
        case 0xB5: return "Program Fail Count Total";
        case 0xB6: return "Erase Fail Count Total";
        case 0xB7: return "SATA Downshift Error Count";
        case 0xB8: return "End-to-End Error";
        case 0xBB: return "Reported Uncorrectable Errors";
        case 0xBC: return "Command Timeout";
        case 0xBE: return "Airflow / SSD Temperature";
        case 0xC0: return "Unsafe Shutdown Count";
        case 0xC2: return "Temperature";
        case 0xC3: return "Hardware ECC Recovered";
        case 0xC4: return "Reallocation Event Count";
        case 0xC5: return "Current Pending Sector Count";
        case 0xC6: return "Offline Uncorrectable";
        case 0xC7: return "UltraDMA CRC Error Count";
        case 0xCA: return "Percent Lifetime Used";
        case 0xE6: return "Drive Life Protection Status";
        case 0xE7: return "SSD Life Left";
        case 0xE8: return "Available Reserved Space";
        case 0xE9: return "Media Wearout Indicator / NAND Writes";
        case 0xEA: return "Average/Max Erase Count";
        case 0xF1: return "Total LBAs Written (Host)";
        case 0xF2: return "Total LBAs Read (Host)";
        case 0xF5: return "Remaining Drive Life";
        case 0xF9: return "Total NAND Writes (GiB)";
        default:   return "Atributo Específico do Fabricante";
    }
}

bool query_nvme_health(HANDLE h, TelemetrySnapshot& out, bool fetch_identify) {
    constexpr size_t kLogLen = 512;
    const size_t q_off = FIELD_OFFSET(STORAGE_PROPERTY_QUERY, AdditionalParameters);
    const size_t buf_size = std::max(q_off, offsetof(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData))
                          + sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA) + kLogLen + 128;
    std::vector<uint8_t> raw(buf_size, 0);

    auto* q = reinterpret_cast<STORAGE_PROPERTY_QUERY*>(raw.data());
    q->PropertyId = StorageDeviceProtocolSpecificProperty;
    q->QueryType  = PropertyStandardQuery;

    auto* proto = reinterpret_cast<STORAGE_PROTOCOL_SPECIFIC_DATA*>(q->AdditionalParameters);
    proto->ProtocolType = ProtocolTypeNvme;
    proto->DataType     = NVMeDataTypeLogPage;
    proto->ProtocolDataRequestValue = NVME_LOG_PAGE_HEALTH_INFO; // 0x02
    proto->ProtocolDataRequestSubValue = 0;
    proto->ProtocolDataOffset = sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA);
    proto->ProtocolDataLength = kLogLen;

    DWORD ret = 0;
    if (!DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY,
                         raw.data(), static_cast<DWORD>(raw.size()),
                         raw.data(), static_cast<DWORD>(raw.size()),
                         &ret, nullptr)) {
        return false;
    }

    const auto* desc = reinterpret_cast<const STORAGE_PROTOCOL_DATA_DESCRIPTOR*>(raw.data());
    if (desc->ProtocolSpecificData.ProtocolDataLength < sizeof(NVME_HEALTH_INFO_LOG)) {
        return false;
    }
    const size_t payload_pos = offsetof(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData)
                             + desc->ProtocolSpecificData.ProtocolDataOffset;
    if (payload_pos + sizeof(NVME_HEALTH_INFO_LOG) > raw.size()) {
        return false;
    }

    const auto* health = reinterpret_cast<const NVME_HEALTH_INFO_LOG*>(raw.data() + payload_pos);

    out.available = true;
    out.is_nvme_native = true;
    out.source_protocol = "NVMe Health Log (Nativo)";
    out.nvme_critical_warning = health->CriticalWarning.AsUchar;

    uint16_t temp_k = static_cast<uint16_t>(health->Temperature[0]) |
                      (static_cast<uint16_t>(health->Temperature[1]) << 8);
    if (temp_k > 200 && temp_k < 450) {
        out.has_temperature = true;
        out.temperature_c = static_cast<int>(temp_k) - 273;
    }

    out.has_available_spare = true;
    out.available_spare_percent = static_cast<int>(health->AvailableSpare);

    out.has_health_percent = true;
    int used = static_cast<int>(health->PercentageUsed);
    out.health_percent = std::clamp(100 - used, 0, 100);

    uint64_t units_read    = read_u128_low64(health->DataUnitRead);
    uint64_t units_written = read_u128_low64(health->DataUnitWritten);
    // NVMe spec: 1 Data Unit = 1000 * 512 bytes = 512,000 bytes
    out.has_total_read = true;
    out.total_read_gb = (static_cast<double>(units_read) * 512000.0) / (1024.0 * 1024.0 * 1024.0);
    out.has_total_written = true;
    out.total_written_gb = (static_cast<double>(units_written) * 512000.0) / (1024.0 * 1024.0 * 1024.0);

    out.has_power_cycles = true;
    out.power_cycles = read_u128_low64(health->PowerCycle);

    out.has_power_on_hours = true;
    out.power_on_hours = read_u128_low64(health->PowerOnHours);

    out.unsafe_shutdowns = read_u128_low64(health->UnsafeShutdowns);
    out.media_errors     = read_u128_low64(health->MediaErrors);

    // Populate clean attribute list for S.M.A.R.T. inspector modal
    auto push = [&](uint8_t id, const char* name, uint64_t raw_v, bool crit = false) {
        SmartAttribute a;
        a.id = id;
        a.name = name;
        a.current = 100;
        a.worst = 100;
        a.threshold = 0;
        a.raw_value = raw_v;
        a.critical = crit;
        out.attributes.push_back(std::move(a));
    };
    push(0x01, "Critical Warning (Flags)", out.nvme_critical_warning, out.nvme_critical_warning != 0);
    push(0x02, "Temperatura Composta (°C)", static_cast<uint64_t>(std::max(0, out.temperature_c)), out.temperature_c >= 75);
    push(0x03, "Available Spare (%)", static_cast<uint64_t>(out.available_spare_percent), out.available_spare_percent <= health->AvailableSpareThreshold);
    push(0x04, "Available Spare Threshold (%)", static_cast<uint64_t>(health->AvailableSpareThreshold));
    push(0x05, "Percentage Used (%)", static_cast<uint64_t>(health->PercentageUsed), health->PercentageUsed >= 90);
    push(0x06, "Data Units Read (512KB units)", units_read);
    push(0x07, "Data Units Written (512KB units)", units_written);
    push(0x08, "Host Read Commands", read_u128_low64(health->HostReadCommands));
    push(0x09, "Host Write Commands", read_u128_low64(health->HostWrittenCommands));
    push(0x0A, "Controller Busy Time (min)", read_u128_low64(health->ControllerBusyTime));
    push(0x0B, "Power Cycles", out.power_cycles);
    push(0x0C, "Power-On Hours", out.power_on_hours);
    push(0x0D, "Unsafe Shutdowns", out.unsafe_shutdowns);
    push(0x0E, "Media and Data Integrity Errors", out.media_errors, out.media_errors > 0);
    push(0x0F, "Error Information Log Entries", read_u128_low64(health->ErrorInfoLogEntryCount));

    // Only query heavy 4KB NVMe Identify Controller once per disk selection (it never changes!)
    if (fetch_identify) {
        constexpr size_t kIdLen = 4096;
        const size_t id_buf_size = std::max(q_off, offsetof(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData))
                                 + sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA) + kIdLen + 128;
        std::vector<uint8_t> id_raw(id_buf_size, 0);
        auto* idq = reinterpret_cast<STORAGE_PROPERTY_QUERY*>(id_raw.data());
        idq->PropertyId = StorageDeviceProtocolSpecificProperty;
        idq->QueryType  = PropertyStandardQuery;
        auto* idp = reinterpret_cast<STORAGE_PROTOCOL_SPECIFIC_DATA*>(idq->AdditionalParameters);
        idp->ProtocolType = ProtocolTypeNvme;
        idp->DataType     = NVMeDataTypeIdentify;
        idp->ProtocolDataRequestValue = 1; // Controller
        idp->ProtocolDataOffset = sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA);
        idp->ProtocolDataLength = kIdLen;

        DWORD id_ret = 0;
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY,
                            id_raw.data(), static_cast<DWORD>(id_raw.size()),
                            id_raw.data(), static_cast<DWORD>(id_raw.size()),
                            &id_ret, nullptr)) {
            const auto* id_desc = reinterpret_cast<const STORAGE_PROTOCOL_DATA_DESCRIPTOR*>(id_raw.data());
            const size_t id_pos = offsetof(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData)
                                + id_desc->ProtocolSpecificData.ProtocolDataOffset;
            if (id_desc->ProtocolSpecificData.ProtocolDataLength >= 80 && id_pos + 80 <= id_raw.size()) {
                const uint8_t* id = id_raw.data() + id_pos;
                uint16_t vid = static_cast<uint16_t>(id[0]) | (static_cast<uint16_t>(id[1]) << 8);
                uint16_t ssvid = static_cast<uint16_t>(id[2]) | (static_cast<uint16_t>(id[3]) << 8);
                std::string sn(reinterpret_cast<const char*>(id + 4), 20);
                std::string mn(reinterpret_cast<const char*>(id + 24), 40);
                std::string fr(reinterpret_cast<const char*>(id + 64), 8);
                uint8_t mdts = id[77];
                char summary[512];
                snprintf(summary, sizeof(summary),
                         "PCI VID: 0x%04X | SSVID: 0x%04X\nModelo: %.40s\nSerial: %.20s\nFirmware: %.8s\nMDTS: %u",
                         vid, ssvid, mn.c_str(), sn.c_str(), fr.c_str(), static_cast<unsigned>(mdts));
                out.identify_summary = summary;
            }
        }
    }

    return true;
}

void parse_ata_smart_sector(const uint8_t sector[512], TelemetrySnapshot& out, const char* protocol_label) {
    out.available = true;
    out.is_nvme_native = false;
    out.source_protocol = protocol_label;

    bool found_temp_c2 = false;
    int life_e7 = -1;
    int life_a9 = -1;
    int life_e9 = -1;
    int life_wear_fallback = -1;
    int wear_used_ca = -1;

    // Pre-scan attribute IDs to identify Silicon Motion / Phison SATA SMART layouts
    // (which report 0xF1 Host Writes and 0xF2 Host Reads in 32 MiB units, not 1 GiB).
    bool has_smi_phison_layout = false;
    for (int i = 0; i < 30; ++i) {
        uint8_t id = sector[2 + i * 12];
        if (id == 0xA9 || id == 0xF5 || id == 0xA4 || id == 0xA7) {
            has_smi_phison_layout = true;
            break;
        }
    }

    for (int i = 0; i < 30; ++i) {
        const uint8_t* entry = sector + 2 + i * 12;
        uint8_t id = entry[0];
        if (id == 0) continue;

        SmartAttribute a;
        a.id = id;
        a.name = ata_smart_attr_name(id);
        a.current = entry[3];
        a.worst   = entry[4];
        a.raw_value = read_le48(entry + 5);

        // Flag critical error counters
        if ((id == 0x05 || id == 0xC5 || id == 0xC6 || id == 0xBB || id == 0xAB || id == 0xAC) && a.raw_value > 0) {
            a.critical = true;
            out.media_errors += a.raw_value;
        }
        if (id == 0xC7 && a.raw_value > 0) {
            a.critical = true; // Interface CRC error
        }

        // Extract main sidebar metrics
        if (id == 0x09) {
            out.has_power_on_hours = true;
            out.power_on_hours = a.raw_value & 0xFFFFFFFFULL;
        } else if (id == 0x0C) {
            out.has_power_cycles = true;
            out.power_cycles = a.raw_value & 0xFFFFFFFFULL;
        } else if (id == 0xC2 || (id == 0xBE && !found_temp_c2)) {
            int tc = static_cast<int>(a.raw_value & 0xFF);
            if (tc > 0 && tc < 120) {
                out.has_temperature = true;
                out.temperature_c = tc;
                if (id == 0xC2) found_temp_c2 = true;
            }
        } else if (id == 0xAE || id == 0xC0) {
            out.unsafe_shutdowns = a.raw_value & 0xFFFFFFFFULL;
        } else if (id == 0xAA || id == 0xE8) {
            if (!out.has_available_spare && a.current > 0 && a.current <= 100) {
                out.has_available_spare = true;
                out.available_spare_percent = a.current;
            }
        } else if (id == 0xCA) {
            if (a.raw_value <= 100) wear_used_ca = static_cast<int>(a.raw_value);
            else if (a.current <= 100) wear_used_ca = 100 - static_cast<int>(a.current);
        } else if (id == 0xE7) {
            if (a.current <= 100) life_e7 = a.current;
            else if (a.raw_value <= 100) life_e7 = static_cast<int>(a.raw_value);
        } else if (id == 0xA9) {
            // Silicon Motion / Realtek / Phison: many firmwares keep Current=100 while RAW holds the real % (e.g. 95)
            if (a.raw_value > 0 && a.raw_value <= 100) life_a9 = static_cast<int>(a.raw_value);
            else if (a.current > 0 && a.current <= 100) life_a9 = a.current;
            else if (a.current == 0 && a.raw_value == 0) life_a9 = 0;
        } else if (id == 0xE9) {
            if (a.current > 0 && a.current <= 100) life_e9 = a.current;
        } else if (id == 0xB1 || id == 0xAD || id == 0xF5) {
            // Samsung 0xB1, Phison/WD 0xAD, SanDisk/WD 0xF5
            if (life_wear_fallback < 0 && a.current > 0 && a.current <= 100) {
                life_wear_fallback = a.current;
            }
        } else if (id == 0xF1) {
            out.has_total_written = true;
            if (a.raw_value > 100000000ULL) {
                out.total_written_gb = (static_cast<double>(a.raw_value) * 512.0) / (1024.0 * 1024.0 * 1024.0);
            } else if (has_smi_phison_layout) {
                // 1 unit = 32 MiB -> 32 units = 1 GiB
                out.total_written_gb = static_cast<double>(a.raw_value) / 32.0;
            } else {
                out.total_written_gb = static_cast<double>(a.raw_value);
            }
        } else if (id == 0xF2) {
            out.has_total_read = true;
            if (a.raw_value > 100000000ULL) {
                out.total_read_gb = (static_cast<double>(a.raw_value) * 512.0) / (1024.0 * 1024.0 * 1024.0);
            } else if (has_smi_phison_layout) {
                // 1 unit = 32 MiB -> 32 units = 1 GiB
                out.total_read_gb = static_cast<double>(a.raw_value) / 32.0;
            } else {
                out.total_read_gb = static_cast<double>(a.raw_value);
            }
        }

        out.attributes.push_back(std::move(a));
    }

    if (wear_used_ca >= 0) {
        out.has_health_percent = true;
        out.health_percent = std::clamp(100 - wear_used_ca, 0, 100);
    } else if (life_e7 >= 0) {
        out.has_health_percent = true;
        out.health_percent = std::clamp(life_e7, 0, 100);
    } else if (life_a9 >= 0) {
        out.has_health_percent = true;
        out.health_percent = std::clamp(life_a9, 0, 100);
    } else if (life_e9 >= 0) {
        out.has_health_percent = true;
        out.health_percent = std::clamp(life_e9, 0, 100);
    } else if (life_wear_fallback >= 0) {
        out.has_health_percent = true;
        out.health_percent = std::clamp(life_wear_fallback, 0, 100);
    }
}

bool query_ata_smart_via_ioctl(HANDLE h, int disk_number, TelemetrySnapshot& out) {
    // 1. Try IOCTL_ATA_PASS_THROUGH
    struct AtaBuf {
        ATA_PASS_THROUGH_EX header;
        uint8_t data[512];
    };
    AtaBuf buf{};
    buf.header.Length = sizeof(ATA_PASS_THROUGH_EX);
    buf.header.AtaFlags = ATA_FLAGS_DATA_IN;
    buf.header.DataTransferLength = 512;
    buf.header.TimeOutValue = 5;
    buf.header.DataBufferOffset = offsetof(AtaBuf, data);
    buf.header.CurrentTaskFile[0] = 0xD0; // READ DATA
    buf.header.CurrentTaskFile[3] = 0x4F; // SMART Cyl Low
    buf.header.CurrentTaskFile[4] = 0xC2; // SMART Cyl High
    buf.header.CurrentTaskFile[6] = 0xB0; // SMART Command

    DWORD ret = 0;
    if (DeviceIoControl(h, IOCTL_ATA_PASS_THROUGH, &buf, sizeof(buf), &buf, sizeof(buf), &ret, nullptr)) {
        // Basic validity check: at least one non-zero attribute ID
        bool any_attr = false;
        for (int i = 0; i < 30; ++i) {
            if (buf.data[2 + i * 12] != 0) { any_attr = true; break; }
        }
        if (any_attr) {
            parse_ata_smart_sector(buf.data, out, "ATA Pass-Through S.M.A.R.T.");
            return true;
        }
    }

    // 2. Fallback: SMART_RCV_DRIVE_DATA
    SENDCMDINPARAMS in_params{};
    in_params.cBufferSize = 512;
    in_params.irDriveRegs.bFeaturesReg = READ_ATTRIBUTES;
    in_params.irDriveRegs.bSectorCountReg = 1;
    in_params.irDriveRegs.bSectorNumberReg = 1;
    in_params.irDriveRegs.bCylLowReg = SMART_CYL_LOW;
    in_params.irDriveRegs.bCylHighReg = SMART_CYL_HI;
    in_params.irDriveRegs.bDriveHeadReg = 0xA0 | ((disk_number & 1) << 4);
    in_params.irDriveRegs.bCommandReg = SMART_CMD;
    in_params.bDriveNumber = static_cast<BYTE>(disk_number);

    uint8_t out_buf[sizeof(SENDCMDOUTPARAMS) + 512] = {};
    if (DeviceIoControl(h, SMART_RCV_DRIVE_DATA, &in_params, sizeof(in_params),
                        out_buf, sizeof(out_buf), &ret, nullptr)) {
        const auto* outp = reinterpret_cast<const SENDCMDOUTPARAMS*>(out_buf);
        bool any_attr = false;
        for (int i = 0; i < 30; ++i) {
            if (outp->bBuffer[2 + i * 12] != 0) { any_attr = true; break; }
        }
        if (any_attr) {
            parse_ata_smart_sector(outp->bBuffer, out, "SMART_RCV_DRIVE_DATA (ATA)");
            return true;
        }
    }

    // 3. Fallback: SAT-16 via IOCTL_SCSI_PASS_THROUGH (for USB-SATA bridges!)
    struct ScsiSatBuf {
        SCSI_PASS_THROUGH spt;
        uint8_t sense[32];
        uint8_t data[512];
    };
    ScsiSatBuf sbuf{};
    sbuf.spt.Length = sizeof(SCSI_PASS_THROUGH);
    sbuf.spt.CdbLength = 16;
    sbuf.spt.SenseInfoLength = sizeof(sbuf.sense);
    sbuf.spt.DataIn = SCSI_IOCTL_DATA_IN;
    sbuf.spt.DataTransferLength = 512;
    sbuf.spt.TimeOutValue = 5;
    sbuf.spt.DataBufferOffset = offsetof(ScsiSatBuf, data);
    sbuf.spt.SenseInfoOffset = offsetof(ScsiSatBuf, sense);
    // SAT ATA PASS-THROUGH (16): opcode 0x85
    sbuf.spt.Cdb[0]  = 0x85;
    sbuf.spt.Cdb[1]  = (4 << 1); // PIO Data-In
    sbuf.spt.Cdb[2]  = 0x0E;     // T_DIR=1 (from dev), BYT_BLOK=1, T_LENGTH=2 (sector count)
    sbuf.spt.Cdb[4]  = 0xD0;     // Features: SMART READ DATA
    sbuf.spt.Cdb[6]  = 0x01;     // Sector count = 1
    sbuf.spt.Cdb[10] = 0x4F;     // LBA Mid
    sbuf.spt.Cdb[12] = 0xC2;     // LBA High
    sbuf.spt.Cdb[14] = 0xB0;     // Command: SMART

    if (DeviceIoControl(h, IOCTL_SCSI_PASS_THROUGH, &sbuf, sizeof(sbuf), &sbuf, sizeof(sbuf), &ret, nullptr)) {
        bool any_attr = false;
        for (int i = 0; i < 30; ++i) {
            if (sbuf.data[2 + i * 12] != 0) { any_attr = true; break; }
        }
        if (any_attr) {
            parse_ata_smart_sector(sbuf.data, out, "SAT Pass-Through (USB-SATA)");
            return true;
        }
    }

    return false;
}

} // namespace

TelemetryService::TelemetryService() {
    running_.store(true);
    worker_ = std::thread(&TelemetryService::worker_loop, this);
}

TelemetryService::~TelemetryService() {
    running_.store(false);
    if (worker_.joinable()) worker_.join();
}

void TelemetryService::set_target_disk(const DiskInfo& disk) {
    {
        std::lock_guard<std::mutex> lk(mtx_);
        bool same_disk = has_target_ &&
                         target_disk_.disk_number == disk.disk_number &&
                         target_disk_.serial == disk.serial;
        target_disk_ = disk;
        has_target_ = true;
        if (!same_disk) {
            latest_ = TelemetrySnapshot{};
            need_identify_ = true;
            cached_identify_summary_.clear();
            tracked_min_temp_ = 999;
            tracked_max_temp_ = -999;
            tracked_load_samples_ = 0;
        }
    }
    refresh_now_.store(true);
}

void TelemetryService::clear_target() {
    std::lock_guard<std::mutex> lk(mtx_);
    has_target_ = false;
    need_identify_ = true;
    cached_identify_summary_.clear();
    latest_ = TelemetrySnapshot{};
    tracked_min_temp_ = 999;
    tracked_max_temp_ = -999;
    tracked_load_samples_ = 0;
}

void TelemetryService::set_under_load(bool under_load) {
    bool prev = under_load_.exchange(under_load);
    // Right when a scan finishes/pauses/stops, immediately capture the fresh post-load temperature & SMART!
    if (prev && !under_load) {
        refresh_now_.store(true);
    }
}

void TelemetryService::set_pause_during_scan(bool pause) {
    pause_during_scan_.store(pause);
}

void TelemetryService::request_refresh() {
    refresh_now_.store(true);
}

TelemetrySnapshot TelemetryService::snapshot() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return latest_;
}

TelemetrySnapshot TelemetryService::query_once(const DiskInfo& disk, bool fetch_identify) {
    TelemetrySnapshot out;
    wchar_t wpath[64];
    swprintf(wpath, 64, L"\\\\.\\PhysicalDrive%d", disk.disk_number);

    HANDLE h = CreateFileW(wpath, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        h = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    }
    if (h == INVALID_HANDLE_VALUE) {
        out.source_protocol = "Sem acesso (execute como Administrador)";
        out.last_error = "Falha ao abrir dispositivo para telemetria";
        return out;
    }

    bool ok = false;
    if (is_nvme_like(disk.interface_kind)) {
        ok = query_nvme_health(h, out, fetch_identify);
        if (!ok) ok = query_ata_smart_via_ioctl(h, disk.disk_number, out);
    } else {
        ok = query_ata_smart_via_ioctl(h, disk.disk_number, out);
        if (!ok) ok = query_nvme_health(h, out, fetch_identify);
    }

    if (!ok) {
        out.source_protocol = "Telemetria não suportada / bloqueada pela ponte";
        out.temp_status = TempSensorStatus::Absent;
    }

    CloseHandle(h);
    return out;
}

void TelemetryService::worker_loop() {
    using namespace std::chrono;
    auto last_poll = steady_clock::now() - seconds(10);

    while (running_.load()) {
        const bool loading = under_load_.load();
        const bool paused_for_scan = loading && pause_during_scan_.load();
        const bool manual_req = refresh_now_.exchange(false);

        auto now = steady_clock::now();
        // Idle: poll every 3s; Under load (when pause is OFF): live 2s interval (light 512B Health/SMART only, no Identify!)
        // Under load (when pause is ON): ZERO Admin commands during scan.
        auto interval = loading ? seconds(2) : seconds(3);
        bool do_poll = manual_req || (!paused_for_scan && (now - last_poll >= interval));

        if (do_poll) {
            DiskInfo disk_copy;
            bool active = false;
            bool fetch_id = false;
            {
                std::lock_guard<std::mutex> lk(mtx_);
                active = has_target_;
                disk_copy = target_disk_;
                fetch_id = need_identify_;
            }

            if (active) {
                TelemetrySnapshot snap = query_once(disk_copy, fetch_id);

                std::lock_guard<std::mutex> lk(mtx_);
                if (has_target_ && target_disk_.disk_number == disk_copy.disk_number) {
                    if (fetch_id && !snap.identify_summary.empty()) {
                        cached_identify_summary_ = snap.identify_summary;
                        need_identify_ = false;
                    } else if (!cached_identify_summary_.empty()) {
                        snap.identify_summary = cached_identify_summary_;
                    }

                    if (!snap.has_temperature) {
                        snap.temp_status = TempSensorStatus::Absent;
                    } else {
                        if (snap.temperature_c < tracked_min_temp_) tracked_min_temp_ = snap.temperature_c;
                        if (snap.temperature_c > tracked_max_temp_) tracked_max_temp_ = snap.temperature_c;
                        if (loading || manual_req) tracked_load_samples_++;

                        snap.temp_min_observed_c = tracked_min_temp_;
                        snap.temp_max_observed_c = tracked_max_temp_;
                        snap.temp_samples_under_load = tracked_load_samples_;

                        if (tracked_max_temp_ > tracked_min_temp_) {
                            snap.temp_status = TempSensorStatus::RealVarying;
                        } else if (tracked_load_samples_ >= 6) {
                            snap.temp_status = TempSensorStatus::PossiblyFixed;
                        } else {
                            snap.temp_status = TempSensorStatus::WaitingLoad;
                        }
                    }
                    latest_ = std::move(snap);
                }
            }
            last_poll = steady_clock::now();
        }

        std::this_thread::sleep_for(milliseconds(120));
    }
}

} // namespace md
