#include "core/io_engine/modes/test_modes.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

namespace md::modes {

namespace {

struct AsyncSlot {
    OVERLAPPED ov{};
    HANDLE event = nullptr;
    uint8_t* buffer = nullptr;
    uint64_t lba = 0;
    uint32_t bytes = 0;
    int64_t submit_qpc = 0;
    bool in_flight = false;
};

struct SlotPool {
    std::vector<AsyncSlot> slots;
    std::vector<HANDLE> events;
    AlignedBufferPool buf_pool;

    bool init(uint32_t qd, uint32_t block_bytes) {
        if (!buf_pool.allocate(qd, block_bytes)) return false;
        slots.resize(qd);
        events.resize(qd);
        for (uint32_t i = 0; i < qd; ++i) {
            slots[i].event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            slots[i].ov.hEvent = slots[i].event;
            slots[i].buffer = buf_pool.slot(i);
            events[i] = slots[i].event;
        }
        return true;
    }

    ~SlotPool() {
        for (auto& s : slots) {
            if (s.event) CloseHandle(s.event);
        }
    }
};

HANDLE open_disk_read_only(int disk_number) {
    wchar_t path[64];
    swprintf(path, 64, L"\\\\.\\PhysicalDrive%d", disk_number);
    return CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       nullptr, OPEN_EXISTING,
                       FILE_FLAG_NO_BUFFERING | FILE_FLAG_OVERLAPPED, nullptr);
}

HANDLE open_disk_read_write_checked(IoRunContext& ctx, std::string& err_out) {
    if (ctx.disk.is_permanently_protected() || !ctx.safety->is_unlocked_for(ctx.disk)) {
        err_out = "Operação destrutiva bloqueada pelo SafetyGuard.";
        return INVALID_HANDLE_VALUE;
    }
    wchar_t path[64];
    swprintf(path, 64, L"\\\\.\\PhysicalDrive%d", ctx.disk.disk_number);
    HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING,
                           FILE_FLAG_NO_BUFFERING | FILE_FLAG_OVERLAPPED | FILE_FLAG_WRITE_THROUGH,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        err_out = "Falha ao abrir disco para escrita (erro Win32 " + std::to_string(GetLastError()) + ").";
    }
    return h;
}

