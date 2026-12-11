#pragma once

#include "core/types.h"
#include <vector>

namespace md {

class DeviceManager {
public:
    // Scans all physical drives (PhysicalDrive0..31), detects interface (SATA/NVMe/USB),
    // maps mounted volumes/space, and flags OS/WinPE/Self-boot disks for permanent protection.
    static std::vector<DiskInfo> enumerate_disks();

    // Returns true if the current process is running with Administrator privileges.
    static bool is_running_as_admin();

    // Returns true if running inside Windows PE (e.g., Sergei Strelec Win10PE).
    static bool is_winpe_environment();
};

} // namespace md
