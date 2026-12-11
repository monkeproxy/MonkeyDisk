#pragma once

#include "core/types.h"
#include <mutex>
#include <string>

namespace md {

class SafetyGuard {
public:
    SafetyGuard() = default;

    // Generates a fresh human-readable random confirmation code (e.g. "K7M-49P").
    static std::string generate_confirmation_code();

    // Verifies user input against expected code (case-insensitive, ignores spaces/hyphens).
    static bool verify_code(const std::string& input, const std::string& expected);

    // Returns true if destructive bench tests are currently authorized for this exact disk.
    bool is_unlocked_for(const DiskInfo& disk) const;

    // Immediately revokes any destructive authorization (called on disk switch or manual lock).
    void relock();

    // Authorizes destructive bench mode for `disk` after confirming code.
    // If `wipe_partitions` is true, locks/dismounts volumes and clears partition layout first.
    bool authorize_destructive(const DiskInfo& disk,
                               const std::string& user_code,
                               const std::string& expected_code,
                               bool wipe_partitions,
                               std::string& out_message);

    // Locks & dismounts all volumes on a disk, then clears MBR/GPT layout.
    static bool lock_dismount_and_clean(const DiskInfo& disk, std::string& out_error);

    // Sends a full-disk TRIM (DSM Deallocate) command to return an SSD to a clean state.
    static bool send_full_disk_trim(const DiskInfo& disk, std::string& out_error);

private:
    mutable std::mutex mtx_;
    bool unlocked_ = false;
    int unlocked_disk_number_ = -1;
    std::string unlocked_serial_;
    uint64_t unlocked_total_bytes_ = 0;
};

} // namespace md