// Generic overlapped sequential pass (supports Read, Read+IntegrityVerify, and Write+LbaPattern)
bool run_overlapped_linear_pass(IoRunContext& ctx,
                                HANDLE h,
                                uint64_t start_lba,
                                uint64_t end_lba,
                                bool is_write,
                                bool verify_pattern,
                                uint64_t session_salt,
                                int pass_index,
                                double prog_base_pct,
                                double prog_span_pct) {
    const uint32_t sector_size = std::max<uint32_t>(512, ctx.disk.sector_size);
    const uint32_t block_bytes = std::max<uint32_t>(4096, ctx.config.block_size_kb * 1024);
    const uint64_t sectors_per_block = block_bytes / sector_size;
    const uint32_t qd = std::clamp<uint32_t>(ctx.config.queue_depth, 1, 16);

    SlotPool pool;
    if (!pool.init(qd, block_bytes)) {
        ctx.metrics->set_state(EngineState::Failed, "Erro de Memória", "Falha ao alocar buffers alinhados (VirtualAlloc).");
        return false;
    }

    uint64_t next_lba = start_lba;
    const uint64_t total_lbas = std::max<uint64_t>(1, end_lba - start_lba);
    uint32_t in_flight_count = 0;

    auto submit_slot = [&](AsyncSlot& s) -> bool {
        if (next_lba >= end_lba) return false;
        uint64_t remaining_sectors = end_lba - next_lba;
        uint64_t chunk_sectors = std::min(sectors_per_block, remaining_sectors);
        uint32_t chunk_bytes = static_cast<uint32_t>(chunk_sectors * sector_size);
        // Align chunk_bytes down to sector_size (always aligned) and at least 4KB unless very tail
        if (chunk_bytes < 4096 && remaining_sectors < (4096 / sector_size)) {
            next_lba = end_lba;
            return false;
        }
        chunk_bytes = (chunk_bytes / 4096) * 4096;
        if (chunk_bytes == 0) {
            next_lba = end_lba;
            return false;
        }
        chunk_sectors = chunk_bytes / sector_size;

        uint64_t byte_offset = next_lba * sector_size;
        s.lba = next_lba;
        s.bytes = chunk_bytes;
        next_lba += chunk_sectors;

        if (is_write) {
            IoRunContext::fill_lba_pattern(s.buffer, chunk_bytes, s.lba, session_salt);
        }

        ResetEvent(s.event);
        std::memset(&s.ov, 0, sizeof(OVERLAPPED));
        s.ov.hEvent = s.event;
        s.ov.Offset = static_cast<DWORD>(byte_offset & 0xFFFFFFFFULL);
        s.ov.OffsetHigh = static_cast<DWORD>(byte_offset >> 32);

        LARGE_INTEGER t_sub{};
        QueryPerformanceCounter(&t_sub);
        s.submit_qpc = t_sub.QuadPart;

        DWORD xfer = 0;
        BOOL ok = is_write
            ? WriteFile(h, s.buffer, chunk_bytes, &xfer, &s.ov)
            : ReadFile(h, s.buffer, chunk_bytes, &xfer, &s.ov);

        if (ok) {
            // Completed synchronously
            SetEvent(s.event);
            s.in_flight = true;
            in_flight_count++;
            return true;
        }
        DWORD err = GetLastError();
        if (err == ERROR_IO_PENDING) {
            s.in_flight = true;
            in_flight_count++;
            return true;
        }

        // Immediate submission error
        LARGE_INTEGER t_end{};
        QueryPerformanceCounter(&t_end);
        double lat_ms = static_cast<double>(t_end.QuadPart - s.submit_qpc) * ctx.qpc_inv_freq_ms;
        double frac = static_cast<double>(s.lba - start_lba) / static_cast<double>(total_lbas);
        ctx.metrics->record_command(s.lba, chunk_bytes, lat_ms, ctx.elapsed_sec(),
                                    prog_base_pct + frac * prog_span_pct,
                                    false, true, false, is_write, pass_index,
                                    ctx.sample_os_noise(h, qd));
        char msg[128];
        snprintf(msg, sizeof(msg), "[ERRO] LBA %llu (%s): Win32=%lu",
                 static_cast<unsigned long long>(s.lba), is_write ? "Escrita" : "Leitura", err);
        ctx.metrics->add_log(msg);
        return true;
    };

    // Prime the queue
    for (uint32_t i = 0; i < qd && !ctx.should_stop(); ++i) {
        if (!submit_slot(pool.slots[i])) break;
    }

    while (in_flight_count > 0) {
        if (ctx.should_stop()) {
            CancelIoEx(h, nullptr);
            // CRITICAL: Wait for the Windows kernel to finish/abort every in-flight OVERLAPPED
            // before destroying SlotPool (prevents use-after-free crash on VirtualFree!).
            for (uint32_t i = 0; i < qd; ++i) {
                if (pool.slots[i].in_flight) {
                    DWORD dummy = 0;
                    GetOverlappedResult(h, &pool.slots[i].ov, &dummy, TRUE);
                    pool.slots[i].in_flight = false;
                }
            }
            in_flight_count = 0;
            break;
        }

        // Build compact wait list of active events
        HANDLE wait_handles[16];
        uint32_t slot_map[16];
        uint32_t nwait = 0;
        for (uint32_t i = 0; i < qd; ++i) {
            if (pool.slots[i].in_flight) {
                wait_handles[nwait] = pool.slots[i].event;
                slot_map[nwait] = i;
                nwait++;
            }
        }
        if (nwait == 0) break;

        DWORD wait_res = WaitForMultipleObjects(nwait, wait_handles, FALSE, 5000);
        if (wait_res == WAIT_TIMEOUT) {
            // Possible SSD hang/timeout — log and keep waiting if not stopped
            ctx.metrics->add_log("[AVISO] Timeout parcial (>5s) aguardando resposta do SSD...");
            continue;
        }
        if (wait_res < WAIT_OBJECT_0 || wait_res >= WAIT_OBJECT_0 + nwait) break;

        uint32_t idx = slot_map[wait_res - WAIT_OBJECT_0];
        auto& s = pool.slots[idx];

        DWORD xfer = 0;
        BOOL ok = GetOverlappedResult(h, &s.ov, &xfer, FALSE);
        DWORD err = ok ? 0 : GetLastError();

        LARGE_INTEGER t_done{};
        QueryPerformanceCounter(&t_done);
        double lat_ms = static_cast<double>(t_done.QuadPart - s.submit_qpc) * ctx.qpc_inv_freq_ms;

        s.in_flight = false;
        in_flight_count--;

        bool is_err = (!ok || xfer < s.bytes);
        bool is_zeroed = false;
        bool is_integrity_err = false;

        if (!is_err && !is_write) {
            if (verify_pattern) {
                if (!IoRunContext::verify_lba_pattern(s.buffer, s.bytes, s.lba, session_salt)) {
                    is_integrity_err = true;
                    is_err = true;
                    char msg[128];
                    snprintf(msg, sizeof(msg), "[CORRUPÇÃO] Falha de integridade na LBA %llu!",
                             static_cast<unsigned long long>(s.lba));
                    ctx.metrics->add_log(msg);
                }
            } else if (ctx.config.detect_trim_zeros) {
                is_zeroed = IoRunContext::is_uniform_zero_or_ff(s.buffer, s.bytes);
            }
        } else if (is_err) {
            char msg[128];
            snprintf(msg, sizeof(msg), "[BAD BLOCK] Erro I/O na LBA %llu (Win32=%lu, %.1f ms)",
                     static_cast<unsigned long long>(s.lba), err, lat_ms);
            ctx.metrics->add_log(msg);
        }

        double frac = static_cast<double>(std::min(next_lba, end_lba) - start_lba) / static_cast<double>(total_lbas);
        ctx.metrics->record_command(s.lba, is_err ? s.bytes : xfer, lat_ms, ctx.elapsed_sec(),
                                    prog_base_pct + frac * prog_span_pct,
                                    is_zeroed, is_err, is_integrity_err, is_write, pass_index,
                                    ctx.sample_os_noise(h, qd));

        // If user clicked Pause, let remaining in-flight commands finish cleanly first, THEN pause!
        if (ctx.pause_flag->load()) {
            if (in_flight_count == 0) {
                ctx.wait_if_paused();
                for (uint32_t i = 0; i < qd && !ctx.should_stop(); ++i) {
                    if (!submit_slot(pool.slots[i])) break;
                }
            }
        } else if (!ctx.should_stop()) {
            submit_slot(s);
        }
    }

    return !ctx.should_stop();
}

} // namespace

