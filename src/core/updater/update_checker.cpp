#include "core/updater/update_checker.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <limits>
#include <string>

namespace md {

namespace {

constexpr const char* kTrustedPrefix = "https://github.com/monkeproxy/MonkeyDisk/";
constexpr int         kHttpTimeoutMs = 3500;

std::string wide_to_utf8(const std::wstring& ws) {
    if (ws.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

std::string trim_ascii(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

bool parse_non_negative_int(const std::string& s, int& out) {
    if (s.empty()) return false;
    long long val = 0;
    for (char ch : s) {
        if (ch < '0' || ch > '9') return false;
        val = val * 10 + (ch - '0');
        if (val > std::numeric_limits<int>::max()) return false;
    }
    out = static_cast<int>(val);
    return true;
}

} // namespace

struct UpdateChecker::WinHttpApi {
    using FnOpen            = HINTERNET(WINAPI*)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
    using FnConnect         = HINTERNET(WINAPI*)(HINTERNET, LPCWSTR, INTERNET_PORT, DWORD);
    using FnOpenRequest     = HINTERNET(WINAPI*)(HINTERNET, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR*, DWORD);
    using FnSetOption       = BOOL(WINAPI*)(HINTERNET, DWORD, LPVOID, DWORD);
    using FnSetTimeouts     = BOOL(WINAPI*)(HINTERNET, int, int, int, int);
    using FnSendRequest     = BOOL(WINAPI*)(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
    using FnReceiveResponse = BOOL(WINAPI*)(HINTERNET, LPVOID);
    using FnQueryHeaders    = BOOL(WINAPI*)(HINTERNET, DWORD, LPCWSTR, LPVOID, LPDWORD, LPDWORD);
    using FnCloseHandle     = BOOL(WINAPI*)(HINTERNET);

    FnOpen            open             = nullptr;
    FnConnect         connect          = nullptr;
    FnOpenRequest     open_request     = nullptr;
    FnSetOption       set_option       = nullptr;
    FnSetTimeouts     set_timeouts     = nullptr;
    FnSendRequest     send_request     = nullptr;
    FnReceiveResponse receive_response = nullptr;
    FnQueryHeaders    query_headers    = nullptr;
    FnCloseHandle     close_handle     = nullptr;

    template <typename Fn>
    static Fn resolve_proc(HMODULE mod, const char* name) {
        return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(mod, name)));
    }

    bool load(HMODULE mod) {
        if (!mod) return false;
        open             = resolve_proc<FnOpen>(mod, "WinHttpOpen");
        connect          = resolve_proc<FnConnect>(mod, "WinHttpConnect");
        open_request     = resolve_proc<FnOpenRequest>(mod, "WinHttpOpenRequest");
        set_option       = resolve_proc<FnSetOption>(mod, "WinHttpSetOption");
        set_timeouts     = resolve_proc<FnSetTimeouts>(mod, "WinHttpSetTimeouts");
        send_request     = resolve_proc<FnSendRequest>(mod, "WinHttpSendRequest");
        receive_response = resolve_proc<FnReceiveResponse>(mod, "WinHttpReceiveResponse");
        query_headers    = resolve_proc<FnQueryHeaders>(mod, "WinHttpQueryHeaders");
        close_handle     = resolve_proc<FnCloseHandle>(mod, "WinHttpCloseHandle");
        return open && connect && open_request && set_option && set_timeouts &&
               send_request && receive_response && query_headers && close_handle;
    }
};

// =============================================================================
// SemVer
// =============================================================================
SemVer SemVer::current() {
    SemVer v;
    v.major = MONKEYDISK_VERSION_MAJOR;
    v.minor = MONKEYDISK_VERSION_MINOR;
    v.patch = MONKEYDISK_VERSION_PATCH;
    v.valid = true;
    return v;
}

SemVer SemVer::parse(const std::string& raw_tag) {
    SemVer out;
    std::string s = trim_ascii(raw_tag);
    if (s.empty()) return out;

    if (s[0] == 'v' || s[0] == 'V') {
        s.erase(s.begin());
    }
    if (s.empty()) return out;

    // Ignore pre-release / build-metadata tags (-rc, -beta, -alpha, -preview, etc.)
    if (s.find('-') != std::string::npos || s.find('+') != std::string::npos) {
        return out;
    }

    size_t d1 = s.find('.');
    if (d1 == std::string::npos) return out;
    size_t d2 = s.find('.', d1 + 1);
    if (d2 == std::string::npos) return out;
    if (s.find('.', d2 + 1) != std::string::npos) return out;

    int maj = 0, min = 0, pat = 0;
    if (!parse_non_negative_int(s.substr(0, d1), maj) ||
        !parse_non_negative_int(s.substr(d1 + 1, d2 - d1 - 1), min) ||
        !parse_non_negative_int(s.substr(d2 + 1), pat)) {
        return out;
    }

    out.major = maj;
    out.minor = min;
    out.patch = pat;
    out.valid = true;
    return out;
}

bool SemVer::operator>(const SemVer& o) const {
    if (major != o.major) return major > o.major;
    if (minor != o.minor) return minor > o.minor;
    return patch > o.patch;
}

bool SemVer::operator==(const SemVer& o) const {
    return major == o.major && minor == o.minor && patch == o.patch;
}

std::string SemVer::to_string() const {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%d.%d.%d", major, minor, patch);
    return std::string(buf);
}

std::string SemVer::to_vstring() const {
    return "v" + to_string();
}

// =============================================================================
// URL validation
// =============================================================================
bool is_trusted_release_url(const std::string& url) {
    const size_t prefix_len = std::char_traits<char>::length(kTrustedPrefix);
    if (url.size() < prefix_len) return false;
    if (url.compare(0, prefix_len, kTrustedPrefix) != 0) return false;
    for (unsigned char ch : url) {
        if (ch <= 0x20 || ch >= 0x7F || ch == '"' || ch == '\'' || ch == '<' || ch == '>' || ch == '\\') {
            return false;
        }
    }
    return true;
}

// =============================================================================
// UpdateChecker
// =============================================================================
UpdateChecker::UpdateChecker() {
    info_.status          = UpdateStatus::Idle;
    info_.current_version = SemVer::current().to_vstring();
    info_.release_url     = kLatestReleaseUrl;
}

UpdateChecker::~UpdateChecker() {
    shutdown();
}

bool UpdateChecker::start_check(bool is_startup) {
    std::lock_guard<std::mutex> lk(lifecycle_mtx_);
    if (shutting_down_ || checking_.load()) {
        return false;
    }

    if (worker_.joinable()) {
        worker_.join();
    }

    cancel_requested_.store(false);
    checking_.store(true);

    {
        std::lock_guard<std::mutex> slk(state_mtx_);
        info_.status          = UpdateStatus::Checking;
        info_.from_startup    = is_startup;
        info_.current_version = SemVer::current().to_vstring();
        info_.error_detail.clear();
    }

    worker_ = std::thread(&UpdateChecker::worker_run, this);
    return true;
}

UpdateInfo UpdateChecker::snapshot() const {
    std::lock_guard<std::mutex> lk(state_mtx_);
    return info_;
}

bool UpdateChecker::is_checking() const {
    return checking_.load();
}

void UpdateChecker::set_active_handle(void*& slot, void* new_handle) {
    void* old_handle = nullptr;
    WinHttpApi::FnCloseHandle close_fn = nullptr;
    {
        std::lock_guard<std::mutex> lk(handle_mtx_);
        old_handle = slot;
        slot       = new_handle;
        if (api_) close_fn = api_->close_handle;
    }
    if (old_handle && close_fn) {
        close_fn(static_cast<HINTERNET>(old_handle));
    }
}

void UpdateChecker::close_active_handles() {
    void* req  = nullptr;
    void* conn = nullptr;
    void* sess = nullptr;
    WinHttpApi::FnCloseHandle close_fn = nullptr;
    {
        std::lock_guard<std::mutex> lk(handle_mtx_);
        req  = h_request_; h_request_ = nullptr;
        conn = h_connect_; h_connect_ = nullptr;
        sess = h_session_; h_session_ = nullptr;
        if (api_) close_fn = api_->close_handle;
    }
    if (close_fn) {
        if (req)  close_fn(static_cast<HINTERNET>(req));
        if (conn) close_fn(static_cast<HINTERNET>(conn));
        if (sess) close_fn(static_cast<HINTERNET>(sess));
    }
}

void UpdateChecker::shutdown() {
    std::thread to_join;
    {
        std::lock_guard<std::mutex> lk(lifecycle_mtx_);
        shutting_down_ = true;
        cancel_requested_.store(true);
        close_active_handles();
        if (worker_.joinable()) {
            to_join = std::move(worker_);
        }
    }
    if (to_join.joinable()) {
        to_join.join();
    }
    close_active_handles();

    HMODULE mod_to_free = nullptr;
    WinHttpApi* api_to_del = nullptr;
    {
        std::lock_guard<std::mutex> lk(handle_mtx_);
        mod_to_free     = static_cast<HMODULE>(winhttp_module_);
        winhttp_module_ = nullptr;
        api_to_del      = api_;
        api_            = nullptr;
    }
    delete api_to_del;
    if (mod_to_free) {
        FreeLibrary(mod_to_free);
    }
}

void UpdateChecker::worker_run() {
    auto finish_with = [&](UpdateStatus status,
                           const std::string& latest_ver,
                           const std::string& rel_url,
                           const std::string& err) {
        close_active_handles();
        if (!cancel_requested_.load()) {
            std::lock_guard<std::mutex> slk(state_mtx_);
            info_.status          = status;
            info_.current_version = SemVer::current().to_vstring();
            if (!latest_ver.empty()) {
                info_.latest_version = latest_ver;
            }
            if (!rel_url.empty() && is_trusted_release_url(rel_url)) {
                info_.release_url = rel_url;
            } else if (info_.release_url.empty()) {
                info_.release_url = kLatestReleaseUrl;
            }
            info_.error_detail = err;
        }
        checking_.store(false);
    };

    // 1. Dynamically load winhttp.dll (keeps MonkeyDisk's 9-DLL import table untouched)
    WinHttpApi* api = nullptr;
    {
        std::lock_guard<std::mutex> lk(handle_mtx_);
        if (!api_) {
            HMODULE mod = LoadLibraryExW(L"winhttp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!mod) {
                mod = LoadLibraryW(L"winhttp.dll");
            }
            if (mod) {
                auto* loaded = new WinHttpApi();
                if (loaded->load(mod)) {
                    winhttp_module_ = mod;
                    api_            = loaded;
                } else {
                    delete loaded;
                    FreeLibrary(mod);
                }
            }
        }
        api = api_;
    }

    if (!api) {
        finish_with(UpdateStatus::Error, "", kLatestReleaseUrl, "winhttp.dll indisponível");
        return;
    }
    if (cancel_requested_.load()) {
        close_active_handles();
        checking_.store(false);
        return;
    }

    // 2. Open WinHTTP session (auto proxy first, fallback to no-proxy for minimal WinPE)
    std::wstring ua = utf8_to_wide(std::string("MonkeyDisk/") + kAppVersion + " (+https://github.com/monkeproxy/MonkeyDisk)");
    HINTERNET sess = api->open(ua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!sess) {
        sess = api->open(ua.c_str(), WINHTTP_ACCESS_TYPE_NO_PROXY,
                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!sess) {
        finish_with(UpdateStatus::Error, "", kLatestReleaseUrl, "Falha ao abrir sessão WinHTTP");
        return;
    }
    set_active_handle(h_session_, sess);

    api->set_timeouts(sess, kHttpTimeoutMs, kHttpTimeoutMs, kHttpTimeoutMs, kHttpTimeoutMs);

    // Ensure modern TLS (1.2 / 1.3); gracefully ignore if TLS 1.3 flag isn't supported on older Win10/WinPE
    DWORD tls_12_13 = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!api->set_option(sess, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls_12_13, sizeof(tls_12_13))) {
        DWORD tls_12 = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        api->set_option(sess, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls_12, sizeof(tls_12));
    }

    if (cancel_requested_.load()) {
        close_active_handles();
        checking_.store(false);
        return;
    }

    // 3. Connect to github.com:443
    HINTERNET conn = api->connect(sess, L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!conn) {
        finish_with(UpdateStatus::Error, "", kLatestReleaseUrl, "Falha ao conectar ao GitHub");
        return;
    }
    set_active_handle(h_connect_, conn);

    // 4. Query /monkeproxy/MonkeyDisk/releases/latest without auto-redirect to read Location header
    auto query_redirect_location = [&](const wchar_t* verb, DWORD& out_status, std::string& out_loc) -> bool {
        out_status = 0;
        out_loc.clear();

        if (cancel_requested_.load()) return false;

        HINTERNET req = api->open_request(
            conn, verb, L"/monkeproxy/MonkeyDisk/releases/latest",
            nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
            WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH);
        if (!req) return false;
        set_active_handle(h_request_, req);

        DWORD disable_redirects = WINHTTP_DISABLE_REDIRECTS;
        api->set_option(req, WINHTTP_OPTION_DISABLE_FEATURE, &disable_redirects, sizeof(disable_redirects));

        BOOL ok = api->send_request(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                    WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
        if (!ok || cancel_requested_.load()) {
            set_active_handle(h_request_, nullptr);
            return false;
        }

        ok = api->receive_response(req, nullptr);
        if (!ok || cancel_requested_.load()) {
            set_active_handle(h_request_, nullptr);
            return false;
        }

        DWORD status_code = 0;
        DWORD status_size = sizeof(status_code);
        if (!api->query_headers(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_size,
                                WINHTTP_NO_HEADER_INDEX)) {
            set_active_handle(h_request_, nullptr);
            return false;
        }
        out_status = status_code;

        if (status_code == 301 || status_code == 302 || status_code == 303 ||
            status_code == 307 || status_code == 308) {
            DWORD loc_bytes = 0;
            api->query_headers(req, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                               nullptr, &loc_bytes, WINHTTP_NO_HEADER_INDEX);
            if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && loc_bytes > sizeof(wchar_t)) {
                std::wstring loc_w(loc_bytes / sizeof(wchar_t), L'\0');
                if (api->query_headers(req, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                                       loc_w.data(), &loc_bytes, WINHTTP_NO_HEADER_INDEX)) {
                    size_t wlen = loc_bytes / sizeof(wchar_t);
                    while (wlen > 0 && loc_w[wlen - 1] == L'\0') --wlen;
                    loc_w.resize(wlen);
                    out_loc = trim_ascii(wide_to_utf8(loc_w));
                }
            }
        }

        set_active_handle(h_request_, nullptr);
        return true;
    };

    DWORD status_code = 0;
    std::string location;
    bool ok = query_redirect_location(L"HEAD", status_code, location);

    // Fallback to GET (still with redirects disabled) if a proxy rejects HEAD
    if (!cancel_requested_.load() && (!ok || location.empty())) {
        ok = query_redirect_location(L"GET", status_code, location);
    }

    if (cancel_requested_.load()) {
        close_active_handles();
        checking_.store(false);
        return;
    }

    if (!ok || location.empty()) {
        finish_with(UpdateStatus::Error, "", kLatestReleaseUrl, "GitHub inacessível ou sem resposta válida");
        return;
    }

    // Normalize relative Location if GitHub ever returns a path-only redirect
    if (location.rfind("/monkeproxy/MonkeyDisk/", 0) == 0) {
        location = "https://github.com" + location;
    }

    if (!is_trusted_release_url(location)) {
        finish_with(UpdateStatus::Error, "", kLatestReleaseUrl, "Redirecionamento fora do repositório oficial");
        return;
    }

    // Extract tag from .../releases/tag/<tag>
    const std::string marker = "/releases/tag/";
    size_t pos = location.find(marker);
    if (pos == std::string::npos) {
        // Repo has no published release tag yet -> treat current build as up-to-date
        finish_with(UpdateStatus::UpToDate, SemVer::current().to_vstring(), kLatestReleaseUrl, "");
        return;
    }

    size_t tag_start = pos + marker.size();
    size_t tag_end   = location.find_first_of("/?#", tag_start);
    std::string tag  = (tag_end == std::string::npos)
                           ? location.substr(tag_start)
                           : location.substr(tag_start, tag_end - tag_start);

    SemVer remote = SemVer::parse(tag);
    SemVer local  = SemVer::current();

    if (!remote.valid) {
        // Pre-release or non-SemVer tag: never prompt end users for test versions
        finish_with(UpdateStatus::UpToDate, local.to_vstring(), kLatestReleaseUrl, "");
        return;
    }

    if (remote > local) {
        finish_with(UpdateStatus::UpdateAvailable, remote.to_vstring(), location, "");
    } else {
        finish_with(UpdateStatus::UpToDate, remote.to_vstring(), kLatestReleaseUrl, "");
    }
}

} // namespace md
