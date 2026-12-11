#include "core/device/device_manager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <set>

namespace md {

namespace {

std::string trim_str(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && (std::isspace(static_cast<unsigned char>(s[start])) || s[start] == '\0'))
        ++start;
    size_t end = s.size();
    while (end > start && (std::isspace(static_cast<unsigned char>(s[end - 1])) || s[end - 1] == '\0'))
        --end;
    return s.substr(start, end - start);
}

std::string to_lower_ascii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string wide_to_utf8(const std::wstring& ws) {
    if (ws.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(needed, '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::string extract_descriptor_str(const uint8_t* base, DWORD total_size, DWORD offset) {
    if (offset == 0 || offset >= total_size) return {};
    const char* p = reinterpret_cast<const char*>(base + offset);
    size_t max_len = total_size - offset;
    size_t len = 0;
    while (len < max_len && p[len] != '\0') ++len;
    return trim_str(std::string(p, len));
}

struct DiskExtentRef {
    int disk_number = -1;
    uint64_t start_offset = 0;
};

// Resolves a drive letter (e.g. L'C') to all physical disk extents backing it.
std::vector<DiskExtentRef> get_disk_extents_for_letter(wchar_t letter) {
    std::vector<DiskExtentRef> result;
    wchar_t path[16];
    swprintf(path, 16, L"\\\\.\\%c:", letter);
    HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return result;

    uint8_t buf[1024] = {};
    DWORD bytes_ret = 0;
    if (DeviceIoControl(h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, buf, sizeof(buf), &bytes_ret, nullptr)) {
        const auto* extents = reinterpret_cast<const VOLUME_DISK_EXTENTS*>(buf);
        for (DWORD i = 0; i < extents->NumberOfDiskExtents; ++i) {
            result.push_back({
                static_cast<int>(extents->Extents[i].DiskNumber),
                static_cast<uint64_t>(extents->Extents[i].StartingOffset.QuadPart)
            });
        }
    }
    CloseHandle(h);
    return result;
}

std::vector<int> get_physical_disks_for_letter(wchar_t letter) {
    std::vector<int> result;
    for (const auto& ext : get_disk_extents_for_letter(letter)) {
        result.push_back(ext.disk_number);
    }
    return result;
}

bool guid_is_zero(const GUID& g) {
    static constexpr GUID kZero{};
    return std::memcmp(&g, &kZero, sizeof(GUID)) == 0;
}

std::string gpt_partition_type_label(const GUID& g) {
    static constexpr GUID kEfiSys    = {0xC12A7328, 0xF81F, 0x11D2, {0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B}};
    static constexpr GUID kMsr       = {0xE3C9E316, 0x0B5C, 0x4DB8, {0x81, 0x7D, 0xF9, 0x2D, 0xF0, 0x02, 0x15, 0xAE}};
    static constexpr GUID kBasicData = {0xEBD0A0A2, 0xB9E5, 0x4433, {0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7}};
    static constexpr GUID kWinRe     = {0xDE94BBA4, 0x06D1, 0x4D40, {0xA1, 0x6A, 0xBF, 0xD5, 0x01, 0x79, 0xD6, 0xAC}};
    static constexpr GUID kLinuxData = {0x0FC63DAF, 0x8483, 0x4772, {0x8E, 0x79, 0x3D, 0x69, 0xD8, 0x47, 0x7D, 0xE4}};
    static constexpr GUID kLinuxSwap = {0x0657FD6D, 0xA4AB, 0x43C4, {0x84, 0xE5, 0x09, 0x33, 0xC8, 0x4B, 0x4F, 0x4F}};
    static constexpr GUID kAppleApfs = {0x7C3457EF, 0x0000, 0x11AA, {0xAA, 0x11, 0x00, 0x30, 0x65, 0x43, 0xEC, 0xAC}};
    static constexpr GUID kLdmData   = {0xAF9B60A0, 0x1431, 0x4F62, {0xBC, 0x68, 0x33, 0x11, 0x71, 0x4A, 0x69, 0xAD}};
    static constexpr GUID kLdmMeta   = {0x5808C8AA, 0x7E8F, 0x42E0, {0x85, 0xD2, 0xE1, 0xE9, 0x04, 0x34, 0xCF, 0xB3}};

    auto eq = [&](const GUID& rhs) { return std::memcmp(&g, &rhs, sizeof(GUID)) == 0; };
    if (eq(kEfiSys))    return "EFI";
    if (eq(kMsr))       return "MSR";
    if (eq(kBasicData)) return "Dados";
    if (eq(kWinRe))     return "Recup.";
    if (eq(kLinuxData)) return "Linux";
    if (eq(kLinuxSwap)) return "Swap";
    if (eq(kAppleApfs)) return "APFS";
    if (eq(kLdmData))   return "LDM";
    if (eq(kLdmMeta))   return "LDM Meta";
    return "Partição";
}

std::string mbr_partition_type_label(BYTE t) {
    switch (t) {
        case 0x07: return "NTFS/exFAT";
        case 0x0B:
        case 0x0C: return "FAT32";
        case 0x06:
        case 0x0E: return "FAT16";
        case 0x27: return "Recup.";
        case 0x82: return "Swap";
        case 0x83: return "Linux";
        case 0xEF: return "EFI";
        case 0x42: return "Dinâmico";
        default:   return "Partição";
    }
}

// Queries whether a USB-attached disk responds to NVMe protocol query (SAT vs NVMe bridge heuristic)
bool probe_nvme_protocol_on_handle(HANDLE h) {
    constexpr size_t kDataLen = 4096;
    const size_t header_off = FIELD_OFFSET(STORAGE_PROPERTY_QUERY, AdditionalParameters);
    const size_t total_size = header_off + sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA) + kDataLen + 64;
    std::vector<uint8_t> raw(total_size, 0);

    auto* q = reinterpret_cast<STORAGE_PROPERTY_QUERY*>(raw.data());
    q->PropertyId = StorageDeviceProtocolSpecificProperty;
    q->QueryType  = PropertyStandardQuery;

    auto* proto = reinterpret_cast<STORAGE_PROTOCOL_SPECIFIC_DATA*>(q->AdditionalParameters);
    proto->ProtocolType = ProtocolTypeNvme;
    proto->DataType     = NVMeDataTypeIdentify;
    proto->ProtocolDataRequestValue = 1; // Identify Controller
    proto->ProtocolDataOffset = sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA);
    proto->ProtocolDataLength = kDataLen;

    DWORD ret = 0;
    BOOL ok = DeviceIoControl(
        h, IOCTL_STORAGE_QUERY_PROPERTY,
        raw.data(), static_cast<DWORD>(total_size),
        raw.data(), static_cast<DWORD>(total_size),
        &ret, nullptr
    );
    return ok != FALSE;
}

} // namespace

