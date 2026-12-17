#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11.h>
#include <tchar.h>

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "implot.h"

#include "core/types.h"
#include "core/device/device_manager.h"
#include "core/telemetry/telemetry.h"
#include "core/safety/safety_guard.h"
#include "core/metrics/metrics_store.h"
#include "core/io_engine/io_engine.h"
#include "core/updater/update_checker.h"

#include "ui/theme.h"
#include "ui/top_bar/top_bar.h"
#include "ui/top_bar/top_bar_icons.h"
#include "ui/sidebar/sidebar.h"
#include "ui/perf_chart/perf_chart.h"
#include "ui/timing_map/timing_map.h"
#include "ui/modals/modals.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

using md::ui::lt_bg;
using md::ui::lt_bd;
using md::ui::lt_fg;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

LONG WINAPI MonkeyDiskCrashHandler(EXCEPTION_POINTERS* ep) {
    char msg[256];
    DWORD code = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionCode : 0;
    void* addr = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionAddress : nullptr;
    snprintf(msg, sizeof(msg),
             "O MonkeyDisk encontrou uma exceção inesperada.\nCódigo: 0x%08lX\nEndereço: %p",
             static_cast<unsigned long>(code), addr);
    MessageBoxA(nullptr, msg, "MonkeyDisk — Diagnóstico de Erro", MB_OK | MB_ICONERROR);
    return EXCEPTION_EXECUTE_HANDLER;
}

ID3D11Device*           g_pd3dDevice           = nullptr;
ID3D11DeviceContext*    g_pd3dDeviceContext    = nullptr;
IDXGISwapChain*         g_pSwapChain           = nullptr;
ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;
UINT                    g_ResizeWidth          = 0;
UINT                    g_ResizeHeight         = 0;
const char*             g_renderer_name        = "DX11";

void CreateRenderTarget() {
    ID3D11Texture2D* pBackBuffer = nullptr;
    if (SUCCEEDED(g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer))) && pBackBuffer) {
        g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
        pBackBuffer->Release();
    }
}

void CleanupRenderTarget() {
    if (g_mainRenderTargetView) {
        g_mainRenderTargetView->Release();
        g_mainRenderTargetView = nullptr;
    }
}

bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = 0;
    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };

    // 1. Try Hardware DirectX 11 first
    HRESULT res = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags,
        featureLevelArray, 2, D3D11_SDK_VERSION,
        &sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);

    if (SUCCEEDED(res)) {
        g_renderer_name = "DX11 HW";
    } else {
        // 2. Automatic WARP software fallback (critical for WinPE x64 environments without GPU driver!)
        res = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, createDeviceFlags,
            featureLevelArray, 2, D3D11_SDK_VERSION,
            &sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
        if (FAILED(res)) return false;
        g_renderer_name = "DX11 WARP (SW/WinPE)";
    }

    CreateRenderTarget();
    return true;
}

void CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;

    switch (msg) {
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = 800;
            mmi->ptMinTrackSize.y = 600;
            return 0;
        }
        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED) return 0;
            g_ResizeWidth  = static_cast<UINT>(LOWORD(lParam));
            g_ResizeHeight = static_cast<UINT>(HIWORD(lParam));
            return 0;
        case WM_SYSCOMMAND:
            if ((wParam & 0xfff0) == SC_KEYMENU) return 0; // Disable ALT menu
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