void run_sequential_read(IoRunContext& ctx, int passes) {
    HANDLE h = open_disk_read_only(ctx.disk.disk_number);
    if (h == INVALID_HANDLE_VALUE) {
        ctx.metrics->set_state(EngineState::Failed, "Erro ao Abrir Disco",
                               "Não foi possível abrir o SSD (Win32=" + std::to_string(GetLastError()) + "). Execute como Administrador.");
        return;
    }

    passes = std::clamp(passes, 1, 3);
    char start_msg[160];
    snprintf(start_msg, sizeof(start_msg), "Iniciando Leitura Sequencial (%d passada%s) | Bloco %u KB | QD=%u",
             passes, passes > 1 ? "s" : "", ctx.config.block_size_kb, ctx.config.queue_depth);
    ctx.metrics->add_log(start_msg);

    bool completed = true;
    for (int p = 0; p < passes; ++p) {
        if (ctx.should_stop()) { completed = false; break; }
        if (passes > 1) {
            char ph[64];
            snprintf(ph, sizeof(ph), "Reteste — Passada %d/%d", p + 1, passes);
            ctx.metrics->set_phase(ph, p);
        } else {
            ctx.metrics->set_phase("Leitura Sequencial (Somente Leitura)", 0);
        }
        double p_base = (100.0 * p) / passes;
        double p_span = 100.0 / passes;
        if (!run_overlapped_linear_pass(ctx, h, ctx.config.start_lba, ctx.config.end_lba,
                                        false, false, 0, p, p_base, p_span)) {
            completed = false;
            break;
        }
    }

    CloseHandle(h);
    if (completed) {
        ctx.metrics->set_state(EngineState::Completed, "Concluído", "Varredura de leitura finalizada.");
        ctx.metrics->add_log("Teste concluído com sucesso.");
    } else {
        ctx.metrics->set_state(EngineState::Stopped, "Interrompido", "Parado pelo usuário.");
        ctx.metrics->add_log("Teste interrompido pelo usuário.");
    }
}

