#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

#ifndef MONKEYDISK_VERSION_MAJOR
#define MONKEYDISK_VERSION_MAJOR 2
#endif
#ifndef MONKEYDISK_VERSION_MINOR
#define MONKEYDISK_VERSION_MINOR 2
#endif
#ifndef MONKEYDISK_VERSION_PATCH
#define MONKEYDISK_VERSION_PATCH 0
#endif
#ifndef MONKEYDISK_VERSION_STR
#define MONKEYDISK_VERSION_STR "2.2.0"
#endif

namespace md {

inline constexpr const char* kAppVersion       = MONKEYDISK_VERSION_STR;
inline constexpr const char* kAppCodename      = "Little Punch";
inline constexpr const char* kRepoUrl          = "https://github.com/monkeproxy/MonkeyDisk";
inline constexpr const char* kReleasesUrl      = "https://github.com/monkeproxy/MonkeyDisk/releases";
inline constexpr const char* kLatestReleaseUrl = "https://github.com/monkeproxy/MonkeyDisk/releases/latest";
inline constexpr const char* kIssuesUrl        = "https://github.com/monkeproxy/MonkeyDisk/issues";
inline constexpr const char* kInstagramUrl     = "https://www.instagram.com/pedroinfonotebooks/";

struct SemVer {
    int  major = 0;
    int  minor = 0;
    int  patch = 0;
    bool valid = false;

    static SemVer current();
    static SemVer parse(const std::string& tag);

    bool operator>(const SemVer& other) const;
    bool operator==(const SemVer& other) const;

    std::string to_string() const;
    std::string to_vstring() const;
};

enum class UpdateStatus : uint8_t {
    Idle = 0,
    Checking,
    UpToDate,
    UpdateAvailable,
    Error,
};

struct UpdateInfo {
    UpdateStatus status       = UpdateStatus::Idle;
    bool         from_startup = false;
    std::string  current_version;
    std::string  latest_version;
    std::string  release_url;
    std::string  error_detail;
};

// Ensures a URL belongs strictly to https://github.com/monkeproxy/MonkeyDisk/
// and contains no whitespace or control characters before ShellExecuteW.
bool is_trusted_release_url(const std::string& url);

// Asynchronous GitHub Releases update checker using dynamically loaded winhttp.dll.
// Keeps MonkeyDisk's native DLL import table untouched and degrades gracefully offline / on WinPE.
class UpdateChecker {
public:
    UpdateChecker();
    ~UpdateChecker();

    UpdateChecker(const UpdateChecker&) = delete;
    UpdateChecker& operator=(const UpdateChecker&) = delete;

    // Starts an asynchronous check if none is currently running.
    // Pass is_startup=true for the automatic startup check.
    // Returns true if a new check was launched.
    bool start_check(bool is_startup = false);

    // Thread-safe snapshot of the current update check state.
    UpdateInfo snapshot() const;

    // Quick thread-safe status query.
    bool is_checking() const;

    // Cancels any in-flight request, joins the worker thread, and releases winhttp.dll.
    void shutdown();

private:
    struct WinHttpApi;

    void worker_run();
    void close_active_handles();
    void set_active_handle(void*& slot, void* new_handle);

    mutable std::mutex state_mtx_;
    UpdateInfo         info_;

    std::mutex       lifecycle_mtx_;
    std::thread      worker_;
    std::atomic<bool> checking_{false};
    std::atomic<bool> cancel_requested_{false};
    bool             shutting_down_ = false;

    // Active WinHTTP handles protected by handle_mtx_ so shutdown() can abort blocking calls safely.
    std::mutex handle_mtx_;
    void*      h_session_ = nullptr;
    void*      h_connect_ = nullptr;
    void*      h_request_ = nullptr;
    void*      winhttp_module_ = nullptr;
    WinHttpApi* api_ = nullptr;
};

} // namespace md
