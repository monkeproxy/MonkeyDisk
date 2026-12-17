#include "core/device/device_manager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>
#include <ntddscsi.h>
#include <devpropdef.h>
#include <usbioctl.h>
#include <usbspec.h>
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstring>
#include <cwctype>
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

// =============================================================================
// User-mode Hardware Interface Probing (PCIe / USB4-TB / USB Hub / SATA IDENTIFY)
// Dynamically loads cfgmgr32.dll to preserve the exact 9 static Windows DLLs.
// =============================================================================

using DevInst   = DWORD;
using ConfigRet = DWORD;

constexpr ConfigRet kCrSuccess                         = 0x00000000;
constexpr ULONG     kCmGetDeviceInterfaceListPresent   = 0x00000000;
constexpr ULONG     kCmLocateDevNodeNormal             = 0x00000000;

constexpr GUID kGuidDevInterfaceDisk = {
    0x53f56307, 0xb6bf, 0x11d0, {0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b}
};
constexpr GUID kGuidDevInterfaceUsbHub = {
    0xf18a0e88, 0xc30c, 0x11d0, {0x88, 0x15, 0x00, 0xa0, 0xc9, 0x06, 0xbe, 0xd8}
};

constexpr DEVPROPKEY kDevpkeyDeviceDesc = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 2
};
constexpr DEVPROPKEY kDevpkeyDeviceHardwareIds = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 3
};
constexpr DEVPROPKEY kDevpkeyDeviceCompatibleIds = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 4
};
constexpr DEVPROPKEY kDevpkeyDeviceService = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 6
};
constexpr DEVPROPKEY kDevpkeyDeviceFriendlyName = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14
};
constexpr DEVPROPKEY kDevpkeyDeviceEnumeratorName = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 24
};
constexpr DEVPROPKEY kDevpkeyDeviceAddress = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 30
};
constexpr DEVPROPKEY kDevpkeyDeviceInstanceId = {
    {0x78c34fc8, 0x104a, 0x4aca, {0x9e, 0xa4, 0x52, 0x4d, 0x52, 0x99, 0x6e, 0x57}}, 256
};
constexpr DEVPROPKEY kDevpkeyDevicePowerRelations = {
    {0x4340a6c5, 0x93fa, 0x4706, {0x97, 0x2c, 0x7b, 0x64, 0x80, 0x08, 0xa5, 0xa7}}, 6
};
constexpr DEVPROPKEY kDevpkeyPciBaseClass = {
    {0x3ab22e31, 0x8264, 0x4b4e, {0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62}}, 3
};
constexpr DEVPROPKEY kDevpkeyPciSubClass = {
    {0x3ab22e31, 0x8264, 0x4b4e, {0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62}}, 4
};
constexpr DEVPROPKEY kDevpkeyPciCurrentLinkSpeed = {
    {0x3ab22e31, 0x8264, 0x4b4e, {0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62}}, 9
};
constexpr DEVPROPKEY kDevpkeyPciCurrentLinkWidth = {
    {0x3ab22e31, 0x8264, 0x4b4e, {0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62}}, 10
};
constexpr DEVPROPKEY kDevpkeyPciMaxLinkSpeed = {
    {0x3ab22e31, 0x8264, 0x4b4e, {0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62}}, 11
};
constexpr DEVPROPKEY kDevpkeyPciMaxLinkWidth = {
    {0x3ab22e31, 0x8264, 0x4b4e, {0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62}}, 12
};

struct CfgMgrApi {
    using FnGetIfaceListSizeW = ConfigRet(WINAPI*)(PULONG, LPGUID, LPWSTR, ULONG);
    using FnGetIfaceListW     = ConfigRet(WINAPI*)(LPGUID, LPWSTR, LPWSTR, ULONG, ULONG);
    using FnGetIfacePropW     = ConfigRet(WINAPI*)(LPCWSTR, const DEVPROPKEY*, DEVPROPTYPE*, PBYTE, PULONG, ULONG);
    using FnLocateDevNodeW    = ConfigRet(WINAPI*)(DevInst*, LPWSTR, ULONG);
    using FnGetParent         = ConfigRet(WINAPI*)(DevInst*, DevInst, ULONG);
    using FnGetDevNodePropW   = ConfigRet(WINAPI*)(DevInst, const DEVPROPKEY*, DEVPROPTYPE*, PBYTE, PULONG, ULONG);
    using FnGetDeviceIdW      = ConfigRet(WINAPI*)(DevInst, LPWSTR, ULONG, ULONG);