void run_random_read_ftl(IoRunContext& ctx) {
    HANDLE h = open_disk_read_only(ctx.disk.disk_number);
    if (h == INVALID_HANDLE_VALUE) {
        ctx.metrics->set_state(EngineState::Failed, "Erro ao Abrir Disco",
                               "Não foi possível abrir o SSD para leitura aleatória.");
        return;
    }

    const uint32_t sector_size = std::max<uint32_t>(512, ctx.disk.sector_size);
    // Cap random block size to 64 KB for true FTL stress (or user choice if <= 64 KB)
    const uint32_t block_bytes = std::clamp<uint32_t>(ctx.config.block_size_kb * 1024, 4096, 65536);
    const uint64_t sectors_per_block = block_bytes / sector_size;
    const uint64_t start_lba = ctx.config.start_lba;
    const uint64_t end_lba   = ctx.config.end_lba;
    const uint64_t span_lba  = std::max<uint64_t>(sectors_per_block, end_lba - start_lba);

    AlignedBufferPool probe_pool;
    if (!probe_pool.allocate(1, block_bytes)) {
        CloseHandle(h);
        ctx.metrics->set_state(EngineState::Failed, "Erro de Memória", "Falha em VirtualAlloc.");
        return;
    }

    // Step 1: Quick 256-point survey to locate regions containing real non-zeroed data (avoiding TRIMmed void)
    ctx.metrics->set_phase("Mapeando áreas com dados reais (evitando TRIM)...", 0);
    ctx.metrics->add_log("Leitura Aleatória FTL (100% Somente Leitura): localizando regiões com dados gravados...");

    constexpr int kSurveySlices = 256;
    std::vector<std::pair<uint64_t, uint64_t>> data_regions;
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    for (int i = 0; i < kSurveySlices && !ctx.should_stop(); ++i) {
        uint64_t r_start = start_lba + (span_lba * static_cast<uint64_t>(i)) / kSurveySlices;
        uint64_t r_end   = start_lba + (span_lba * static_cast<uint64_t>(i + 1)) / kSurveySlices;
        uint64_t aligned_lba = (r_start / (4096 / sector_size)) * (4096 / sector_size);
        if (aligned_lba + sectors_per_block > end_lba) continue;

        OVERLAPPED ov{};
        ov.hEvent = ev;
        uint64_t off = aligned_lba * sector_size;
        ov.Offset = static_cast<DWORD>(off & 0xFFFFFFFFULL);
        ov.OffsetHigh = static_cast<DWORD>(off >> 32);
        ResetEvent(ev);
        DWORD br = 0;
        BOOL ok = ReadFile(h, probe_pool.slot(0), block_bytes, &br, &ov);
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            ok = GetOverlappedResult(h, &ov, &br, TRUE);
        }
        if (ok && br == block_bytes && !IoRunContext::is_uniform_zero_or_ff(probe_pool.slot(0), block_bytes)) {
            data_regions.emplace_back(r_start, r_end);
        }
    }

    if (data_regions.empty()) {
        ctx.metrics->add_log("[AVISO] Quase todo o SSD parece zerado/TRIMado; amostrando toda a faixa disponível.");
        data_regions.emplace_back(start_lba, end_lba);
    } else {
        char msg[128];
        snprintf(msg, sizeof(msg), "Encontradas %zu/%d regiões com dados reais na NAND. Iniciando saltos aleatórios...",
                 data_regions.size(), kSurveySlices);
        ctx.metrics->add_log(msg);
    }

    // Step 2: 40,000 random small-block reads concentrated across data regions (~15-30s of crisp FTL stress)
    ctx.metrics->set_phase("Leitura Aleatória / FTL (Somente Leitura)", 0);
    constexpr uint32_t kTotalRandomOps = 40000;
    std::mt19937_64 rng(0x4D4F4E4B4559ULL ^ static_cast<uint64_t>(ctx.start_qpc));
    std::uniform_int_distribution<size_t> reg_dist(0, data_regions.size() - 1);
    const uint64_t lba_align = std::max<uint64_t>(1, 4096 / sector_size);

    for (uint32_t op = 0; op < kTotalRandomOps && !ctx.should_stop(); ++op) {
        ctx.wait_if_paused();
        auto [rs, re] = data_regions[reg_dist(rng)];
        if (re <= rs + sectors_per_block) continue;
        uint64_t max_lba = re - sectors_per_block;
        std::uniform_int_distribution<uint64_t> lba_dist(rs, max_lba);
        uint64_t target_lba = (lba_dist(rng) / lba_align) * lba_align;

        OVERLAPPED ov{};
        ov.hEvent = ev;
        uint64_t off = target_lba * sector_size;
        ov.Offset = static_cast<DWORD>(off & 0xFFFFFFFFULL);
        ov.OffsetHigh = static_cast<DWORD>(off >> 32);
        ResetEvent(ev);

        LARGE_INTEGER t0{}, t1{};
        QueryPerformanceCounter(&t0);
        DWORD br = 0;
        BOOL ok = ReadFile(h, probe_pool.slot(0), block_bytes, &br, &ov);
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            ok = GetOverlappedResult(h, &ov, &br, TRUE);
        }
        QueryPerformanceCounter(&t1);

        double lat_ms = static_cast<double>(t1.QuadPart - t0.QuadPart) * ctx.qpc_inv_freq_ms;
        bool is_err = (!ok || br < block_bytes);
        bool is_zeroed = (!is_err && ctx.config.detect_trim_zeros)
            ? IoRunContext::is_uniform_zero_or_ff(probe_pool.slot(0), block_bytes)
            : false;

        double prog = (100.0 * static_cast<double>(op + 1)) / static_cast<double>(kTotalRandomOps);
        ctx.metrics->record_command(target_lba, block_bytes, lat_ms, ctx.elapsed_sec(), prog,
                                    is_zeroed, is_err, false, false, 0,
                                    ctx.sample_os_noise(h, 1));
    }

    CloseHandle(ev);
    CloseHandle(h);

    if (!ctx.should_stop()) {
        ctx.metrics->set_state(EngineState::Completed, "Concluído", "Leitura aleatória FTL finalizada (zero gravações).");
        ctx.metrics->add_log("Leitura Aleatória FTL concluída.");
    } else {
        ctx.metrics->set_state(EngineState::Stopped, "Interrompido", "Parado pelo usuário.");
    }
}