bool DeviceManager::is_running_as_admin() {
    BOOL is_admin = FALSE;
    PSID admin_group = nullptr;
    SID_IDENTIFIER_AUTHORITY nt_auth = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&nt_auth, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                 DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &admin_group)) {
        CheckTokenMembership(nullptr, admin_group, &is_admin);
        FreeSid(admin_group);
    }
    return is_admin != FALSE;
}

bool DeviceManager::is_winpe_environment() {
    HKEY hkey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\MiniNT", 0, KEY_READ, &hkey) == ERROR_SUCCESS) {
        RegCloseKey(hkey);
        return true;
    }
    return false;
}

std::vector<DiskInfo> DeviceManager::enumerate_disks() {
    std::vector<DiskInfo> disks;

    // 1. Identify protected drive letters (OS Windows dir, WinPE X:, and executable's own drive)
    wchar_t win_dir[MAX_PATH] = {};
    wchar_t os_letter = 0;
    if (GetWindowsDirectoryW(win_dir, MAX_PATH) >= 2 && win_dir[1] == L':') {
        os_letter = static_cast<wchar_t>(towupper(win_dir[0]));
    }

    wchar_t exe_path[MAX_PATH] = {};
    wchar_t self_letter = 0;
    if (GetModuleFileNameW(nullptr, exe_path, MAX_PATH) >= 2 && exe_path[1] == L':') {
        self_letter = static_cast<wchar_t>(towupper(exe_path[0]));
    }

    std::set<int> os_disk_nums;
    std::set<int> winpe_disk_nums;
    std::set<int> self_disk_nums;

    if (os_letter) {
        for (int dn : get_physical_disks_for_letter(os_letter)) os_disk_nums.insert(dn);
    }
    if (is_winpe_environment()) {
        for (int dn : get_physical_disks_for_letter(L'X')) winpe_disk_nums.insert(dn);
    }
    if (self_letter) {
        for (int dn : get_physical_disks_for_letter(self_letter)) self_disk_nums.insert(dn);
    }

    // 2. Map all logical volumes to physical disks
    std::map<int, std::vector<VolumeInfo>> disk_volumes;
    DWORD drive_mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(drive_mask & (1u << i))) continue;
        wchar_t letter = static_cast<wchar_t>(L'A' + i);
        wchar_t root[4] = { letter, L':', L'\\', L'\0' };
        UINT dtype = GetDriveTypeW(root);
        if (dtype == DRIVE_CDROM || dtype == DRIVE_REMOTE || dtype == DRIVE_NO_ROOT_DIR) continue;

        auto phys_extents = get_disk_extents_for_letter(letter);
        if (phys_extents.empty()) continue;

        VolumeInfo vi;
        vi.letter = std::string(1, static_cast<char>(letter)) + ":";

        wchar_t vol_name[128] = {};
        wchar_t fs_name[64] = {};
        if (GetVolumeInformationW(root, vol_name, 128, nullptr, nullptr, nullptr, fs_name, 64)) {
            vi.label   = wide_to_utf8(vol_name);
            vi.fs_type = wide_to_utf8(fs_name);
        }

        ULARGE_INTEGER free_avail{}, total_bytes{}, total_free{};
        if (GetDiskFreeSpaceExW(root, &free_avail, &total_bytes, &total_free)) {
            vi.total_bytes = total_bytes.QuadPart;
            vi.free_bytes  = total_free.QuadPart;
        }

        for (const auto& ext : phys_extents) {
            VolumeInfo vcopy = vi;
            vcopy.start_offset = ext.start_offset;
            disk_volumes[ext.disk_number].push_back(std::move(vcopy));
        }
    }

    // 3. Probe PhysicalDrive0..31
    for (int dn = 0; dn < 32; ++dn) {
        wchar_t wpath[64];
        swprintf(wpath, 64, L"\\\\.\\PhysicalDrive%d", dn);

        // First try read access (works with admin), fall back to metadata-only (0)
        HANDLE h = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            h = CreateFileW(wpath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        }
        if (h == INVALID_HANDLE_VALUE) continue;

        DiskInfo info;
        info.disk_number = dn;
        info.device_path = "\\\\.\\PhysicalDrive" + std::to_string(dn);
        info.is_os_disk = os_disk_nums.count(dn) > 0;
        info.is_winpe_ramdisk = winpe_disk_nums.count(dn) > 0;
        info.is_self_boot_disk = self_disk_nums.count(dn) > 0;

        // Geometry & exact length
        DISK_GEOMETRY_EX geom{};
        DWORD bytes_ret = 0;
        if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, &geom, sizeof(geom), &bytes_ret, nullptr)) {
            info.total_bytes = static_cast<uint64_t>(geom.DiskSize.QuadPart);
            info.sector_size = geom.Geometry.BytesPerSector ? geom.Geometry.BytesPerSector : 512;
        }
        GET_LENGTH_INFORMATION len_info{};
        if (DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, nullptr, 0, &len_info, sizeof(len_info), &bytes_ret, nullptr)) {
            if (len_info.Length.QuadPart > 0) {
                info.total_bytes = static_cast<uint64_t>(len_info.Length.QuadPart);
            }
        }
        if (info.sector_size == 0) info.sector_size = 512;
        info.total_lbas = info.total_bytes / info.sector_size;

        // Skip empty card readers with 0 bytes
        if (info.total_bytes == 0) {
            CloseHandle(h);
            continue;
        }

        // Device descriptor (Vendor, Model, Serial, Firmware, BusType)
        uint8_t desc_buf[4096] = {};
        STORAGE_PROPERTY_QUERY q{};
        q.PropertyId = StorageDeviceProperty;
        q.QueryType  = PropertyStandardQuery;
        STORAGE_BUS_TYPE bus_type = BusTypeUnknown;

        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q), desc_buf, sizeof(desc_buf), &bytes_ret, nullptr)) {
            const auto* dd = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(desc_buf);
            std::string vendor  = extract_descriptor_str(desc_buf, bytes_ret, dd->VendorIdOffset);
            std::string product = extract_descriptor_str(desc_buf, bytes_ret, dd->ProductIdOffset);
            info.firmware = extract_descriptor_str(desc_buf, bytes_ret, dd->ProductRevisionOffset);
            info.serial   = extract_descriptor_str(desc_buf, bytes_ret, dd->SerialNumberOffset);
            info.is_removable = dd->RemovableMedia != FALSE;
            bus_type = dd->BusType;

            if (!vendor.empty() && to_lower_ascii(product).find(to_lower_ascii(vendor)) == std::string::npos) {
                info.model = vendor + " " + product;
            } else {
                info.model = !product.empty() ? product : vendor;
            }
        }
        if (info.model.empty()) {
            info.model = "Disco Físico #" + std::to_string(dn);
        }

        // Seek penalty + TRIM + model heuristic (reliable SSD vs mechanical HDD detection)
        std::string model_low = to_lower_ascii(info.model);
        bool seek_known = false;
        STORAGE_PROPERTY_QUERY spq{};
        spq.PropertyId = StorageDeviceSeekPenaltyProperty;
        spq.QueryType  = PropertyStandardQuery;
        DEVICE_SEEK_PENALTY_DESCRIPTOR spd{};
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &spq, sizeof(spq), &spd, sizeof(spd), &bytes_ret, nullptr)) {
            info.is_ssd_likely = (spd.IncursSeekPenalty == FALSE);
            seek_known = true;
        }

        if (!seek_known) {
            // Secondary probe: TRIM descriptor (SSDs support TRIM; mechanical HDDs typically do not)
            STORAGE_PROPERTY_QUERY tpq{};
            tpq.PropertyId = StorageDeviceTrimProperty;
            tpq.QueryType  = PropertyStandardQuery;
            DEVICE_TRIM_DESCRIPTOR td{};
            bool trim_known = false;
            if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &tpq, sizeof(tpq), &td, sizeof(td), &bytes_ret, nullptr)) {
                info.is_ssd_likely = (td.TrimEnabled != FALSE);
                trim_known = true;
            }

            // Model-name hints for USB/legacy bridges where OS properties are unavailable
            bool hdd_name = (model_low.find("dt01aca") != std::string::npos) ||
                            (model_low.find("hdwd") != std::string::npos) ||
                            (model_low.find("mq01") != std::string::npos) ||
                            (model_low.find("mq04") != std::string::npos) ||
                            (model_low.find("barracuda") != std::string::npos) ||
                            (model_low.find("ironwolf") != std::string::npos) ||
                            (model_low.find("skyhawk") != std::string::npos) ||
                            (model_low.find("hdd") != std::string::npos) ||
                            (model_low.find("rpm") != std::string::npos) ||
                            (model_low.find("st500") != std::string::npos) ||
                            (model_low.find("st1000") != std::string::npos) ||
                            (model_low.find("st2000") != std::string::npos) ||
                            (model_low.find("st4000") != std::string::npos) ||
                            (model_low.find("wdc wd") != std::string::npos && model_low.find("ssd") == std::string::npos) ||
                            (model_low.find("hts54") != std::string::npos) ||
                            (model_low.find("hts72") != std::string::npos);
            bool ssd_name = (model_low.find("ssd") != std::string::npos) ||
                            (model_low.find("nvme") != std::string::npos) ||
                            (model_low.find("solid state") != std::string::npos);
            if (hdd_name) info.is_ssd_likely = false;
            else if (ssd_name) info.is_ssd_likely = true;
            else if (!trim_known) info.is_ssd_likely = true;
        }

        // Classify interface (SATA vs NVMe vs USB Bridge)
        switch (bus_type) {
            case BusTypeNvme:
                info.interface_kind = InterfaceKind::NVMe;
                info.bus_detail = "PCIe NVMe Nativo";
                info.is_ssd_likely = true;
                break;
            case BusTypeSata:
            case BusTypeAta:
                info.interface_kind = InterfaceKind::SATA;
                info.bus_detail = (bus_type == BusTypeSata) ? "SATA Nativo" : "ATA/SATA";
                break;
            case BusTypeUsb: {
                bool nvme_hint = (model_low.find("nvme") != std::string::npos) ||
                                 (model_low.find("pcie") != std::string::npos) ||
                                 (model_low.find("rtl9210") != std::string::npos) ||
                                 (model_low.find("jms583") != std::string::npos) ||
                                 (model_low.find("asm236") != std::string::npos);
                bool sata_hint = (model_low.find("ssd") != std::string::npos) ||
                                 (model_low.find("sata") != std::string::npos) ||
                                 (model_low.find("asmt") != std::string::npos) ||
                                 (model_low.find("jmicron") != std::string::npos);
                if (nvme_hint || probe_nvme_protocol_on_handle(h)) {
                    info.interface_kind = InterfaceKind::USB_NVMe;
                    info.bus_detail = "Ponte USB (banda limitada pela interface USB)";
                    info.is_ssd_likely = true;
                } else if (sata_hint || !info.is_removable) {
                    info.interface_kind = InterfaceKind::USB_SATA;
                    info.bus_detail = "Ponte USB-SATA (banda limitada pela interface USB)";
                } else {
                    info.interface_kind = InterfaceKind::USB_Generic;
                    info.bus_detail = "Dispositivo USB (banda limitada pela porta USB)";
                }
                break;
            }
            case BusTypeSas:
            case BusTypeScsi:
            case BusTypeRAID:
                if (probe_nvme_protocol_on_handle(h) || model_low.find("nvme") != std::string::npos) {
                    info.interface_kind = InterfaceKind::NVMe;
                    info.bus_detail = "NVMe (Controladora RAID/SCSI)";
                    info.is_ssd_likely = true;
                } else {
                    info.interface_kind = InterfaceKind::SATA;
                    info.bus_detail = "SATA / RAID / SCSI";
                }
                break;
            case BusTypeFileBackedVirtual:
            case BusTypeVirtual:
            case BusTypeSpaces:
                info.interface_kind = InterfaceKind::Virtual;
                info.bus_detail = "Disco Virtual";
                break;
            default:
                if (probe_nvme_protocol_on_handle(h)) {
                    info.interface_kind = InterfaceKind::NVMe;
                    info.bus_detail = "PCIe NVMe";
                } else {
                    info.interface_kind = InterfaceKind::Unknown;
                    info.bus_detail = "Barramento Genérico";
                }
                break;
        }

        // Attach mounted volumes first so we can match them to physical partitions
        auto it = disk_volumes.find(dn);
        if (it != disk_volumes.end()) {
            info.volumes = it->second;
            info.has_partitions = true;
            for (const auto& v : info.volumes) {
                info.vol_total_bytes += v.total_bytes;
                info.vol_free_bytes  += v.free_bytes;
            }
            if (info.vol_total_bytes >= info.vol_free_bytes) {
                info.vol_used_bytes = info.vol_total_bytes - info.vol_free_bytes;
            }
        }

        // Enumerate full partition table (GPT / MBR) including system/unmounted partitions (EFI, MSR, Recovery, Linux, etc.)
        std::vector<uint8_t> layout_buf(24576, 0);
        if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, nullptr, 0,
                            layout_buf.data(), static_cast<DWORD>(layout_buf.size()), &bytes_ret, nullptr)) {
            const auto* lay = reinterpret_cast<const DRIVE_LAYOUT_INFORMATION_EX*>(layout_buf.data());
            if (lay->PartitionStyle == PARTITION_STYLE_GPT)      info.partition_style = "GPT";
            else if (lay->PartitionStyle == PARTITION_STYLE_MBR) info.partition_style = "MBR";
            else                                                 info.partition_style = "RAW";

            for (DWORD p = 0; p < lay->PartitionCount; ++p) {
                const auto& pe = lay->PartitionEntry[p];
                if (pe.PartitionLength.QuadPart <= 0) continue;

                PartitionInfo pi;
                pi.number       = static_cast<uint32_t>(pe.PartitionNumber);
                pi.start_offset = static_cast<uint64_t>(pe.StartingOffset.QuadPart);
                pi.length_bytes = static_cast<uint64_t>(pe.PartitionLength.QuadPart);

                if (lay->PartitionStyle == PARTITION_STYLE_MBR) {
                    BYTE mt = pe.Mbr.PartitionType;
                    if (mt == PARTITION_ENTRY_UNUSED || mt == 0x05 || mt == 0x0F) continue;
                    pi.type_label = mbr_partition_type_label(mt);
                } else if (lay->PartitionStyle == PARTITION_STYLE_GPT) {
                    if (guid_is_zero(pe.Gpt.PartitionType)) continue;
                    pi.type_label = gpt_partition_type_label(pe.Gpt.PartitionType);
                } else {
                    pi.type_label = "Partição";
                }

                // Match against mounted logical volumes by starting offset (exact or within 1 MiB)
                for (const auto& v : info.volumes) {
                    uint64_t diff = (v.start_offset >= pi.start_offset)
                        ? (v.start_offset - pi.start_offset)
                        : (pi.start_offset - v.start_offset);
                    if (diff <= 1048576ULL) {
                        pi.letter      = v.letter;
                        pi.label       = v.label;
                        pi.fs_type     = v.fs_type;
                        pi.has_space   = (v.total_bytes > 0);
                        pi.total_bytes = v.total_bytes;
                        pi.free_bytes  = v.free_bytes;
                        break;
                    }
                }

                info.partitions.push_back(std::move(pi));
                info.has_partitions = true;
            }

            std::sort(info.partitions.begin(), info.partitions.end(),
                      [](const PartitionInfo& a, const PartitionInfo& b) {
                          return a.start_offset < b.start_offset;
                      });
        }

        // Fallback if IOCTL_DISK_GET_DRIVE_LAYOUT_EX didn't return entries (e.g. restricted handle)
        if (info.partitions.empty() && !info.volumes.empty()) {
            uint32_t idx = 1;
            for (const auto& v : info.volumes) {
                PartitionInfo pi;
                pi.number       = idx++;
                pi.start_offset = v.start_offset;
                pi.length_bytes = v.total_bytes;
                pi.type_label   = "Dados";
                pi.letter       = v.letter;
                pi.label        = v.label;
                pi.fs_type      = v.fs_type;
                pi.has_space    = (v.total_bytes > 0);
                pi.total_bytes  = v.total_bytes;
                pi.free_bytes   = v.free_bytes;
                info.partitions.push_back(std::move(pi));
            }
        }

        CloseHandle(h);
        disks.push_back(std::move(info));
    }

    return disks;
}

} // namespace md
