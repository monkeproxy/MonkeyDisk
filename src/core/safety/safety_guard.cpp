#include "core/safety/safety_guard.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <random>
#include <vector>

namespace md {

namespace {

std::string normalize_code(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    return out;
}

} // namespace

std::string SafetyGuard::generate_confirmation_code() {
    static const char alphabet[] = "ABCDEFGHJKMNPQRSTUVWXYZ23456789"; // excludes 0,O,1,I,L
    constexpr size_t N = sizeof(alphabet) - 1;
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<size_t> dist(0, N - 1);

    std::string code;
    code.reserve(7);
    for (int i = 0; i < 6; ++i) {
        if (i == 3) code.push_back('-');
        code.push_back(alphabet[dist(gen)]);
    }
    return code;
}

bool SafetyGuard::verify_code(const std::string& input, const std::string& expected) {
    if (expected.empty()) return false;
    return normalize_code(input) == normalize_code(expected);
}

bool SafetyGuard::is_unlocked_for(const DiskInfo& disk) const {
    if (disk.is_permanently_protected()) return false;
    std::lock_guard<std::mutex> lk(mtx_);
    return unlocked_ &&
           unlocked_disk_number_ == disk.disk_number &&
           unlocked_serial_ == disk.serial &&
           unlocked_total_bytes_ == disk.total_bytes;
}

void SafetyGuard::relock() {
    std::lock_guard<std::mutex> lk(mtx_);
    unlocked_ = false;
    unlocked_disk_number_ = -1;
    unlocked_serial_.clear();
    unlocked_total_bytes_ = 0;
}

bool SafetyGuard::authorize_destructive(const DiskInfo& disk,
                                        const std::string& user_code,
                                        const std::string& expected_code,
                                        bool wipe_partitions,
                                        std::string& out_message) {
    if (disk.is_permanently_protected()) {
        out_message = "BLOQUEIO PERMANENTE: Este disco contém o Windows em execução, o WinPE (X:) ou o próprio pendrive do MonkeyDisk.";
        return false;
    }
    if (!verify_code(user_code, expected_code)) {
        out_message = "Código de confirmação incorreto. Nenhuma alteração foi feita.";
        return false;
    }

    if (wipe_partitions) {
        std::string clean_err;
        if (!lock_dismount_and_clean(disk, clean_err)) {
            out_message = "Falha ao limpar/formatar o disco: " + clean_err;
            return false;
        }
    }

    {
        std::lock_guard<std::mutex> lk(mtx_);
        unlocked_ = true;
        unlocked_disk_number_ = disk.disk_number;
        unlocked_serial_ = disk.serial;
        unlocked_total_bytes_ = disk.total_bytes;
    }

    out_message = wipe_partitions
        ? "Partições limpas e Modo Bancada (Destrutivo) liberado para este SSD."
        : "Modo Bancada (Destrutivo) liberado para este SSD.";
    return true;
}

bool SafetyGuard::lock_dismount_and_clean(const DiskInfo& disk, std::string& out_error) {
    if (disk.is_permanently_protected()) {
        out_error = "Disco protegido permanentemente.";
        return false;
    }

    // 1. Lock & dismount all mounted volumes belonging to this disk
    std::vector<HANDLE> locked_vols;
    for (const auto& vol : disk.volumes) {
        if (vol.letter.size() < 2) continue;
        wchar_t vpath[16];
        swprintf(vpath, 16, L"\\\\.\\%c:", static_cast<wchar_t>(vol.letter[0]));
        HANDLE vh = CreateFileW(vpath, GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (vh != INVALID_HANDLE_VALUE) {
            DWORD br = 0;
            DeviceIoControl(vh, FSCTL_LOCK_VOLUME, nullptr, 0, nullptr, 0, &br, nullptr);
            DeviceIoControl(vh, FSCTL_DISMOUNT_VOLUME, nullptr, 0, nullptr, 0, &br, nullptr);
            locked_vols.push_back(vh);
        }
    }

    // 2. Open raw physical drive for write
    wchar_t dpath[64];
    swprintf(dpath, 64, L"\\\\.\\PhysicalDrive%d", disk.disk_number);
    HANDLE dh = CreateFileW(dpath, GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                            OPEN_EXISTING, FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, nullptr);
    if (dh == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        for (HANDLE vh : locked_vols) CloseHandle(vh);
        out_error = "Não foi possível abrir o disco para escrita (erro Win32 " + std::to_string(err) + "). Feche janelas usando este disco.";
        return false;
    }

    // 3. Delete drive layout via IOCTL
    DWORD br = 0;
    DeviceIoControl(dh, IOCTL_DISK_DELETE_DRIVE_LAYOUT, nullptr, 0, nullptr, 0, &br, nullptr);

    // 4. Zero first 1 MB (MBR + primary GPT) and last 1 MB (backup GPT)
    constexpr DWORD wipe_size = 1024 * 1024;
    void* zbuf = VirtualAlloc(nullptr, wipe_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    bool write_ok = true;
    if (zbuf) {
        LARGE_INTEGER pos{};
        pos.QuadPart = 0;
        SetFilePointerEx(dh, pos, nullptr, FILE_BEGIN);
        DWORD written = 0;
        if (!WriteFile(dh, zbuf, wipe_size, &written, nullptr)) {
            DWORD err = GetLastError();
            out_error = "Falha ao zerar início do disco (erro Win32 " + std::to_string(err) + ").";
            write_ok = false;
        }
        if (write_ok && disk.total_bytes > wipe_size * 2) {
            pos.QuadPart = static_cast<LONGLONG>((disk.total_bytes - wipe_size) & ~4095ULL);
            SetFilePointerEx(dh, pos, nullptr, FILE_BEGIN);
            WriteFile(dh, zbuf, wipe_size, &written, nullptr);
        }
        VirtualFree(zbuf, 0, MEM_RELEASE);
    }

    DeviceIoControl(dh, IOCTL_DISK_UPDATE_PROPERTIES, nullptr, 0, nullptr, 0, &br, nullptr);
    CloseHandle(dh);
    for (HANDLE vh : locked_vols) CloseHandle(vh);

    return write_ok;
}

bool SafetyGuard::send_full_disk_trim(const DiskInfo& disk, std::string& out_error) {
    if (disk.is_permanently_protected()) {
        out_error = "Disco protegido permanentemente.";
        return false;
    }

    wchar_t dpath[64];
    swprintf(dpath, 64, L"\\\\.\\PhysicalDrive%d", disk.disk_number);
    HANDLE dh = CreateFileW(dpath, GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (dh == INVALID_HANDLE_VALUE) {
        out_error = "Não foi possível abrir o disco para enviar TRIM.";
        return false;
    }

    struct TrimPayload {
        DEVICE_MANAGE_DATA_SET_ATTRIBUTES header;
        DEVICE_DATA_SET_RANGE range;
    };
    TrimPayload p{};
    p.header.Size = sizeof(DEVICE_MANAGE_DATA_SET_ATTRIBUTES);
    p.header.Action = DeviceDsmAction_Trim;
#ifndef DEVICE_DSM_FLAG_TRIM_NOT_FS_ALLOCATED
#define DEVICE_DSM_FLAG_TRIM_NOT_FS_ALLOCATED 0x80000000
#endif
    p.header.Flags = DEVICE_DSM_FLAG_TRIM_NOT_FS_ALLOCATED;
    p.header.ParameterBlockOffset = 0;
    p.header.ParameterBlockLength = 0;
    p.header.DataSetRangesOffset = offsetof(TrimPayload, range);
    p.header.DataSetRangesLength = sizeof(DEVICE_DATA_SET_RANGE);
    p.range.StartingOffset = 0;
    p.range.LengthInBytes = static_cast<DWORDLONG>(disk.total_bytes);

    DWORD br = 0;
    BOOL ok = DeviceIoControl(dh, IOCTL_STORAGE_MANAGE_DATA_SET_ATTRIBUTES,
                              &p, sizeof(p), nullptr, 0, &br, nullptr);
    if (!ok) {
        // Retry without TRIM_NOT_FS_ALLOCATED flag (some drivers prefer Flags=0)
        p.header.Flags = 0;
        ok = DeviceIoControl(dh, IOCTL_STORAGE_MANAGE_DATA_SET_ATTRIBUTES,
                             &p, sizeof(p), nullptr, 0, &br, nullptr);
    }
    if (!ok) {
        out_error = "TRIM não aceito pelo driver/ponte (erro Win32 " + std::to_string(GetLastError()) + ").";
    }
    CloseHandle(dh);
    return ok != FALSE;
}

} // namespace md