void run_safe_mixed_temp_file(IoRunContext& ctx) {
    // Strictly file-system level inside a temporary file on free space (never touches raw LBAs!)
    std::string vol = ctx.config.safe_temp_volume;
    if (vol.size() < 2) {
        ctx.metrics->set_state(EngineState::Failed, "Sem Partição", "Nenhuma partição selecionada para o arquivo temporário.");
        return;
    }

    wchar_t root[4] = { static_cast<wchar_t>(vol[0]), L':', L'\\', L'\0' };
    ULARGE_INTEGER free_avail{}, total_b{}, free_b{};
    if (!GetDiskFreeSpaceExW(root, &free_avail, &total_b, &free_b) || free_avail.QuadPart < (128ULL * 1024 * 1024)) {
        ctx.metrics->set_state(EngineState::Failed, "Espaço Insuficiente", "É necessário ao menos 128 MB livres na partição.");
        return;
    }

    uint64_t max_safe_bytes = free_avail.QuadPart / 4; // Never consume more than 25% of free space
    uint64_t file_bytes = std::min<uint64_t>(static_cast<uint64_t>(ctx.config.safe_temp_size_mb) * 1024ULL * 1024ULL, max_safe_bytes);
    file_bytes = std::clamp<uint64_t>(file_bytes, 64ULL * 1024 * 1024, 4ULL * 1024 * 1024 * 1024);
    file_bytes = (file_bytes / (1024 * 1024)) * (1024 * 1024);

    wchar_t tmp_path[64];
    swprintf(tmp_path, 64, L"%c:\\MonkeyDisk_SafeTest.tmp", static_cast<wchar_t>(vol[0]));

    HANDLE fh = CreateFileW(tmp_path, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS,
                            FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_DELETE_ON_CLOSE,
                            nullptr);
    if (fh == INVALID_HANDLE_VALUE) {
        ctx.metrics->set_state(EngineState::Failed, "Erro ao Criar Arquivo",
                               "Não foi possível criar arquivo temporário em " + vol + " (Win32=" + std::to_string(GetLastError()) + ").");
        return;
    }

    // Reset metrics range to virtual file LBAs so Timing Map visualizes the temp file cleanly
    const uint64_t file_lbas = file_bytes / 512;
    ctx.metrics->reset(file_lbas, 0, file_lbas, 512, 1, false, 128ULL * 1024, false);
    ctx.metrics->set_state(EngineState::Running, "Fase 1/2: Preenchendo arquivo temporário seguro...");

    const uint32_t block_bytes = 65536; // 64 KB mixed I/O
    AlignedBufferPool pool;
    if (!pool.allocate(1, block_bytes)) {
        CloseHandle(fh);
        ctx.metrics->set_state(EngineState::Failed, "Erro de Memória", "Falha em VirtualAlloc.");
        return;
    }

    char log_buf[160];
    snprintf(log_buf, sizeof(log_buf), "Teste Misto Seguro em %c:\\MonkeyDisk_SafeTest.tmp (%llu MB — será apagado ao finalizar)",
             vol[0], static_cast<unsigned long long>(file_bytes / (1024 * 1024)));
    ctx.metrics->add_log(log_buf);
    ctx.metrics->set_phase("Fase 1/2: Preenchendo arquivo temporário seguro...", 0);

    const uint64_t total_blocks = file_bytes / block_bytes;
    const uint64_t salt = static_cast<uint64_t>(ctx.start_qpc);

    // Phase 1: Write temporary file (0..50%)
    for (uint64_t b = 0; b < total_blocks && !ctx.should_stop(); ++b) {
        ctx.wait_if_paused();
        uint64_t lba = (b * block_bytes) / 512;
        IoRunContext::fill_lba_pattern(pool.slot(0), block_bytes, lba, salt);

        LARGE_INTEGER pos{}, t0{}, t1{};
        pos.QuadPart = static_cast<LONGLONG>(b * block_bytes);
        SetFilePointerEx(fh, pos, nullptr, FILE_BEGIN);
        QueryPerformanceCounter(&t0);
        DWORD bw = 0;
        BOOL ok = WriteFile(fh, pool.slot(0), block_bytes, &bw, nullptr);
        QueryPerformanceCounter(&t1);

        double lat_ms = static_cast<double>(t1.QuadPart - t0.QuadPart) * ctx.qpc_inv_freq_ms;
        double prog = 50.0 * static_cast<double>(b + 1) / static_cast<double>(total_blocks);
        ctx.metrics->record_command(lba, block_bytes, lat_ms, ctx.elapsed_sec(), prog,
                                    false, (!ok || bw < block_bytes), false, true, 0,
                                    ctx.sample_os_noise(nullptr, 1));
    }

    // Phase 2: Mixed Random Read (70%) + Write (30%) inside temp file (50..100%)
    if (!ctx.should_stop()) {
        ctx.metrics->set_phase("Fase 2/2: Leitura + Escrita Aleatória Mista (Seguro)", 0);
        std::mt19937_64 rng(salt ^ 0xCAFEBABEULL);
        std::uniform_int_distribution<uint64_t> bdist(0, total_blocks - 1);
        const uint64_t ops = std::min<uint64_t>(total_blocks * 2, 16000);

        for (uint64_t i = 0; i < ops && !ctx.should_stop(); ++i) {
            ctx.wait_if_paused();
            uint64_t b = bdist(rng);
            uint64_t lba = (b * block_bytes) / 512;
            bool do_write = ((i % 10) < 3); // 30% write, 70% read

            LARGE_INTEGER pos{}, t0{}, t1{};
            pos.QuadPart = static_cast<LONGLONG>(b * block_bytes);
            SetFilePointerEx(fh, pos, nullptr, FILE_BEGIN);

            DWORD xfer = 0;
            BOOL ok = FALSE;
            if (do_write) {
                IoRunContext::fill_lba_pattern(pool.slot(0), block_bytes, lba, salt + 1);
                QueryPerformanceCounter(&t0);
                ok = WriteFile(fh, pool.slot(0), block_bytes, &xfer, nullptr);
                QueryPerformanceCounter(&t1);
            } else {
                QueryPerformanceCounter(&t0);
                ok = ReadFile(fh, pool.slot(0), block_bytes, &xfer, nullptr);
                QueryPerformanceCounter(&t1);
            }

            double lat_ms = static_cast<double>(t1.QuadPart - t0.QuadPart) * ctx.qpc_inv_freq_ms;
            double prog = 50.0 + 50.0 * static_cast<double>(i + 1) / static_cast<double>(ops);
            ctx.metrics->record_command(lba, block_bytes, lat_ms, ctx.elapsed_sec(), prog,
                                        false, (!ok || xfer < block_bytes), false, do_write, 0,
                                        ctx.sample_os_noise(nullptr, 1));
        }
    }

    // FILE_FLAG_DELETE_ON_CLOSE guarantees automatic removal when closed!
    CloseHandle(fh);
    DeleteFileW(tmp_path);

    if (!ctx.should_stop()) {
        ctx.metrics->set_state(EngineState::Completed, "Concluído", "Teste misto seguro concluído e arquivo temporário removido.");
        ctx.metrics->add_log("Arquivo temporário removido com segurança.");
    } else {
        ctx.metrics->set_state(EngineState::Stopped, "Interrompido", "Parado pelo usuário; arquivo temporário removido.");
    }
}