    HMODULE             mod                = nullptr;
    FnGetIfaceListSizeW get_iface_size     = nullptr;
    FnGetIfaceListW     get_iface_list     = nullptr;
    FnGetIfacePropW     get_iface_prop     = nullptr;
    FnLocateDevNodeW    locate_devnode     = nullptr;
    FnGetParent         get_parent         = nullptr;
    FnGetDevNodePropW   get_devnode_prop   = nullptr;
    FnGetDeviceIdW      get_device_id      = nullptr;

    template <typename Fn>
    static Fn load_proc(HMODULE m, const char* name) {
        return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(m, name)));
    }

    CfgMgrApi() {
        mod = LoadLibraryW(L"cfgmgr32.dll");
        if (!mod) return;
        get_iface_size   = load_proc<FnGetIfaceListSizeW>(mod, "CM_Get_Device_Interface_List_SizeW");
        get_iface_list   = load_proc<FnGetIfaceListW>(mod, "CM_Get_Device_Interface_ListW");
        get_iface_prop   = load_proc<FnGetIfacePropW>(mod, "CM_Get_Device_Interface_PropertyW");
        locate_devnode   = load_proc<FnLocateDevNodeW>(mod, "CM_Locate_DevNodeW");
        get_parent       = load_proc<FnGetParent>(mod, "CM_Get_Parent");
        get_devnode_prop = load_proc<FnGetDevNodePropW>(mod, "CM_Get_DevNode_PropertyW");
        get_device_id    = load_proc<FnGetDeviceIdW>(mod, "CM_Get_Device_IDW");
    }

    bool available() const {
        return mod && get_iface_size && get_iface_list && get_iface_prop &&
               locate_devnode && get_parent && get_devnode_prop && get_device_id;
    }

    bool get_devnode_u32(DevInst dev, const DEVPROPKEY& key, uint32_t& out) const {
        DEVPROPTYPE ptype = 0;
        uint8_t buf[8] = {};
        ULONG sz = sizeof(buf);
        if (get_devnode_prop(dev, &key, &ptype, buf, &sz, 0) != kCrSuccess) return false;
        if (ptype == DEVPROP_TYPE_UINT32 && sz >= sizeof(uint32_t)) {
            std::memcpy(&out, buf, sizeof(uint32_t));
            return true;
        }
        if (ptype == DEVPROP_TYPE_BYTE && sz >= 1) {
            out = buf[0];
            return true;
        }
        return false;
    }

    std::string get_devnode_text_lower(DevInst dev, const DEVPROPKEY& key) const {
        DEVPROPTYPE ptype = 0;
        ULONG sz = 0;
        get_devnode_prop(dev, &key, &ptype, nullptr, &sz, 0);
        if (sz < sizeof(wchar_t) || sz > 65536) return {};

        std::vector<uint8_t> raw(sz + sizeof(wchar_t), 0);
        if (get_devnode_prop(dev, &key, &ptype, raw.data(), &sz, 0) != kCrSuccess) return {};

        const wchar_t* wptr = reinterpret_cast<const wchar_t*>(raw.data());
        size_t wlen = sz / sizeof(wchar_t);

        if (ptype == DEVPROP_TYPE_STRING) {
            size_t len = 0;
            while (len < wlen && wptr[len] != L'\0') ++len;
            return to_lower_ascii(wide_to_utf8(std::wstring(wptr, len)));
        }
        if (ptype == DEVPROP_TYPE_STRING_LIST) {
            std::wstring joined;
            size_t i = 0;
            while (i < wlen && wptr[i] != L'\0') {
                size_t start = i;
                while (i < wlen && wptr[i] != L'\0') ++i;
                if (!joined.empty()) joined += L' ';
                joined.append(wptr + start, i - start);
                ++i;
            }
            return to_lower_ascii(wide_to_utf8(joined));
        }
        return {};
    }

    std::wstring get_device_id_w(DevInst dev) const {
        wchar_t buf[512] = {};
        if (get_device_id(dev, buf, 512, 0) != kCrSuccess) return {};
        return std::wstring(buf);
    }

    std::wstring get_first_interface_path(const GUID& iface_guid, const std::wstring& dev_inst_id) const {
        if (dev_inst_id.empty()) return {};
        GUID g = iface_guid;
        std::wstring inst_mut = dev_inst_id;
        ULONG chars = 0;
        if (get_iface_size(&chars, &g, inst_mut.data(), kCmGetDeviceInterfaceListPresent) != kCrSuccess || chars <= 1) {
            return {};
        }
        std::vector<wchar_t> list(chars + 2, L'\0');
        if (get_iface_list(&g, inst_mut.data(), list.data(), chars, kCmGetDeviceInterfaceListPresent) != kCrSuccess) {
            return {};
        }
        if (list[0] == L'\0') return {};
        return std::wstring(list.data());
    }

    std::map<int, std::wstring> map_physical_disks_to_instance_ids() const {
        std::map<int, std::wstring> out;
        if (!available()) return out;

        GUID g = kGuidDevInterfaceDisk;
        ULONG chars = 0;
        if (get_iface_size(&chars, &g, nullptr, kCmGetDeviceInterfaceListPresent) != kCrSuccess || chars <= 1) {
            return out;
        }
        std::vector<wchar_t> list(chars + 2, L'\0');
        if (get_iface_list(&g, nullptr, list.data(), chars, kCmGetDeviceInterfaceListPresent) != kCrSuccess) {
            return out;
        }

        for (const wchar_t* p = list.data(); *p != L'\0'; p += wcslen(p) + 1) {
            HANDLE h = CreateFileW(p, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h == INVALID_HANDLE_VALUE) continue;

            STORAGE_DEVICE_NUMBER sdn{};
            DWORD ret = 0;
            bool got_num = DeviceIoControl(h, IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0,
                                           &sdn, sizeof(sdn), &ret, nullptr) != FALSE;
            CloseHandle(h);
            if (!got_num || sdn.DeviceType != FILE_DEVICE_DISK) continue;

            DEVPROPTYPE ptype = 0;
            ULONG sz = 0;
            get_iface_prop(p, &kDevpkeyDeviceInstanceId, &ptype, nullptr, &sz, 0);
            if (sz < sizeof(wchar_t) || sz > 4096) continue;

            std::vector<uint8_t> ibuf(sz + sizeof(wchar_t), 0);
            if (get_iface_prop(p, &kDevpkeyDeviceInstanceId, &ptype, ibuf.data(), &sz, 0) == kCrSuccess &&
                ptype == DEVPROP_TYPE_STRING) {
                const wchar_t* inst = reinterpret_cast<const wchar_t*>(ibuf.data());
                if (inst[0] != L'\0') {
                    out[static_cast<int>(sdn.DeviceNumber)] = std::wstring(inst);
                }
            }
        }
        return out;
    }
};

