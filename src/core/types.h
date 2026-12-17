#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cmath>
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

enum class UsbSpeedClass : uint8_t {
    Unknown = 0,
    Usb11,       // 12 Mbps (Low/Full Speed)
    Usb20,       // 480 Mbps (High Speed)
    Usb32Gen1,   // 5 Gbps (SuperSpeed)
    Usb32Gen2,   // 10 Gbps (SuperSpeedPlus 1x10)
    Usb32Gen2x2  // 20 Gbps (SuperSpeedPlus 2x10)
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

inline std::string format_pt_decimal(double value, int decimals) {
    // Round half away from zero so values like 15.125 (PCIe Gen 6 x2) format cleanly as 15,13
    double factor = std::pow(10.0, decimals);
    double rounded = std::floor(value * factor + 0.5 + 1e-9) / factor;
    char buf[48];
    snprintf(buf, sizeof(buf), "%.*f", decimals, rounded);
    std::string s(buf);
    for (char& c : s) {
        if (c == '.') c = ',';
    }
    return s;
}

inline double pcie_theoretical_gbps(uint8_t gen, uint8_t lanes) {
    if (lanes == 0) return 0.0;
    double per_lane = 0.0;
    switch (gen) {
        case 1: per_lane = 0.25;             break; // 2.5 GT/s, 8b/10b
        case 2: per_lane = 0.50;             break; // 5.0 GT/s, 8b/10b
        case 3: per_lane = 128.0 / 130.0;    break; // 8.0 GT/s, 128b/130b (~0.9846 GB/s)
        case 4: per_lane = 256.0 / 130.0;    break; // 16.0 GT/s, 128b/130b (~1.9692 GB/s)
        case 5: per_lane = 512.0 / 130.0;    break; // 32.0 GT/s, 128b/130b (~3.9385 GB/s)
        case 6: per_lane = 242.0 / 32.0;     break; // 64.0 GT/s, 242B/256B FLIT (7.5625 GB/s)
        default: return 0.0;
    }
    return per_lane * static_cast<double>(lanes);
}

inline std::string format_pcie_link(uint8_t gen, uint8_t lanes) {
    if (gen < 1 || gen > 6) return {};
    std::string out = "Gen " + std::to_string(gen);
    if (lanes > 0) {
        double gbps = pcie_theoretical_gbps(gen, lanes);
        out += " x" + std::to_string(lanes);
        if (gbps > 0.0) {
            out += " (~" + format_pt_decimal(gbps, 2) + " GB/s)";
        }
    }
    return out;
}

inline const char* sata_spec_gen_label(uint8_t gen) {
    switch (gen) {
        case 1:  return "SATA I 1,5 Gb/s";
        case 2:  return "SATA II 3 Gb/s";
        case 3:  return "SATA III 6 Gb/s";
        default: return "";
    }
}

inline const char* sata_link_gen_label(uint8_t gen) {
    switch (gen) {
        case 1:  return "SATA I (1,5 Gb/s)";
        case 2:  return "SATA II (3 Gb/s)";
        case 3:  return "SATA III (6 Gb/s)";
        default: return "";
    }
}

inline const char* sata_approx_mbps_label(uint8_t gen) {
    switch (gen) {
        case 1:  return "1,5 Gb/s (~150 MB/s)";
        case 2:  return "3,0 Gb/s (~300 MB/s)";
        case 3:  return "6,0 Gb/s (~600 MB/s)";
        default: return "";
    }
}

inline const char* usb_speed_label(UsbSpeedClass s) {
    switch (s) {
        case UsbSpeedClass::Usb11:       return "USB 1.1 (12 Mbps)";
        case UsbSpeedClass::Usb20:       return "USB 2.0 (480 Mbps)";
        case UsbSpeedClass::Usb32Gen1:   return "USB 3.2 Gen 1 (5 Gbps)";
        case UsbSpeedClass::Usb32Gen2:   return "USB 3.2 Gen 2 (10 Gbps)";
        case UsbSpeedClass::Usb32Gen2x2: return "USB 3.2 Gen 2x2 (20 Gbps)";
        default:                         return "USB";
    }
}

inline const char* usb_speed_detail_label(UsbSpeedClass s) {
    switch (s) {
        case UsbSpeedClass::Usb11:       return "USB 1.1 (12 Mbps)";
        case UsbSpeedClass::Usb20:       return "USB 2.0 (480 Mbps · ~60 MB/s)";
        case UsbSpeedClass::Usb32Gen1:   return "USB 3.2 Gen 1 (5 Gbps · ~625 MB/s)";
        case UsbSpeedClass::Usb32Gen2:   return "USB 3.2 Gen 2 (10 Gbps · ~1,25 GB/s)";
        case UsbSpeedClass::Usb32Gen2x2: return "USB 3.2 Gen 2x2 (20 Gbps · ~2,5 GB/s)";
        default:                         return "USB (velocidade da porta não reportada)";
    }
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
    std::string bus_detail;     // Fallback / raw bus description
    bool is_ssd_likely = true;
    bool is_removable  = false;

    // Native hardware specification vs active operating interface (user-mode PnP / USB / ATA IDENTIFY)
    uint8_t pcie_max_gen   = 0; // 1..6 (DEVPKEY_PciDevice_MaxLinkSpeed)
    uint8_t pcie_max_lanes = 0; // e.g. 1, 2, 4, 8, 16 (DEVPKEY_PciDevice_MaxLinkWidth)
    uint8_t pcie_cur_gen   = 0; // 1..6 (DEVPKEY_PciDevice_CurrentLinkSpeed)
    uint8_t pcie_cur_lanes = 0; // e.g. 1, 2, 4, 8, 16 (DEVPKEY_PciDevice_CurrentLinkWidth)
    bool    is_usb4_thunderbolt = false; // PCIe tunneling over USB4 Host Router / Thunderbolt

    uint8_t sata_max_gen   = 0; // 1=SATA I, 2=SATA II, 3=SATA III (IDENTIFY Word 76)
    uint8_t sata_cur_gen   = 0; // 1=SATA I, 2=SATA II, 3=SATA III (IDENTIFY Word 77)

    UsbSpeedClass usb_active_speed = UsbSpeedClass::Unknown; // Operating speed on USB hub port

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

    // Show quick PCIe Gen pill strictly for NVMe when max generation was read from the PCIe endpoint
    bool has_nvme_gen_pill() const {
        return interface_kind == InterfaceKind::NVMe &&
               pcie_max_gen >= 1 && pcie_max_gen <= 6;
    }

    std::string nvme_gen_pill_label() const {
        if (!has_nvme_gen_pill()) return {};
        return "Gen " + std::to_string(pcie_max_gen);
    }

    std::string nvme_gen_pill_tooltip() const {
        if (!has_nvme_gen_pill()) return {};
        return "PCIe " + format_pcie_link(pcie_max_gen, pcie_max_lanes) +
               " — geração máxima suportada pelo SSD";
    }

    // Native device capability ("do que o dispositivo é capaz")
    std::string native_spec_summary() const {
        const char* media = is_ssd_likely ? "SSD" : "HD";
        switch (interface_kind) {
            case InterfaceKind::NVMe: {
                std::string out = "SSD NVMe";
                if (pcie_max_gen >= 1 && pcie_max_gen <= 6) {
                    out += " · " + format_pcie_link(pcie_max_gen, pcie_max_lanes);
                }
                return out;
            }
            case InterfaceKind::USB_NVMe:
                return "SSD NVMe";
            case InterfaceKind::SATA:
            case InterfaceKind::USB_SATA: {
                std::string out = std::string(media) + " SATA";
                if (sata_max_gen >= 1 && sata_max_gen <= 3) {
                    out += " · ";
                    out += sata_spec_gen_label(sata_max_gen);
                }
                return out;
            }
            case InterfaceKind::USB_Generic:
                return is_ssd_likely ? "Armazenamento USB" : "HD USB";
            case InterfaceKind::SAS_SCSI:
                return std::string(media) + " SAS/SCSI";
            case InterfaceKind::Virtual:
                return "Disco Virtual";
            default:
                return !bus_detail.empty() ? bus_detail : "N/D";
        }
    }

    std::string native_spec_tooltip() const {
        switch (interface_kind) {
            case InterfaceKind::NVMe:
                if (pcie_max_gen >= 1 && pcie_max_gen <= 6) {
                    return "Capacidade nativa máxima suportada pelo SSD:\nPCIe " +
                           format_pcie_link(pcie_max_gen, pcie_max_lanes) +
                           (is_usb4_thunderbolt
                                ? "\n(Lida diretamente do endpoint PCIe via tunelamento USB4/Thunderbolt)."
                                : "\n(Lida diretamente do endpoint PCIe via driver nativo pci.sys).");
                }
                return "SSD NVMe. A geração e largura de pistas PCIe não foram expostas pelo controlador do sistema.";
            case InterfaceKind::USB_NVMe:
                return "Geração e largura de pistas PCIe estão indisponíveis devido à conexão via adaptador USB tradicional.";
            case InterfaceKind::SATA:
                if (sata_max_gen >= 1 && sata_max_gen <= 3) {
                    return std::string("Capacidade SATA máxima suportada pelo dispositivo: ") +
                           sata_spec_gen_label(sata_max_gen) + " (" + sata_approx_mbps_label(sata_max_gen) +
                           ")\nObtida via comando ATA IDENTIFY DEVICE (Word 76).";
                }
                return "Dispositivo SATA. Não foi possível ler a geração máxima via ATA IDENTIFY DEVICE (Word 76).";
            case InterfaceKind::USB_SATA:
                if (sata_max_gen >= 1 && sata_max_gen <= 3) {
                    return std::string("Capacidade SATA máxima suportada pelo dispositivo: ") +
                           sata_spec_gen_label(sata_max_gen) + " (" + sata_approx_mbps_label(sata_max_gen) +
                           ")\nObtida via passthrough SAT (ATA IDENTIFY DEVICE Word 76).";
                }
                return "Especificações detalhadas (geração SATA máxima) indisponíveis devido à conexão via adaptador USB (passthrough SAT bloqueado pela ponte).";
            case InterfaceKind::USB_Generic:
                return "Dispositivo de armazenamento conectado via USB (sem exposição da especificação interna da mídia).";
            default:
                return "Especificação nativa do dispositivo.";
        }
    }

    // Active operating interface and bandwidth ("como o dispositivo está operando atualmente")
    std::string active_interface_summary() const {
        switch (interface_kind) {
            case InterfaceKind::NVMe: {
                std::string prefix = is_usb4_thunderbolt ? "NVMe via USB4/TB" : "NVMe";
                if (pcie_cur_gen >= 1 && pcie_cur_gen <= 6) {
                    return prefix + " · " + format_pcie_link(pcie_cur_gen, pcie_cur_lanes);
                }
                if (is_usb4_thunderbolt) return "NVMe via USB4/TB";
                return !bus_detail.empty() ? bus_detail : "PCIe NVMe";
            }
            case InterfaceKind::SATA: {
                std::string prefix = "SATA Nativo";
                if (sata_cur_gen >= 1 && sata_cur_gen <= 3) {
                    return prefix + " · " + sata_link_gen_label(sata_cur_gen);
                }
                return prefix;
            }
            case InterfaceKind::USB_NVMe:
                return std::string("NVMe via ") + usb_speed_label(usb_active_speed);
            case InterfaceKind::USB_SATA:
                return std::string("SATA via ") + usb_speed_label(usb_active_speed);
            case InterfaceKind::USB_Generic:
                return usb_speed_label(usb_active_speed);
            case InterfaceKind::SAS_SCSI:
                return !bus_detail.empty() ? bus_detail : "SAS/SCSI";
            case InterfaceKind::Virtual:
                return "Disco Virtual";
            default:
                return !bus_detail.empty() ? bus_detail : "Desconhecido";
        }
    }

    // True when active interface limits the drive below its native specification
    bool is_link_downgraded() const {
        if (interface_kind == InterfaceKind::NVMe) {
            if (pcie_max_gen > 0 && pcie_cur_gen > 0 && pcie_cur_gen < pcie_max_gen) return true;
            if (pcie_max_lanes > 0 && pcie_cur_lanes > 0 && pcie_cur_lanes < pcie_max_lanes) return true;
        } else if (interface_kind == InterfaceKind::SATA) {
            if (sata_max_gen > 0 && sata_cur_gen > 0 && sata_cur_gen < sata_max_gen) return true;
        }
        return false;
    }

    std::string active_interface_tooltip() const {
        switch (interface_kind) {
            case InterfaceKind::NVMe: {
                std::string tip = "Interface atualmente em operação: " + active_interface_summary();
                if (is_usb4_thunderbolt) {
                    tip += "\nConectado via tunelamento PCIe em porta USB4 / Thunderbolt.";
                }
                if (is_link_downgraded()) {
                    tip += "\nAtenção: operando abaixo da especificação nativa do SSD (PCIe " +
                           format_pcie_link(pcie_max_gen, pcie_max_lanes) +
                           ") — verifique o slot M.2/PCIe, adaptador ou configuração da BIOS.";
                }
                return tip;
            }
            case InterfaceKind::SATA: {
                std::string tip = "Interface atualmente em operação: " + active_interface_summary();
                if (sata_cur_gen >= 1 && sata_cur_gen <= 3) {
                    tip += "\nTaxa negociada reportada pelo firmware: " + std::string(sata_approx_mbps_label(sata_cur_gen));
                }
                if (is_link_downgraded()) {
                    tip += "\nAtenção: operando abaixo da geração máxima do disco (" +
                           std::string(sata_spec_gen_label(sata_max_gen)) +
                           ") — verifique a porta SATA, cabo ou configuração da BIOS.";
                }
                return tip;
            }
            case InterfaceKind::USB_NVMe:
            case InterfaceKind::USB_SATA:
            case InterfaceKind::USB_Generic: {
                std::string tip = "Tecnologia USB ativa na porta atual: " +
                                  std::string(usb_speed_detail_label(usb_active_speed));
                tip += "\nReflete estritamente a velocidade negociada na porta/hub em uso no momento.";
                return tip;
            }
            default:
                return "Interface em operação: " + active_interface_summary();
        }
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

struct UsageEstimate {
    bool valid = false;
    bool used_cycle_fallback = false;
    double hours_per_cycle = 0.0;      // r = H / C (valid when !used_cycle_fallback)
    double hours_per_day = 0.0;        // Interpolated h_dia in [2.5, 24.0]
    double estimated_days = 0.0;       // H / h_dia (guaranteed >= H / 24.0)
    double min_physical_days = 0.0;    // H / 24.0
    const char* profile_label = "";    // Inferred usage profile label
    std::string compact_label;         // Compact card footer value (e.g. "< 1 dia", "~18 dias", "~10 meses", "~4a 10m", "~2 anos")
    std::string full_label;            // Full-text duration for tooltip (e.g. "~4 anos e 10 meses")
    std::string tooltip;               // Explanatory hover tooltip
};

inline UsageEstimate estimate_real_usage(bool has_power_on_hours,
                                         uint64_t power_on_hours,
                                         bool has_power_cycles,
                                         uint64_t power_cycles) {
    UsageEstimate out;
    if (!has_power_on_hours) {
        return out;
    }

    out.valid = true;
    const double h = static_cast<double>(power_on_hours);
    out.min_physical_days = h / 24.0;

    if (!has_power_cycles || power_cycles == 0) {
        out.used_cycle_fallback = true;
        out.hours_per_day = 6.0;
        out.profile_label = "Fallback neutro (sem ciclos S.M.A.R.T.)";
    } else {
        out.used_cycle_fallback = false;
        const double r = h / static_cast<double>(power_cycles);
        out.hours_per_cycle = r;

        if (r <= 1.0) {
            out.hours_per_day = 2.5;
            out.profile_label = "Portátil / Sleep frequente / Externo";
        } else if (r <= 3.0) {
            out.hours_per_day = 2.5 + (r - 1.0) * 0.5;
            out.profile_label = "Uso pessoal / Estudo / Gamer";
        } else if (r <= 8.0) {
            out.hours_per_day = 3.5 + (r - 3.0) * 0.7;
            out.profile_label = "Uso diário / Comercial";
        } else if (r <= 16.0) {
            out.hours_per_day = 7.0 + (r - 8.0) * 1.0;
            out.profile_label = "Uso intenso / Estação de trabalho";
        } else if (r < 24.0) {
            out.hours_per_day = 15.0 + (r - 16.0) * 1.125;
            out.profile_label = "Uso quase contínuo";
        } else {
            out.hours_per_day = 24.0;
            out.profile_label = "Uso contínuo / Servidor 24h";
        }
        out.hours_per_day = std::clamp(out.hours_per_day, 2.5, 24.0);
    }

    out.estimated_days = h / out.hours_per_day;
    if (out.estimated_days < out.min_physical_days) {
        out.estimated_days = out.min_physical_days;
    }

    if (power_on_hours == 0 || out.estimated_days < 1.0) {
        out.compact_label = "< 1 dia";
        out.full_label = "< 1 dia";
    } else {
        const long long est_days_rounded = static_cast<long long>(std::floor(out.estimated_days + 0.5));
        if (est_days_rounded < 30) {
            std::string d_str = "~" + std::to_string(est_days_rounded) + (est_days_rounded == 1 ? " dia" : " dias");
            out.compact_label = d_str;
            out.full_label = d_str;
        } else {
            constexpr double kDaysPerMonth = 365.25 / 12.0;
            const long long total_months = std::max(1LL, static_cast<long long>(std::floor(out.estimated_days / kDaysPerMonth + 0.5)));
            if (total_months < 12) {
                std::string m_str = "~" + std::to_string(total_months) + (total_months == 1 ? " mês" : " meses");
                out.compact_label = m_str;
                out.full_label = m_str;
            } else {
                const long long years = total_months / 12;
                const long long months = total_months % 12;
                if (months == 0) {
                    std::string y_str = "~" + std::to_string(years) + (years == 1 ? " ano" : " anos");
                    out.compact_label = y_str;
                    out.full_label = y_str;
                } else {
                    out.compact_label = "~" + std::to_string(years) + "a " + std::to_string(months) + "m";
                    out.full_label = "~" + std::to_string(years) + (years == 1 ? " ano e " : " anos e ")
                                   + std::to_string(months) + (months == 1 ? " mês" : " meses");
                }
            }
        }
    }

    out.tooltip = "Tempo real estimado: " + out.full_label;
    if (out.used_cycle_fallback) {
        out.tooltip += "\nCálculo utilizou apenas horas ligado (ciclos indisponíveis no S.M.A.R.T.)";
        out.tooltip += "\nBase neutra aplicada: 6,0 h/dia";
    } else {
        out.tooltip += "\nMédia de " + format_pt_decimal(out.hours_per_cycle, 1) + "h por energização";
        out.tooltip += "\nPerfil: " + std::string(out.profile_label);
    }

    if (power_on_hours == 0) {
        out.tooltip += "\nMínimo físico ligado: 0 dias (0h)";
    } else if (power_on_hours < 24) {
        out.tooltip += "\nMínimo físico ligado: < 1 dia (" + std::to_string(power_on_hours) + "h)";
    } else {
        const long long min_d = static_cast<long long>(std::floor(out.min_physical_days + 0.5));
        out.tooltip += "\nMínimo físico ligado: " + std::to_string(min_d) + (min_d == 1 ? " dia" : " dias");
    }
    out.tooltip += "\nEstimativa estatística complementar à Saúde S.M.A.R.T. e ao TBW.";

    return out;
}

inline UsageEstimate estimate_real_usage(const TelemetrySnapshot& tel) {
    return estimate_real_usage(tel.has_power_on_hours, tel.power_on_hours,
                               tel.has_power_cycles, tel.power_cycles);
}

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
    Live = 0,       // Unified Real-Time view (Performance Win11 + optional Latency & OS Noise layers)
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