void run_full_bench_cycle(IoRunContext& ctx) {
    std::string open_err;
    HANDLE h = open_disk_read_write_checked(ctx, open_err);
    if (h == INVALID_HANDLE_VALUE) {
        ctx.metrics->set_state(EngineState::Failed, "Bloqueado / Erro", open_err);
        ctx.metrics->add_log("[ERRO] " + open_err);
        return;
    }

    const uint64_t session_salt = static_cast<uint64_t>(ctx.start_qpc) ^ 0x55AA33CC11EE7799ULL;
    ctx.metrics->add_log("[BANCADA] Iniciando Ciclo Completo: Escrita Não-Compressível -> Leitura Integridade -> TRIM.");

    // Phase 1: Full non-compressible LBA-pattern Write (0..50%)
    ctx.metrics->set_phase("Fase 1/3: Escrita Real (Cache SLC -> NAND Nativa)", 0);
    bool ok = run_overlapped_linear_pass(ctx, h, ctx.config.start_lba, ctx.config.end_lba,
                                         true, false, session_salt, 0, 0.0, 50.0);

    // Phase 2: Full Read + Integrity Verification (50..98%)
    if (ok && !ctx.should_stop()) {
        ctx.metrics->add_log("[BANCADA] Escrita concluída. Iniciando Fase 2: Leitura Completa + Verificação de Integridade...");
        ctx.metrics->set_phase("Fase 2/3: Leitura Real + Verificação de Integridade", 1);
        ok = run_overlapped_linear_pass(ctx, h, ctx.config.start_lba, ctx.config.end_lba,
                                        false, true, session_salt, 1, 50.0, 48.0);
    }

    CloseHandle(h);

    // Phase 3: Optional TRIM at end (98..100%)
    if (ok && !ctx.should_stop() && ctx.config.trim_after_bench) {
        ctx.metrics->set_phase("Fase 3/3: Enviando TRIM final...", 1);
        std::string trim_err;
        if (SafetyGuard::send_full_disk_trim(ctx.disk, trim_err)) {
            ctx.metrics->add_log("[BANCADA] TRIM final enviado com sucesso! SSD devolvido limpo.");
        } else {
            ctx.metrics->add_log("[AVISO] " + trim_err);
        }
    }

    if (ok && !ctx.should_stop()) {
        ctx.metrics->set_state(EngineState::Completed, "Ciclo Completo Concluído",
                               "Escrita + Integridade finalizadas.");
    } else {
        ctx.metrics->set_state(EngineState::Stopped, "Interrompido", "Ciclo de bancada interrompido pelo usuário.");
    }
}