const CfgMgrApi& get_cfgmgr_api() {
    static CfgMgrApi api;
    return api;
}

bool is_known_tbt_usb4_pci_id(const std::string& id_low) {
    // ASMedia ASM2464PD USB4 NVMe controller/bridge
    if (id_low.find("ven_1b21&dev_2464") != std::string::npos) return true;
    // Intel Thunderbolt 3/4 / USB4 controllers & PCIe Root Ports
    if (id_low.find("ven_8086&dev_") != std::string::npos) {
        static constexpr const char* kIntelTbtDevs[] = {
            "dev_15bf", "dev_15c0", "dev_15d3", "dev_15da", "dev_15e7", "dev_15e8", // Alpine Ridge
            "dev_15ea", "dev_15eb", "dev_15ef", "dev_15f0",                         // Titan Ridge
            "dev_1136", "dev_1137", "dev_1138",                                     // Maple Ridge
            "dev_0b26", "dev_0b27",                                                 // Goshen Ridge
            "dev_5780", "dev_5781", "dev_5782", "dev_5783", "dev_5784", "dev_5785", "dev_5786", // Barlow Ridge
            "dev_9a23", "dev_9a25", "dev_9a27", "dev_9a29",                         // TGL TBT PCIe RP
            "dev_461f", "dev_462f", "dev_463f", "dev_466e",                         // ADL TBT PCIe RP
            "dev_a71f", "dev_a72f", "dev_a73f", "dev_a76e",                         // RPL TBT PCIe RP
            "dev_7ec4", "dev_7ec5", "dev_7ec6", "dev_7ec7"                          // MTL TBT PCIe RP
        };
        for (const char* pat : kIntelTbtDevs) {
            if (id_low.find(pat) != std::string::npos) return true;
        }
    }
    return false;
}