// Loads crisp Windows system TTF fonts (Segoe UI -> Tahoma -> Arial) with full Portuguese UTF-8 glyph support
void load_system_fonts(ImGuiIO& io, md::ui::ChartFonts& out_chart_fonts, ImFont*& out_big_font, ImFont*& out_brand_font) {
    static const ImWchar ranges[] = {
        0x0020, 0x00FF, // Basic Latin + Latin-1 Supplement (all PT-BR accents + ° + µ)
        0x2013, 0x2014, // En/Em dashes
        0x2190, 0x2193, // Arrows
        0,
    };

    wchar_t win_dir[MAX_PATH] = {};
    GetWindowsDirectoryW(win_dir, MAX_PATH);
    std::wstring base_w = std::wstring(win_dir) + L"\\Fonts\\";

    const wchar_t* candidates[] = { L"segoeui.ttf", L"tahoma.ttf", L"arial.ttf" };
    const wchar_t* bold_candidates[] = { L"segoeuib.ttf", L"tahomabd.ttf", L"arialbd.ttf" };

    std::string chosen_regular;
    std::string chosen_bold;

    auto w_to_utf8 = [](const std::wstring& ws) -> std::string {
        int n = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
        std::string s(n, '\0');
        WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), s.data(), n, nullptr, nullptr);
        return s;
    };

    for (const wchar_t* f : candidates) {
        std::wstring full = base_w + f;
        if (GetFileAttributesW(full.c_str()) != INVALID_FILE_ATTRIBUTES) {
            chosen_regular = w_to_utf8(full);
            break;
        }
    }
    for (const wchar_t* f : bold_candidates) {
        std::wstring full = base_w + f;
        if (GetFileAttributesW(full.c_str()) != INVALID_FILE_ATTRIBUTES) {
            chosen_bold = w_to_utf8(full);
            break;
        }
    }

    if (!chosen_regular.empty()) {
        const std::string& bf = !chosen_bold.empty() ? chosen_bold : chosen_regular;
        out_chart_fonts.regular    = io.Fonts->AddFontFromFileTTF(chosen_regular.c_str(), 15.0f, nullptr, ranges);
        out_chart_fonts.med_bold   = io.Fonts->AddFontFromFileTTF(bf.c_str(),             15.5f, nullptr, ranges);
        out_chart_fonts.small_thin = io.Fonts->AddFontFromFileTTF(chosen_regular.c_str(), 13.0f, nullptr, ranges);
        out_big_font               = io.Fonts->AddFontFromFileTTF(bf.c_str(),             26.0f, nullptr, ranges);
        out_brand_font             = io.Fonts->AddFontFromFileTTF(bf.c_str(),             19.0f, nullptr, ranges);
    } else {
        out_chart_fonts.regular    = io.Fonts->AddFontDefault();
        out_chart_fonts.med_bold   = out_chart_fonts.regular;
        out_chart_fonts.small_thin = out_chart_fonts.regular;
        out_big_font               = nullptr;
        out_brand_font             = nullptr;
    }
}

} // namespace

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int) {
    SetUnhandledExceptionFilter(MonkeyDiskCrashHandler);
    ImGui_ImplWin32_EnableDpiAwareness();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"MonkeyDiskMainWnd";
    RegisterClassExW(&wc);

    // Default windowed mode at 800x600 (minimum size enforced via WM_GETMINMAXINFO)
    HWND hwnd = CreateWindowW(
        wc.lpszClassName,
        L"MonkeyDisk v2.2.0 — Diagnóstico Avançado para SSDs SATA e NVMe",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 800, 600,
        nullptr, nullptr, wc.hInstance, nullptr
    );

    if (!CreateDeviceD3D(hwnd)) {
        CleanupDeviceD3D();
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        MessageBoxW(nullptr, L"Falha ao inicializar DirectX 11 (Hardware e WARP).", L"MonkeyDisk v2.2.0", MB_OK | MB_ICONERROR);
        return 1;
    }

    ShowWindow(hwnd, SW_SHOWNORMAL);
    UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr; // Fully portable: never drops imgui.ini clutter on client PCs or USB sticks!

    md::ui::ChartFonts chart_fonts;
    ImFont* big_font   = nullptr;
    ImFont* brand_font = nullptr;
    load_system_fonts(io, chart_fonts, big_font, brand_font);
    md::ui::bake_top_bar_icons_into_font_atlas(io.Fonts);
    bool pending_theme_toggle = false;
    bool light_mode = false; // Dark Mode by default (toggle in the top bar)
    md::ui::apply_monkeydisk_theme(light_mode);

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    // =========================================================================
    // Core Modules Initialization
    // =========================================================================
    const bool is_admin = md::DeviceManager::is_running_as_admin();

    md::SafetyGuard safety;
    md::MetricsStore metrics;
    md::TelemetryService telemetry;
    md::IoEngine engine(metrics, safety);
    md::UpdateChecker updater;
    updater.start_check(true); // Silent background check on startup (never blocks UI or errors offline/WinPE)

    std::vector<md::DiskInfo> disks = md::DeviceManager::enumerate_disks();
    int selected_disk_idx = disks.empty() ? -1 : 0;

    md::TestConfig config;
    md::LatencyThresholds thresholds;
    md::ui::PerfChartState chart_state;
    md::ui::TimingMapState map_state;
    md::ui::RangeSelection range_sel;
    md::ui::ModalsState modals_state;
    bool pause_telemetry_during_scan = false;

    std::string toast_msg;
    double toast_duration  = 4.5;
    double toast_remaining = 0.0;
    auto show_toast = [&](const std::string& msg, double dur_sec = 4.5) {
        toast_msg       = msg;
        toast_duration  = std::max(1.5, dur_sec);
        toast_remaining = toast_duration;
    };
    auto clear_toast = [&]() {
        toast_msg.clear();
        toast_remaining = 0.0;
    };

    auto apply_selected_disk = [&](int new_idx, bool relock_safety) {
        if (relock_safety) {
            safety.relock(); // Always auto-return to Safe Mode on disk switch!
        }
        if (new_idx >= 0 && new_idx < static_cast<int>(disks.size())) {
            selected_disk_idx = new_idx;
            const auto& d = disks[selected_disk_idx];
            thresholds = md::LatencyThresholds::for_interface(d.interface_kind);
            if (!safety.is_unlocked_for(d) && md::is_destructive_mode(config.mode)) {
                config.mode = md::TestMode::SequentialRead;
            }
            config.start_lba = 0;
            config.end_lba   = d.total_lbas;
            config.safe_temp_volume = d.volumes.empty() ? std::string{} : d.volumes[0].letter;
            telemetry.set_target_disk(d);
            uint64_t init_stream_bytes = std::max<uint64_t>(128ULL * 1024, static_cast<uint64_t>(config.block_size_kb) * 1024ULL);
            metrics.set_thresholds(thresholds);
            metrics.reset(d.total_lbas, 0, d.total_lbas, d.sector_size, 1, false, init_stream_bytes, true);
            range_sel.active = false;
        } else {
            selected_disk_idx = -1;
            telemetry.clear_target();
        }
    };

    if (selected_disk_idx >= 0) {
        apply_selected_disk(selected_disk_idx, true);
    }
    if (!is_admin) {
        show_toast("Aviso: execute como Administrador para acesso bruto aos SSDs e leitura completa de S.M.A.R.T.", 8.0);
    }

    // =========================================================================
    // Main UI Render Loop
    // =========================================================================
    bool done = false;
    while (!done) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;

        if (IsIconic(hwnd)) {
            Sleep(30);
            continue;
        }

        if (g_ResizeWidth != 0 && g_ResizeHeight != 0) {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, g_ResizeWidth, g_ResizeHeight, DXGI_FORMAT_UNKNOWN, 0);
            g_ResizeWidth = g_ResizeHeight = 0;
            CreateRenderTarget();
        }
        if (!g_mainRenderTargetView) {
            Sleep(16);
            continue;
        }

        const bool is_running = engine.is_running();
        const bool is_paused  = engine.is_paused();
        telemetry.set_under_load(is_running && !is_paused);

        const md::DiskInfo* cur_disk = (selected_disk_idx >= 0 && selected_disk_idx < static_cast<int>(disks.size()))
            ? &disks[selected_disk_idx] : nullptr;
        const bool is_bench_unlocked = cur_disk ? safety.is_unlocked_for(*cur_disk) : false;

        metrics.set_thresholds(thresholds);
        md::TelemetrySnapshot tel_snap = telemetry.snapshot();
        md::MetricsSnapshot   met_snap = metrics.snapshot();

        if (pending_theme_toggle) {
            pending_theme_toggle = false;
            light_mode = !light_mode;
            md::ui::apply_monkeydisk_theme(light_mode);
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        // Full-viewport single-screen root window
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGuiWindowFlags root_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                      ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoBringToFrontOnFocus;
        ImGui::Begin("##MonkeyDiskRoot", nullptr, root_flags);

        // 1. TOP BAR
        auto top_act = md::ui::render_top_bar(
            disks, selected_disk_idx, config, is_running, is_paused, is_bench_unlocked, brand_font
        );

        if (top_act.refresh_disks && !is_running) {
            int prev_num = cur_disk ? cur_disk->disk_number : -1;
            std::string prev_serial = cur_disk ? cur_disk->serial : "";
            disks = md::DeviceManager::enumerate_disks();
            int next_idx = disks.empty() ? -1 : 0;
            bool same_kept = false;
            for (int i = 0; i < static_cast<int>(disks.size()); ++i) {
                if (disks[i].disk_number == prev_num && disks[i].serial == prev_serial) {
                    next_idx = i;
                    same_kept = true;
                    break;
                }
            }
            apply_selected_disk(next_idx, !same_kept);
            cur_disk = (selected_disk_idx >= 0 && selected_disk_idx < static_cast<int>(disks.size()))
                ? &disks[selected_disk_idx] : nullptr;
            show_toast("Lista de discos atualizada (" + std::to_string(disks.size()) + " encontrado(s)).", 4.0);
        }

        if (top_act.select_disk_idx >= 0 && !is_running) {
            apply_selected_disk(top_act.select_disk_idx, true);
            cur_disk = (selected_disk_idx >= 0 && selected_disk_idx < static_cast<int>(disks.size()))
                ? &disks[selected_disk_idx] : nullptr;
            clear_toast();
        }

        if (top_act.relock_safe_mode) {
            safety.relock();
            if (md::is_destructive_mode(config.mode)) config.mode = md::TestMode::SequentialRead;
            show_toast("Modo Seguro reativado — escrita destrutiva bloqueada.", 4.5);
        }
        if (top_act.open_unlock_modal)   modals_state.open_unlock_req = true;
        if (top_act.open_settings_modal) modals_state.open_settings_req = true;
        if (top_act.toggle_theme) pending_theme_toggle = true; // applied at the start of the next frame (style stack is not balanced mid-frame)

        if (top_act.start_test && cur_disk) {
            md::TestConfig run_cfg = config;
            run_cfg.start_lba = 0;
            run_cfg.end_lba   = cur_disk->total_lbas;
            if (run_cfg.mode == md::TestMode::RangeRetest) {
                run_cfg.mode = md::TestMode::SequentialRead;
            }
            std::string err;
            if (!engine.start(*cur_disk, run_cfg, err)) {
                show_toast(err, 5.5);
            } else {
                range_sel.active = false;
                clear_toast();
            }
        }
        if (top_act.pause_test)  engine.pause();
        if (top_act.resume_test) engine.resume();
        if (top_act.stop_test)   engine.stop();

        // 2. MAIN WORKSPACE: LEFT SIDEBAR + CENTER (PERFORMANCE CHART + COMPACT TIMING MAP)
        float sidebar_w = std::clamp(vp->WorkSize.x * 0.27f, 195.0f, 265.0f);
        auto side_act = md::ui::render_sidebar(cur_disk, tel_snap, sidebar_w, pause_telemetry_during_scan, is_running && !is_paused);
        telemetry.set_pause_during_scan(pause_telemetry_during_scan);
        if (side_act.open_smart_modal)  modals_state.open_smart_req = true;
        if (side_act.refresh_telemetry) telemetry.request_refresh();

        ImGui::SameLine(0, 6);

        // Center area (stacked Performance Chart + Timing Map)
        ImGui::BeginChild("##CenterWorkspace", ImVec2(0, 0), false, ImGuiWindowFlags_NoScrollbar);
        md::ui::RetestRequest retest_req;
        range_sel.dragging_any    = false;
        range_sel.keep_this_frame = false;

        float avail_h = std::max(240.0f, ImGui::GetContentRegionAvail().y);
        float map_h   = std::clamp(avail_h * 0.465f, 210.0f, 420.0f);
        float chart_h = std::max(140.0f, avail_h - map_h - 6.0f);
        md::ui::render_perf_chart(met_snap, chart_state, range_sel, chart_fonts, is_running, chart_h);
        retest_req = md::ui::render_timing_map(met_snap, thresholds, map_state, range_sel, chart_fonts, is_running);

        // Clicking anywhere outside Minimap, General Chart, Timing Map grid, or "Testar seleção" cancels selection
        if (range_sel.active && !range_sel.dragging_any &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !range_sel.keep_this_frame) {
            range_sel.active = false;
        }
        ImGui::EndChild();

        // Trigger interactive drag-to-retest ("Testar seleção") from Minimap, General Chart, or Timing Map!
        if (retest_req.triggered && cur_disk && !is_running) {
            md::TestConfig rc = config;
            rc.mode      = md::TestMode::RangeRetest;
            rc.start_lba = retest_req.start_lba;
            rc.end_lba   = retest_req.end_lba;
            std::string err;
            if (!engine.start(*cur_disk, rc, err)) {
                show_toast(err, 5.5);
            } else {
                // Keep shared selection synced with the retest range so clicking "Testar seleção" again repeats cleanly
                double dtot = static_cast<double>(std::max<uint64_t>(1, cur_disk->total_lbas));
                range_sel.active    = true;
                range_sel.start_pct = std::clamp(100.0 * static_cast<double>(rc.start_lba) / dtot, 0.0, 100.0);
                range_sel.end_pct   = std::clamp(100.0 * static_cast<double>(rc.end_lba)   / dtot, 0.0, 100.0);
                show_toast("Testando seleção: LBA " + std::to_string(rc.start_lba) +
                           " -> " + std::to_string(rc.end_lba), 4.0);
            }
        }

        // 3. MODALS
        auto mod_act = md::ui::render_modals(
            modals_state, cur_disk, tel_snap, met_snap, safety, thresholds, config, updater, g_renderer_name, is_running, big_font
        );
        if (mod_act.unlocked_and_wiped && cur_disk) {
            int dn = cur_disk->disk_number;
            std::string sn = cur_disk->serial;
            disks = md::DeviceManager::enumerate_disks();
            for (int i = 0; i < static_cast<int>(disks.size()); ++i) {
                if (disks[i].disk_number == dn && disks[i].serial == sn) {
                    selected_disk_idx = i;
                    break;
                }
            }
            show_toast("Disco limpo com sucesso! Modo Bancada (Destrutivo) liberado para este SSD.", 5.0);
        } else if (mod_act.unlocked_only) {
            show_toast("Modo Bancada (Destrutivo) liberado para este SSD.", 4.5);
        }
        if (mod_act.thresholds_saved) {
            show_toast("Limiares e opções salvos.", 3.5);
        }

        ImGui::End();

        // 4. FLOATING BOTTOM-RIGHT TOAST NOTIFICATION (Solid opaque + auto-dismiss + subtle pill 'x')
        if (!toast_msg.empty() && toast_remaining > 0.0) {
            const float pad = 14.0f;
            ImGui::SetNextWindowPos(
                ImVec2(vp->WorkPos.x + vp->WorkSize.x - pad, vp->WorkPos.y + vp->WorkSize.y - pad),
                ImGuiCond_Always,
                ImVec2(1.0f, 1.0f)
            );
            ImGui::SetNextWindowSizeConstraints(ImVec2(220.0f, 0.0f), ImVec2(460.0f, 120.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 9.0f));
            ImGui::PushStyleColor(ImGuiCol_WindowBg, lt_bg(ImVec4(0.11f, 0.14f, 0.20f, 1.00f)));
            ImGui::PushStyleColor(ImGuiCol_Border,   lt_bd(ImVec4(0.95f, 0.62f, 0.10f, 1.00f)));
            ImGuiWindowFlags toast_flags = ImGuiWindowFlags_NoDecoration |
                                           ImGuiWindowFlags_AlwaysAutoResize |
                                           ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoFocusOnAppearing |
                                           ImGuiWindowFlags_NoNav |
                                           ImGuiWindowFlags_NoMove;
            if (ImGui::Begin("##FloatingToast", nullptr, toast_flags)) {
                const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
                if (!hovered) {
                    toast_remaining -= static_cast<double>(io.DeltaTime);
                }

                const float row_y = ImGui::GetCursorPosY();
                const float pill_sz = 20.0f;
                const float text_h = ImGui::GetTextLineHeight();
                ImGui::SetCursorPosY(row_y + std::max(0.0f, (pill_sz - text_h) * 0.5f));
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 380.0f);
                ImGui::TextColored(md::ui::ThemeColors::accent_amber, "%s", toast_msg.c_str());
                ImGui::PopTextWrapPos();

                ImGui::SameLine(0, 10.0f);
                ImGui::SetCursorPosY(row_y);
                {
                    ImVec2 bp0 = ImGui::GetCursorScreenPos();
                    ImVec2 bp1(bp0.x + pill_sz, bp0.y + pill_sz);
                    bool dismiss = ImGui::InvisibleButton("##DismissToastPill", ImVec2(pill_sz, pill_sz));
                    bool bhov    = ImGui::IsItemHovered();
                    ImDrawList* bdl = ImGui::GetWindowDrawList();
                    ImU32 bg_col = bhov ? lt_bg(IM_COL32(84, 56, 26, 255))
                                        : lt_bg(IM_COL32(60, 41, 21, 255));
                    ImU32 bd_col = bhov ? lt_bd(IM_COL32(196, 136, 56, 245))
                                        : lt_bd(IM_COL32(142, 98, 42, 215));
                    ImU32 x_col  = bhov ? lt_fg(IM_COL32(238, 192, 114, 255))
                                        : lt_fg(IM_COL32(196, 150, 84, 235));
                    bdl->AddRectFilled(bp0, bp1, bg_col, 5.0f);
                    bdl->AddRect(bp0, bp1, bd_col, 5.0f, 0, 1.0f);
                    const char* x_lbl = "X";
                    ImVec2 x_sz = ImGui::CalcTextSize(x_lbl);
                    float tx = static_cast<float>(static_cast<int>(bp0.x + (pill_sz - x_sz.x) * 0.5f));
                    float ty = static_cast<float>(static_cast<int>(bp0.y + (pill_sz - x_sz.y) * 0.5f));
                    bdl->AddText(ImVec2(tx, ty), x_col, x_lbl);
                    if (dismiss) clear_toast();
                }

                // Subtle bottom countdown bar
                if (!toast_msg.empty() && toast_duration > 0.0) {
                    float frac = static_cast<float>(std::clamp(toast_remaining / toast_duration, 0.0, 1.0));
                    ImVec2 wp = ImGui::GetWindowPos();
                    ImVec2 ws = ImGui::GetWindowSize();
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    dl->AddRectFilled(
                        ImVec2(wp.x + 2.0f, wp.y + ws.y - 2.5f),
                        ImVec2(wp.x + 2.0f + (ws.x - 4.0f) * frac, wp.y + ws.y - 0.5f),
                        lt_bd(IM_COL32(245, 158, 11, 220)),
                        1.0f
                    );
                }
            }
            ImGui::End();
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(2);

            if (toast_remaining <= 0.0) {
                clear_toast();
            }
        }

        // Render DX11 frame
        ImGui::Render();
        const float clear_color[4] = { md::ui::ThemeColors::bg_main.x, md::ui::ThemeColors::bg_main.y, md::ui::ThemeColors::bg_main.z, 1.00f };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear_color);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        g_pSwapChain->Present(1, 0); // VSync (~60 FPS smooth, low CPU)
    }

    // Graceful shutdown
    updater.shutdown();
    engine.stop();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return 0;
}