void run_slc_transition_write(IoRunContext& ctx) {
    std::string open_err;
    HANDLE h = open_disk_read_write_checked(ctx, open_err);
    if (h == INVALID_HANDLE_VALUE) {
        ctx.metrics->set_state(EngineState::Failed, "Bloqueado / Erro", open_err);
        ctx.metrics->add_log("[ERRO] " + open_err);
        return;
    }

    uint64_t end_lba = ctx.config.end_lba;
    if (ctx.config.slc_test_limit_gb > 0.0) {
        uint64_t limit_lbas = static_cast<uint64_t>((ctx.config.slc_test_limit_gb * 1024.0 * 1024.0 * 1024.0) / ctx.disk.sector_size);
        if (ctx.config.start_lba + limit_lbas < end_lba) {
            end_lba = ctx.config.start_lba + limit_lbas;
        }
    }
    uint64_t slc_stream_bytes = std::max<uint64_t>(128ULL * 1024, static_cast<uint64_t>(ctx.config.block_size_kb) * 1024ULL);
    ctx.metrics->reset(end_lba - ctx.config.start_lba, ctx.config.start_lba, end_lba, ctx.disk.sector_size, 1, false, slc_stream_bytes, true);
    ctx.metrics->set_state(EngineState::Running, "Teste de Transição: Cache SLC -> NAND Nativa");

    char msg[160];
    snprintf(msg, sizeof(msg), "[BANCADA] Gravando até %.1f GB contínuos para expor a queda pós-cache SLC...",
             static_cast<double>((end_lba - ctx.config.start_lba) * ctx.disk.sector_size) / (1024.0 * 1024.0 * 1024.0));
    ctx.metrics->add_log(msg);

    const uint64_t salt = static_cast<uint64_t>(ctx.start_qpc) ^ 0x123456789ABCDEF0ULL;
    bool ok = run_overlapped_linear_pass(ctx, h, ctx.config.start_lba, end_lba,
                                         true, false, salt, 0, 0.0, 100.0);
    CloseHandle(h);

    if (ok && !ctx.should_stop()) {
        if (ctx.config.trim_after_bench) {
            std::string trim_err;
            SafetyGuard::send_full_disk_trim(ctx.disk, trim_err);
        }
        ctx.metrics->set_state(EngineState::Completed, "Concluído", "Teste de transição SLC -> NAND finalizado.");
        ctx.metrics->add_log("[BANCADA] Teste de transição SLC -> NAND concluído.");
    } else {
        ctx.metrics->set_state(EngineState::Stopped, "Interrompido", "Parado pelo usuário.");
    }
}

} // namespace md::modes