void probe_nvme_pcie_and_tunnel(const CfgMgrApi& cm, const std::wstring& disk_inst_id, DiskInfo& info) {
    if (!cm.available() || disk_inst_id.empty()) return;

    std::wstring inst_mut = disk_inst_id;
    DevInst cur = 0;
    if (cm.locate_devnode(&cur, inst_mut.data(), kCmLocateDevNodeNormal) != kCrSuccess) return;

    bool found_nvme_pci = false;
    for (int hop = 0; hop < 16; ++hop) {
        DevInst parent = 0;
        if (cm.get_parent(&parent, cur, 0) != kCrSuccess || parent == 0 || parent == cur) break;
        cur = parent;

        std::string dev_id    = to_lower_ascii(wide_to_utf8(cm.get_device_id_w(cur)));
        std::string enumer    = cm.get_devnode_text_lower(cur, kDevpkeyDeviceEnumeratorName);
        std::string service   = cm.get_devnode_text_lower(cur, kDevpkeyDeviceService);
        std::string desc      = cm.get_devnode_text_lower(cur, kDevpkeyDeviceDesc);
        std::string friendly  = cm.get_devnode_text_lower(cur, kDevpkeyDeviceFriendlyName);
        std::string hw_ids    = cm.get_devnode_text_lower(cur, kDevpkeyDeviceHardwareIds);
        std::string compat    = cm.get_devnode_text_lower(cur, kDevpkeyDeviceCompatibleIds);
        std::string pwr_rels  = cm.get_devnode_text_lower(cur, kDevpkeyDevicePowerRelations);

        // 1. Read PCIe link properties strictly from the NVMe SSD's own PCIe endpoint
        if (!found_nvme_pci && (enumer == "pci" || dev_id.rfind("pci\\", 0) == 0)) {
            uint32_t base_cls = 0, sub_cls = 0;
            bool has_cls = cm.get_devnode_u32(cur, kDevpkeyPciBaseClass, base_cls) &&
                           cm.get_devnode_u32(cur, kDevpkeyPciSubClass, sub_cls);

            bool is_nvme_endpoint = false;
            if (has_cls) {
                // PCI Class 01h (Mass Storage), SubClass 08h (NVM Express)
                is_nvme_endpoint = (base_cls == 0x01 && sub_cls == 0x08);
            } else {
                bool is_cc_nvme = (hw_ids.find("cc_0108") != std::string::npos) ||
                                  (compat.find("cc_0108") != std::string::npos);
                bool is_non_nvme_cc = (hw_ids.find("cc_0604") != std::string::npos) ||
                                      (hw_ids.find("cc_0c03") != std::string::npos) ||
                                      (hw_ids.find("cc_0106") != std::string::npos) ||
                                      (hw_ids.find("cc_0104") != std::string::npos);
                is_nvme_endpoint = is_cc_nvme || (!is_non_nvme_cc && service.find("nvme") != std::string::npos);
            }

            if (is_nvme_endpoint) {
                uint32_t max_spd = 0, max_wid = 0, cur_spd = 0, cur_wid = 0;
                if (cm.get_devnode_u32(cur, kDevpkeyPciMaxLinkSpeed, max_spd) && max_spd >= 1 && max_spd <= 6) {
                    info.pcie_max_gen = static_cast<uint8_t>(max_spd);
                }
                if (cm.get_devnode_u32(cur, kDevpkeyPciMaxLinkWidth, max_wid) && max_wid >= 1 && max_wid <= 32) {
                    info.pcie_max_lanes = static_cast<uint8_t>(max_wid);
                }
                if (cm.get_devnode_u32(cur, kDevpkeyPciCurrentLinkSpeed, cur_spd) && cur_spd >= 1 && cur_spd <= 6) {
                    info.pcie_cur_gen = static_cast<uint8_t>(cur_spd);
                }
                if (cm.get_devnode_u32(cur, kDevpkeyPciCurrentLinkWidth, cur_wid) && cur_wid >= 1 && cur_wid <= 32) {
                    info.pcie_cur_lanes = static_cast<uint8_t>(cur_wid);
                }
                found_nvme_pci = true;
            }
        }

        // 2. Detect USB4 Host Router / Thunderbolt PCIe tunneling anywhere in the ancestor chain
        if (!info.is_usb4_thunderbolt) {
            bool usb4_tbt =
                (enumer == "usb4") ||
                (dev_id.rfind("usb4\\", 0) == 0) ||
                (service.find("usb4") != std::string::npos) ||
                (service == "nhi") ||
                (service == "tbtsvc") ||
                (desc.find("thunderbolt") != std::string::npos) ||
                (desc.find("usb4") != std::string::npos) ||
                (desc.find("usb 4") != std::string::npos) ||
                (friendly.find("thunderbolt") != std::string::npos) ||
                (friendly.find("usb4") != std::string::npos) ||
                (hw_ids.find("cc_0c0340") != std::string::npos) ||
                (compat.find("cc_0c0340") != std::string::npos) ||
                (pwr_rels.find("usb4\\") != std::string::npos) ||
                (pwr_rels.find("thunderbolt") != std::string::npos) ||
                is_known_tbt_usb4_pci_id(dev_id) ||
                is_known_tbt_usb4_pci_id(hw_ids);
            if (usb4_tbt) {
                info.is_usb4_thunderbolt = true;
            }
        }
    }
}

// Queries the USB BOS SuperSpeedPlus Capability Descriptor (0x0A) to distinguish 10 Gbps vs 20 Gbps
bool usb_bos_indicates_20gbps(HANDLE hub_h, ULONG port_num, uint16_t bcd_usb) {
    constexpr size_t kBosMax = 512;
    const size_t data_off = offsetof(USB_DESCRIPTOR_REQUEST, Data);
    std::vector<uint8_t> buf(data_off + kBosMax, 0);

    auto* req = reinterpret_cast<USB_DESCRIPTOR_REQUEST*>(buf.data());
    req->ConnectionIndex = port_num;
    req->SetupPacket.bmRequest = 0x80; // Device-to-host, Standard, Device
    req->SetupPacket.bRequest  = 0x06; // GET_DESCRIPTOR
    req->SetupPacket.wValue    = static_cast<USHORT>((USB_BOS_DESCRIPTOR_TYPE << 8) | 0);
    req->SetupPacket.wIndex    = 0;
    req->SetupPacket.wLength   = static_cast<USHORT>(kBosMax);

    DWORD ret = 0;
    if (!DeviceIoControl(hub_h, IOCTL_USB_GET_DESCRIPTOR_FROM_NODE_CONNECTION,
                         buf.data(), static_cast<DWORD>(buf.size()),
                         buf.data(), static_cast<DWORD>(buf.size()),
                         &ret, nullptr)) {
        return false;
    }
    if (ret < data_off + sizeof(USB_BOS_DESCRIPTOR)) return false;

    const uint8_t* bos_raw = buf.data() + data_off;
    const size_t avail = ret - data_off;
    const auto* bos = reinterpret_cast<const USB_BOS_DESCRIPTOR*>(bos_raw);
    if (bos->bDescriptorType != USB_BOS_DESCRIPTOR_TYPE || bos->bLength < sizeof(USB_BOS_DESCRIPTOR)) {
        return false;
    }
    const size_t total_len = std::min<size_t>(avail, bos->wTotalLength);

    size_t pos = bos->bLength;
    while (pos + 3 <= total_len) {
        uint8_t cap_len  = bos_raw[pos];
        uint8_t cap_type = bos_raw[pos + 1];
        uint8_t dev_cap  = bos_raw[pos + 2];
        if (cap_len < 3 || pos + cap_len > total_len) break;

        if (cap_type == 0x10 && dev_cap == USB_DEVICE_CAPABILITY_SUPERSPEEDPLUS_USB) {
            const size_t ssa_base = offsetof(USB_DEVICE_CAPABILITY_SUPERSPEEDPLUS_USB_DESCRIPTOR, bmSublinkSpeedAttr);
            if (cap_len < ssa_base + sizeof(USB_DEVICE_CAPABILITY_SUPERSPEEDPLUS_SPEED)) {
                pos += cap_len;
                continue;
            }
            const auto* ssp = reinterpret_cast<const USB_DEVICE_CAPABILITY_SUPERSPEEDPLUS_USB_DESCRIPTOR*>(bos_raw + pos);
            const size_t max_entries = (cap_len - ssa_base) / sizeof(USB_DEVICE_CAPABILITY_SUPERSPEEDPLUS_SPEED);
            const size_t attr_count  = std::min<size_t>(static_cast<size_t>(ssp->bmAttributes.SublinkSpeedAttrCount) + 1, max_entries);

            bool has_explicit_20g = false;
            bool has_10g_ssp      = false;
            bool has_10g_asym     = false;
            int  ssp_10g_rx_cnt   = 0;

            for (size_t i = 0; i < attr_count; ++i) {
                const auto& a = ssp->bmSublinkSpeedAttr[i];
                double mult = 1e-9;
                if (a.LaneSpeedExponent == USB_DEVICE_CAPABILITY_SUPERSPEEDPLUS_SPEED_LSE_GBPS)      mult = 1.0;
                else if (a.LaneSpeedExponent == USB_DEVICE_CAPABILITY_SUPERSPEEDPLUS_SPEED_LSE_MBPS) mult = 1e-3;
                else if (a.LaneSpeedExponent == USB_DEVICE_CAPABILITY_SUPERSPEEDPLUS_SPEED_LSE_KBPS) mult = 1e-6;
                double lane_gbps = static_cast<double>(a.LaneSpeedMantissa) * mult;

                if (lane_gbps >= 19.5) {
                    has_explicit_20g = true;
                }
                if (a.LinkProtocol == USB_DEVICE_CAPABILITY_SUPERSPEEDPLUS_SPEED_PROTOCOL_SSP && lane_gbps >= 9.5) {
                    has_10g_ssp = true;
                    if (a.SublinkTypeMode == USB_DEVICE_CAPABILITY_SUPERSPEEDPLUS_SPEED_MODE_ASYMMETRIC) {
                        has_10g_asym = true;
                    }
                    if (a.SublinkTypeDir == USB_DEVICE_CAPABILITY_SUPERSPEEDPLUS_SPEED_DIR_RX) {
                        ++ssp_10g_rx_cnt;
                    }
                }
            }

            uint16_t min_rx = ssp->wFunctionalitySupport.MinRxLaneCount;
            uint16_t min_tx = ssp->wFunctionalitySupport.MinTxLaneCount;
            if (has_explicit_20g) return true;
            if (bcd_usb >= 0x0320 && has_10g_ssp && (min_rx >= 2 || min_tx >= 2 || has_10g_asym || ssp_10g_rx_cnt >= 2)) {
                return true;
            }
        }
        pos += cap_len;
    }
    return false;
}

void probe_usb_active_speed(const CfgMgrApi& cm, const std::wstring& disk_inst_id, DiskInfo& info) {
    if (!cm.available() || disk_inst_id.empty()) return;

    std::wstring inst_mut = disk_inst_id;
    DevInst cur = 0;
    if (cm.locate_devnode(&cur, inst_mut.data(), kCmLocateDevNodeNormal) != kCrSuccess) return;

    for (int hop = 0; hop < 12; ++hop) {
        DevInst parent = 0;
        if (cm.get_parent(&parent, cur, 0) != kCrSuccess || parent == 0 || parent == cur) break;

        std::wstring parent_id = cm.get_device_id_w(parent);
        std::wstring hub_path  = cm.get_first_interface_path(kGuidDevInterfaceUsbHub, parent_id);
        if (!hub_path.empty()) {
            uint32_t port_num = 0;
            if (!cm.get_devnode_u32(cur, kDevpkeyDeviceAddress, port_num) || port_num == 0) {
                cur = parent;
                continue;
            }

            HANDLE hub_h = CreateFileW(hub_path.c_str(), GENERIC_WRITE | GENERIC_READ,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (hub_h == INVALID_HANDLE_VALUE) {
                hub_h = CreateFileW(hub_path.c_str(), GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            }
            if (hub_h == INVALID_HANDLE_VALUE) {
                hub_h = CreateFileW(hub_path.c_str(), 0,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            }
            if (hub_h == INVALID_HANDLE_VALUE) return;

            UsbSpeedClass speed = UsbSpeedClass::Unknown;
            uint16_t bcd_usb = 0;

            // 1. Query base active connection speed via IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX
            std::vector<uint8_t> ex_buf(2048, 0);
            auto* ex = reinterpret_cast<USB_NODE_CONNECTION_INFORMATION_EX*>(ex_buf.data());
            ex->ConnectionIndex = port_num;
            DWORD ret = 0;
            if (DeviceIoControl(hub_h, IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX,
                                ex_buf.data(), static_cast<DWORD>(ex_buf.size()),
                                ex_buf.data(), static_cast<DWORD>(ex_buf.size()),
                                &ret, nullptr)) {
                bcd_usb = ex->DeviceDescriptor.bcdUSB;
                switch (ex->Speed) {
                    case UsbLowSpeed:
                    case UsbFullSpeed:  speed = UsbSpeedClass::Usb11;     break;
                    case UsbHighSpeed:  speed = UsbSpeedClass::Usb20;     break;
                    case UsbSuperSpeed: speed = UsbSpeedClass::Usb32Gen1; break;
                    default: break;
                }
            }

            // 2. Refine active SuperSpeed / SuperSpeedPlus speed strictly via operating flags in EX_V2
            USB_NODE_CONNECTION_INFORMATION_EX_V2 v2{};
            v2.ConnectionIndex = port_num;
            v2.Length = sizeof(v2);
            v2.SupportedUsbProtocols.Usb110 = 1;
            v2.SupportedUsbProtocols.Usb200 = 1;
            v2.SupportedUsbProtocols.Usb300 = 1;
            if (DeviceIoControl(hub_h, IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX_V2,
                                &v2, sizeof(v2), &v2, sizeof(v2), &ret, nullptr)) {
                if (v2.Flags.DeviceIsOperatingAtSuperSpeedPlusOrHigher) {
                    speed = usb_bos_indicates_20gbps(hub_h, port_num, bcd_usb)
                                ? UsbSpeedClass::Usb32Gen2x2
                                : UsbSpeedClass::Usb32Gen2;
                } else if (v2.Flags.DeviceIsOperatingAtSuperSpeedOrHigher) {
                    speed = UsbSpeedClass::Usb32Gen1;
                }
                // Otherwise keep strictly the lower operating speed (USB 2.0 / USB 1.1) from EX
            }

            CloseHandle(hub_h);
            info.usb_active_speed = speed;
            return;
        }
        cur = parent;
    }
}

bool parse_sata_identify_words(const uint8_t data[512], DiskInfo& info, bool read_negotiated) {
    bool any_nonzero = false;
    bool all_ff = true;
    for (int i = 0; i < 512; ++i) {
        if (data[i] != 0x00) any_nonzero = true;
        if (data[i] != 0xFF) all_ff = false;
    }
    if (!any_nonzero || all_ff) return false;

    const uint16_t word76 = static_cast<uint16_t>(data[152]) | (static_cast<uint16_t>(data[153]) << 8);
    const uint16_t word77 = static_cast<uint16_t>(data[154]) | (static_cast<uint16_t>(data[155]) << 8);

    uint8_t max_gen = 0;
    if (word76 != 0x0000 && word76 != 0xFFFF) {
        if (word76 & (1u << 3))      max_gen = 3; // SATA III (6.0 Gb/s)
        else if (word76 & (1u << 2)) max_gen = 2; // SATA II  (3.0 Gb/s)
        else if (word76 & (1u << 1)) max_gen = 1; // SATA I   (1.5 Gb/s)
    }
    if (max_gen == 0) return false;

    info.sata_max_gen = max_gen;
    if (read_negotiated && word77 != 0x0000 && word77 != 0xFFFF) {
        uint8_t cur_gen = static_cast<uint8_t>((word77 >> 1) & 0x07);
        if (cur_gen >= 1 && cur_gen <= 3 && cur_gen <= max_gen) {
            info.sata_cur_gen = cur_gen;
        }
    }
    return true;
}

void probe_sata_identify_link(int disk_number, DiskInfo& info) {
    const bool is_usb_sata = (info.interface_kind == InterfaceKind::USB_SATA);
    const bool read_negotiated = !is_usb_sata;

    wchar_t wpath[64];
    swprintf(wpath, 64, L"\\\\.\\PhysicalDrive%d", disk_number);
    HANDLE h = CreateFileW(wpath, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;

    auto try_ata_pt = [&]() -> bool {
        struct AtaIdBuf {
            ATA_PASS_THROUGH_EX header;
            uint8_t data[512];
        };
        AtaIdBuf buf{};
        buf.header.Length = sizeof(ATA_PASS_THROUGH_EX);
        buf.header.AtaFlags = ATA_FLAGS_DATA_IN;
        buf.header.DataTransferLength = 512;
        buf.header.TimeOutValue = 5;
        buf.header.DataBufferOffset = offsetof(AtaIdBuf, data);
        buf.header.CurrentTaskFile[6] = 0xEC; // ATA IDENTIFY DEVICE

        DWORD ret = 0;
        if (DeviceIoControl(h, IOCTL_ATA_PASS_THROUGH, &buf, sizeof(buf), &buf, sizeof(buf), &ret, nullptr)) {
            if ((buf.header.CurrentTaskFile[6] & 0x01) == 0) {
                return parse_sata_identify_words(buf.data, info, read_negotiated);
            }
        }
        return false;
    };

    auto try_smart_id = [&]() -> bool {
        SENDCMDINPARAMS in_params{};
        in_params.cBufferSize = 512;
        in_params.irDriveRegs.bSectorCountReg  = 1;
        in_params.irDriveRegs.bSectorNumberReg = 1;
        in_params.irDriveRegs.bDriveHeadReg    = 0xA0 | ((disk_number & 1) << 4);
        in_params.irDriveRegs.bCommandReg      = ID_CMD; // 0xEC
        in_params.bDriveNumber                 = static_cast<BYTE>(disk_number);

        uint8_t out_buf[sizeof(SENDCMDOUTPARAMS) + 512] = {};
        DWORD ret = 0;
        if (DeviceIoControl(h, SMART_RCV_DRIVE_DATA, &in_params, sizeof(in_params),
                            out_buf, sizeof(out_buf), &ret, nullptr)) {
            const auto* outp = reinterpret_cast<const SENDCMDOUTPARAMS*>(out_buf);
            return parse_sata_identify_words(outp->bBuffer, info, read_negotiated);
        }
        return false;
    };

    auto try_sat16 = [&]() -> bool {
        struct ScsiSatIdBuf {
            SCSI_PASS_THROUGH spt;
            uint8_t sense[32];
            uint8_t data[512];
        };
        ScsiSatIdBuf sbuf{};
        sbuf.spt.Length             = sizeof(SCSI_PASS_THROUGH);
        sbuf.spt.CdbLength          = 16;
        sbuf.spt.SenseInfoLength    = sizeof(sbuf.sense);
        sbuf.spt.DataIn             = SCSI_IOCTL_DATA_IN;
        sbuf.spt.DataTransferLength = 512;
        sbuf.spt.TimeOutValue       = 5;
        sbuf.spt.DataBufferOffset   = offsetof(ScsiSatIdBuf, data);
        sbuf.spt.SenseInfoOffset    = offsetof(ScsiSatIdBuf, sense);
        sbuf.spt.Cdb[0]  = 0x85;      // SAT ATA PASS-THROUGH (16)
        sbuf.spt.Cdb[1]  = (4 << 1);  // PIO Data-In
        sbuf.spt.Cdb[2]  = 0x0E;      // T_DIR=1, BYT_BLOK=1, T_LENGTH=2
        sbuf.spt.Cdb[6]  = 0x01;      // Sector count = 1
        sbuf.spt.Cdb[14] = 0xEC;      // ATA IDENTIFY DEVICE

        DWORD ret = 0;
        if (DeviceIoControl(h, IOCTL_SCSI_PASS_THROUGH, &sbuf, sizeof(sbuf), &sbuf, sizeof(sbuf), &ret, nullptr)) {
            return parse_sata_identify_words(sbuf.data, info, read_negotiated);
        }
        return false;
    };

    auto try_sat12 = [&]() -> bool {
        struct ScsiSatIdBuf {
            SCSI_PASS_THROUGH spt;
            uint8_t sense[32];
            uint8_t data[512];
        };
        ScsiSatIdBuf sbuf{};
        sbuf.spt.Length             = sizeof(SCSI_PASS_THROUGH);
        sbuf.spt.CdbLength          = 12;
        sbuf.spt.SenseInfoLength    = sizeof(sbuf.sense);
        sbuf.spt.DataIn             = SCSI_IOCTL_DATA_IN;
        sbuf.spt.DataTransferLength = 512;
        sbuf.spt.TimeOutValue       = 5;
        sbuf.spt.DataBufferOffset   = offsetof(ScsiSatIdBuf, data);
        sbuf.spt.SenseInfoOffset    = offsetof(ScsiSatIdBuf, sense);
        sbuf.spt.Cdb[0] = 0xA1;       // SAT ATA PASS-THROUGH (12)
        sbuf.spt.Cdb[1] = (4 << 1);   // PIO Data-In
        sbuf.spt.Cdb[2] = 0x0E;       // T_DIR=1, BYT_BLOK=1, T_LENGTH=2
        sbuf.spt.Cdb[4] = 0x01;       // Sector count = 1
        sbuf.spt.Cdb[9] = 0xEC;       // ATA IDENTIFY DEVICE

        DWORD ret = 0;
        if (DeviceIoControl(h, IOCTL_SCSI_PASS_THROUGH, &sbuf, sizeof(sbuf), &sbuf, sizeof(sbuf), &ret, nullptr)) {
            return parse_sata_identify_words(sbuf.data, info, read_negotiated);
        }
        return false;
    };

    if (is_usb_sata) {
        if (!try_sat16()) {
            if (!try_sat12()) {
                try_ata_pt();
            }
        }
    } else {
        if (!try_ata_pt()) {
            if (!try_smart_id()) {
                try_sat16();
            }
        }
    }

    CloseHandle(h);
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

    // 0. Build PhysicalDriveN -> PnP Instance ID map via dynamic cfgmgr32.dll (graceful fallback on WinPE)
    const CfgMgrApi& cm_api = get_cfgmgr_api();
    const std::map<int, std::wstring> disk_inst_ids = cm_api.map_physical_disks_to_instance_ids();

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

        // Probe hardware native specification & active operating link (100% user-mode, graceful fallback)
        {
            auto inst_it = disk_inst_ids.find(dn);
            const std::wstring& inst_id = (inst_it != disk_inst_ids.end()) ? inst_it->second : std::wstring{};

            if (info.interface_kind == InterfaceKind::NVMe) {
                probe_nvme_pcie_and_tunnel(cm_api, inst_id, info);
            } else if (is_usb_interface(info.interface_kind)) {
                probe_usb_active_speed(cm_api, inst_id, info);
                if (info.interface_kind == InterfaceKind::USB_SATA) {
                    probe_sata_identify_link(dn, info);
                }
            } else if (info.interface_kind == InterfaceKind::SATA) {
                probe_sata_identify_link(dn, info);
            }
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
