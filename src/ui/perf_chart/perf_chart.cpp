#include "ui/perf_chart/perf_chart.h"
#include "ui/theme.h"
#include "implot.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace md::ui {

namespace {

ImU32 vec4_to_u32(const ImVec4& c, float alpha_override = -1.0f) {
    float a = (alpha_override >= 0.0f) ? alpha_override : c.w;
    return IM_COL32(
        static_cast<int>(std::clamp(c.x, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.y, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.z, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(a,   0.0f, 1.0f) * 255.0f)
    );
}

// Median of a small non-empty sliding-window sample buffer (in-place, O(N))
double compute_window_median(std::vector<double>& vals) {
    if (vals.empty()) return 0.0;
    const size_t n   = vals.size();
    const size_t mid = n / 2;
    std::nth_element(vals.begin(), vals.begin() + mid, vals.end());
    if (n % 2 == 1) return vals[mid];
    const double upper = vals[mid];
    const double lower = *std::max_element(vals.begin(), vals.begin() + mid);
    return 0.5 * (lower + upper);
}

// Non-clickable rounded status/metric pill with optional hover tooltip and trailing upward peak triangle
void draw_info_pill(const char* text,
                    const ImVec4& bg_col,
                    const ImVec4& border_col,
                    const ImVec4& text_col,
                    float pad_x,
                    float pill_h,
                    const char* tooltip,
                    bool trailing_peak_tri = false) {
    ImVec2 tsz = ImGui::CalcTextSize(text);
    const float tri_extra = trailing_peak_tri ? 10.0f : 0.0f;
    float w = tsz.x + pad_x * 2.0f + tri_extra;
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + w, p0.y + pill_h);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, vec4_to_u32(bg_col), 4.0f);
    dl->AddRect(p0, p1, vec4_to_u32(border_col), 4.0f, 0, 1.0f);
    float ty = p0.y + (pill_h - tsz.y) * 0.5f;
    ImU32 fg_u32 = vec4_to_u32(text_col);
    dl->AddText(ImVec2(p0.x + pad_x, ty), fg_u32, text);
    if (trailing_peak_tri) {
        float tcx = std::floor(p0.x + pad_x + tsz.x + 6.5f) + 0.5f;
        float tcy = std::floor(p0.y + pill_h * 0.5f) + 0.5f;
        dl->AddTriangleFilled(
            ImVec2(tcx, tcy - 2.6f),
            ImVec2(tcx - 3.0f, tcy + 2.4f),
            ImVec2(tcx + 3.0f, tcy + 2.4f),
            fg_u32
        );
    }
    ImGui::Dummy(ImVec2(w, pill_h));
    if (tooltip && tooltip[0] && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tooltip);
    }
}

// Clickable toggle pill: lit/vibrant when active, muted/dimmed when inactive
bool draw_toggle_pill(const char* label,
                      const char* id,
                      bool& active,
                      const ImVec4& accent_bg_on,
                      const ImVec4& accent_border_on,
                      const ImVec4& accent_text_on,
                      float pad_x,
                      float pill_h,
                      const char* tooltip) {
    ImVec2 tsz = ImGui::CalcTextSize(label);
    float w = tsz.x + pad_x * 2.0f;
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + w, p0.y + pill_h);

    bool clicked = ImGui::InvisibleButton(id, ImVec2(w, pill_h));
    if (clicked) active = !active;
    bool hovered = ImGui::IsItemHovered();

    ImVec4 bg, bd, fg;
    if (active) {
        bg = hovered ? ImVec4(std::min(1.0f, accent_bg_on.x * 1.25f),
                              std::min(1.0f, accent_bg_on.y * 1.25f),
                              std::min(1.0f, accent_bg_on.z * 1.25f), 1.0f)
                     : accent_bg_on;
        bd = accent_border_on;
        fg = accent_text_on;
    } else {
        bg = hovered ? lt_bg(ImVec4(0.16f, 0.20f, 0.27f, 1.0f)) : lt_bg(ImVec4(0.11f, 0.14f, 0.19f, 1.0f));
        bd = hovered ? lt_bd(ImVec4(accent_border_on.x, accent_border_on.y, accent_border_on.z, 0.55f))
                     : lt_bd(ImVec4(0.24f, 0.30f, 0.39f, 0.80f));
        fg = hovered ? lt_fg(ImVec4(0.76f, 0.81f, 0.88f, 1.0f)) : lt_fg(ImVec4(0.50f, 0.57f, 0.66f, 1.0f));
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, vec4_to_u32(bg), 4.0f);
    dl->AddRect(p0, p1, vec4_to_u32(bd), 4.0f, 0, active ? 1.2f : 1.0f);
    float ty = p0.y + (pill_h - tsz.y) * 0.5f;
    dl->AddText(ImVec2(p0.x + pad_x, ty), vec4_to_u32(fg), label);

    if (hovered && tooltip && tooltip[0]) {
        ImGui::SetTooltip("%s", tooltip);
    }
    return clicked;
}

// Draws a Windows 11-style thin horizontal dynamic tracker line across the plot with a live value label
void draw_horizontal_tracker(ImDrawList* dl,
                             const ImVec2& plot_pos,
                             const ImVec2& plot_size,
                             float py,
                             const ImVec4& color,
                             float line_thickness,
                             const char* label,
                             ImFont* font,
                             float right_offset_px,
                             std::vector<ImVec4>& placed_boxes) {
    float x0 = plot_pos.x;
    float x1 = plot_pos.x + plot_size.x;
    float y_clamped = std::clamp(py, plot_pos.y + 2.0f, plot_pos.y + plot_size.y - 2.0f);

    // Thin horizontal line spanning full plot width
    dl->AddLine(ImVec2(x0, y_clamped), ImVec2(x1, y_clamped), vec4_to_u32(color, 0.78f), line_thickness);

    if (!label || !label[0]) return;
    if (font) ImGui::PushFont(font);
    ImVec2 tsz = ImGui::CalcTextSize(label);
    float font_sz = ImGui::GetFontSize();

    float tx = x1 - tsz.x - 8.0f - right_offset_px;
    float ty = y_clamped - tsz.y - 3.0f;
    // Flip below the line if too close to top edge
    if (ty < plot_pos.y + 2.0f) {
        ty = y_clamped + 3.0f;
    }
    if (tx < plot_pos.x + 4.0f) tx = plot_pos.x + 4.0f;

    // Avoid overlapping previously placed tracker labels
    for (const auto& box : placed_boxes) {
        bool overlap_x = (tx < box.z + 6.0f) && (tx + tsz.x + 6.0f > box.x);
        bool overlap_y = (ty < box.w + 2.0f) && (ty + tsz.y + 2.0f > box.y);
        if (overlap_x && overlap_y) {
            // Shift left past the colliding label if there's space; otherwise nudge vertically
            float shifted_x = box.x - tsz.x - 10.0f;
            if (shifted_x >= plot_pos.x + 4.0f) {
                tx = shifted_x;
            } else {
                ty = (ty + tsz.y + 4.0f < plot_pos.y + plot_size.y - tsz.y)
                    ? (box.w + 3.0f)
                    : std::max(plot_pos.y + 2.0f, box.y - tsz.y - 3.0f);
            }
        }
    }

    // Subtle backing for crisp contrast over the curve (rgba(255,255,255,0.92) in Light Mode)
    dl->AddRectFilled(ImVec2(tx - 4.0f, ty - 1.0f),
                      ImVec2(tx + tsz.x + 4.0f, ty + tsz.y + 1.0f),
                      lt_pick<ImU32>(IM_COL32(12, 16, 24, 185), IM_COL32(255, 255, 255, 235)), 3.0f);
    if (is_light()) dl->AddRect(ImVec2(tx - 4.0f, ty - 1.0f), ImVec2(tx + tsz.x + 4.0f, ty + tsz.y + 1.0f), vec4_to_u32(color, 0.85f), 3.0f);
    dl->AddText(font ? font : ImGui::GetFont(), font_sz, ImVec2(tx, ty), vec4_to_u32(color, 0.98f), label);
    placed_boxes.push_back(ImVec4(tx - 4.0f, ty - 1.0f, tx + tsz.x + 4.0f, ty + tsz.y + 1.0f));

    if (font) ImGui::PopFont();
}

} // namespace

void render_perf_chart(const MetricsSnapshot& snap,
                       PerfChartState& st,
                       RangeSelection& sel,
                       const ChartFonts& fonts,
                       bool is_running,
                       float height) {
    const auto& sum = snap.summary;

    ImGui::BeginChild("##PerfChartPanel", ImVec2(0, height), true, ImGuiWindowFlags_NoScrollbar);

    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool compact = (avail_w < 680.0f);

    // --- Header: Always-visible PERFORMANCE title + matching-size buttons + checkboxes + Time/Lat ---
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(compact ? 5.0f : 7.0f, 4.0f));

    ImGui::AlignTextToFramePadding();
    if (fonts.med_bold) ImGui::PushFont(fonts.med_bold);
    ImGui::TextColored(ThemeColors::accent_cyan, "PERFORMANCE");
    if (fonts.med_bold) ImGui::PopFont();
    ImGui::SameLine(0, compact ? 6.0f : 10.0f);

    // Single unified toggle button: Tempo Real <-> Geral (fixed width so header never shifts)
    {
        const bool is_live = (st.view_mode == ChartViewMode::Live);
        const char* mode_lbl = is_live ? "Tempo Real" : (compact ? "Geral" : "Geral (0-100%)");
        const float mode_w   = compact ? 84.0f : 112.0f;
        ImGui::PushStyleColor(ImGuiCol_Button, is_live ? lt_bg(ImVec4(0.14f, 0.44f, 0.66f, 1.0f)) : lt_bg(ImVec4(0.16f, 0.36f, 0.46f, 1.0f)));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, is_live ? lt_bg(ImVec4(0.18f, 0.52f, 0.78f, 1.0f)) : lt_bg(ImVec4(0.22f, 0.46f, 0.58f, 1.0f)));
        if (ImGui::Button(mode_lbl, ImVec2(mode_w, 0.0f))) {
            st.view_mode = is_live ? ChartViewMode::General : ChartViewMode::Live;
        }
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", is_live
                ? "Modo Tempo Real ativo. Clique para alternar para visão Geral (0% -> 100%)."
                : "Modo Geral (0% -> 100%) ativo. Clique para voltar ao gráfico em Tempo Real.");
        }
    }

    static constexpr int kHorizDivs = 10;
    struct TimebasePreset {
        double sec_per_div;
        const char* label;
    };
    static constexpr TimebasePreset kTimebases[5] = {
        { 1.5, "1.5s/div" }, // 15s total (fastest standard speed)
        { 2.0, "2s/div"   }, // 20s total
        { 3.0, "3s/div"   }, // 30s total
        { 4.5, "4.5s/div" }, // 45s total
        { 6.0, "6s/div"   }, // 60s total (exact 60s edge-to-edge)
    };
    st.timebase_idx = std::clamp(st.timebase_idx, 0, 4);
    const auto& tb = kTimebases[st.timebase_idx];
    const double window_sec = tb.sec_per_div * kHorizDivs;

    if (st.view_mode == ChartViewMode::Live) {
        const float hdr_pill_h = ImGui::GetFrameHeight();
        const float hdr_pad_x  = compact ? 6.0f : 9.0f;

        ImGui::SameLine(0, compact ? 5.0f : 8.0f);
        draw_toggle_pill(compact ? "Lat." : "Latência", "##ToggleLatPill", st.show_latency,
                         lt_bg(ImVec4(0.28f, 0.13f, 0.44f, 1.0f)),
                         lt_bd(ImVec4(0.72f, 0.42f, 1.00f, 0.95f)),
                         lt_fg(ImVec4(0.90f, 0.76f, 1.00f, 1.0f)),
                         hdr_pad_x, hdr_pill_h,
                         "Linha roxa de pico de latência (ms) com escala no eixo direito.");

        ImGui::SameLine(0, compact ? 4.0f : 6.0f);
        draw_toggle_pill(compact ? "SO" : "Ruído SO", "##ToggleSOPill", st.show_os_noise,
                         lt_bg(ImVec4(0.38f, 0.25f, 0.05f, 1.0f)),
                         lt_bd(ImVec4(0.96f, 0.66f, 0.10f, 0.95f)),
                         lt_fg(ImVec4(1.00f, 0.87f, 0.45f, 1.0f)),
                         hdr_pad_x, hdr_pill_h,
                         "Faixa discreta âmbar na base indicando interferência do Windows.");

        // Always-visible right-aligned pair: [Time: X/div] [Lat: 100ms|Auto] directly above the right Y-axis
        const float time_btn_w = compact ? 84.0f : 96.0f;
        const float lat_btn_w  = compact ? 70.0f : 80.0f;
        const float pair_w     = time_btn_w + 3.0f + lat_btn_w;

        ImGui::SameLine(0, 4.0f);
        float rem = ImGui::GetContentRegionAvail().x;
        if (rem > pair_w) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - pair_w));
        }

        char time_lbl[32];
        snprintf(time_lbl, sizeof(time_lbl), "Time: %s", tb.label);
        if (ImGui::Button(time_lbl, ImVec2(time_btn_w, 0.0f))) {
            st.timebase_idx = (st.timebase_idx + 1) % 5;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Base de tempo da grade: %.1fs por quadrante (%.0fs de ponta a ponta em %d quadrantes).\nClique para alternar entre as 5 escalas (1.5s -> 6s/div).",
                              tb.sec_per_div, window_sec, kHorizDivs);
        }

        ImGui::SameLine(0, 3.0f);
        const bool is_auto = (st.y2_cap_ms <= 0.0f);
        const char* lat_lbl = is_auto ? "Lat: Auto" : "Lat: 100ms";
        if (is_auto) {
            ImGui::PushStyleColor(ImGuiCol_Button, lt_bg(ImVec4(0.32f, 0.20f, 0.48f, 1.0f)));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, lt_bg(ImVec4(0.42f, 0.26f, 0.62f, 1.0f)));
        }
        if (ImGui::Button(lat_lbl, ImVec2(lat_btn_w, 0.0f))) {
            st.y2_cap_ms = is_auto ? 100.0f : 0.0f;
        }
        if (is_auto) ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip(is_auto
                ? "Escala de latência Auto ativa (zoom no pico atual). Clique para voltar para 100ms fixos."
                : "Escala de latência fixa em 100ms (padrão). Clique para mudar para Auto (zoom em eventos).");
        }
    }

    ImGui::PopStyleVar();

    ImGui::Separator();

    // =========================================================================
    // MODE 1: UNIFIED LIVE (Win11 tracker for Speed; 10-div oscilloscope timebase!)
    // =========================================================================
    if (st.view_mode == ChartViewMode::Live) {
        const bool show_y2      = st.show_latency;
        const bool use_gb       = (sum.peak_speed_mbps >= 1000.0 || sum.current_speed_mbps >= 1000.0);
        const bool is_write_now = (!snap.time_slices.empty() && snap.time_slices.back().is_write);
        const ImVec4 speed_col  = ThemeColors::accent_green;

        // Refresh calm ~3 Hz real-time pill values from the recent ~1.3s window of the plotted curves.
        // When stopped/completed/paused, capture any final slice once and freeze on the last recent plateau.
        static constexpr double kPillWindowSec  = 1.3;
        static constexpr double kPillCadenceSec = 0.33;
        if (snap.time_slices.empty()) {
            st.pill_speed_mbps         = 0.0;
            st.pill_lat_ms             = 0.0;
            st.pill_last_update_ui_sec = -1.0;
            st.pill_last_slice_elapsed = -1.0;
            st.pill_last_slice_count   = 0;
        } else {
            const double t_latest      = snap.time_slices.back().elapsed_sec;
            const size_t n_slices      = snap.time_slices.size();
            const double ui_now        = ImGui::GetTime();
            const bool new_run         = (st.pill_last_update_ui_sec < 0.0) || (t_latest < st.pill_last_slice_elapsed);
            const bool has_new_slice   = (t_latest != st.pill_last_slice_elapsed) || (n_slices != st.pill_last_slice_count);
            const bool cadence_elapsed = (ui_now - st.pill_last_update_ui_sec) >= kPillCadenceSec;
            const bool should_refresh  = new_run ||
                (sum.state == EngineState::Running ? (has_new_slice && cadence_elapsed) : has_new_slice);

            if (should_refresh) {
                std::vector<double> win_spd, win_lat;
                win_spd.reserve(40);
                win_lat.reserve(40);
                const double win_start = t_latest - kPillWindowSec;
                for (auto it = snap.time_slices.rbegin(); it != snap.time_slices.rend(); ++it) {
                    if (!win_spd.empty() && it->elapsed_sec < win_start) break;
                    win_spd.push_back(it->speed_mbps);
                    win_lat.push_back(it->max_latency_ms);
                }
                st.pill_speed_mbps         = compute_window_median(win_spd);
                st.pill_lat_ms             = compute_window_median(win_lat);
                st.pill_last_update_ui_sec = ui_now;
                st.pill_last_slice_elapsed = t_latest;
                st.pill_last_slice_count   = n_slices;
            }
        }

        // --- Status & Live Metrics Pills (non-clickable, color-coded, values only) ---
        {
            const float pill_h = 21.0f;
            const float pad_x  = compact ? 6.0f : 8.0f;
            const float gap_x  = compact ? 4.0f : 6.0f;

            // 1. Status pill (changes color dynamically by EngineState)
            const char* st_txt = "Pronto";
            ImVec4 st_bg = lt_bg(ImVec4(0.16f, 0.20f, 0.27f, 1.0f));
            ImVec4 st_bd = lt_bd(ImVec4(0.32f, 0.39f, 0.50f, 0.90f));
            ImVec4 st_fg = lt_fg(ImVec4(0.75f, 0.81f, 0.89f, 1.0f));
            switch (sum.state) {
                case EngineState::Running:
                    st_txt = "Iniciado";
                    st_bg = lt_bg(ImVec4(0.08f, 0.32f, 0.20f, 1.0f));
                    st_bd = lt_bd(ImVec4(0.16f, 0.68f, 0.40f, 0.92f));
                    st_fg = lt_fg(ImVec4(0.42f, 0.96f, 0.64f, 1.0f));
                    break;
                case EngineState::Paused:
                    st_txt = "Pausado";
                    st_bg = lt_bg(ImVec4(0.35f, 0.24f, 0.05f, 1.0f));
                    st_bd = lt_bd(ImVec4(0.90f, 0.65f, 0.12f, 0.92f));
                    st_fg = lt_fg(ImVec4(1.00f, 0.85f, 0.32f, 1.0f));
                    break;
                case EngineState::Stopped:
                    st_txt = "Interrompido";
                    st_bg = lt_bg(ImVec4(0.35f, 0.13f, 0.14f, 1.0f));
                    st_bd = lt_bd(ImVec4(0.82f, 0.28f, 0.28f, 0.92f));
                    st_fg = lt_fg(ImVec4(1.00f, 0.58f, 0.58f, 1.0f));
                    break;
                case EngineState::Completed:
                    st_txt = "Concluído";
                    st_bg = lt_bg(ImVec4(0.08f, 0.25f, 0.38f, 1.0f));
                    st_bd = lt_bd(ImVec4(0.20f, 0.62f, 0.86f, 0.92f));
                    st_fg = lt_fg(ImVec4(0.50f, 0.88f, 1.00f, 1.0f));
                    break;
                case EngineState::Failed:
                    st_txt = "Erro";
                    st_bg = lt_bg(ImVec4(0.46f, 0.09f, 0.11f, 1.0f));
                    st_bd = lt_bd(ImVec4(0.95f, 0.28f, 0.28f, 0.95f));
                    st_fg = lt_fg(ImVec4(1.00f, 0.62f, 0.62f, 1.0f));
                    break;
                case EngineState::Idle:
                default:
                    break;
            }
            draw_info_pill(st_txt, st_bg, st_bd, st_fg, pad_x, pill_h,
                           sum.phase_label.empty() ? "Status do teste" : sum.phase_label.c_str());

            const char* sep = compact ? " | " : "  |  ";

            // 2. Progress % + Elapsed time pill (grey, values only)
            ImGui::SameLine(0, gap_x);
            char prog_buf[48];
            snprintf(prog_buf, sizeof(prog_buf), "%.1f%%%s%.1fs", sum.progress_pct, sep, sum.elapsed_sec);
            draw_info_pill(prog_buf,
                           lt_bg(ImVec4(0.17f, 0.21f, 0.27f, 1.0f)),
                           lt_bd(ImVec4(0.34f, 0.41f, 0.50f, 0.90f)),
                           lt_fg(ImVec4(0.86f, 0.90f, 0.95f, 1.0f)),
                           pad_x, pill_h,
                           "Progresso concluído | Tempo decorrido ativo");

            // 3. Real-time recent speed + Global peak speed pill (always green matching speed line; values only)
            ImGui::SameLine(0, gap_x);
            char spd_buf[64];
            snprintf(spd_buf, sizeof(spd_buf), "%s%s%s",
                     format_speed(st.pill_speed_mbps).c_str(),
                     sep,
                     format_speed(sum.peak_speed_mbps).c_str());
            ImVec4 spd_bg = lt_bg(ImVec4(0.07f, 0.24f, 0.14f, 1.0f));
            ImVec4 spd_bd = lt_bd(ImVec4(0.13f, 0.77f, 0.37f, 0.85f));
            ImVec4 spd_fg = lt_fg(ImVec4(0.26f, 0.92f, 0.52f, 1.0f));
            draw_info_pill(spd_buf, spd_bg, spd_bd, spd_fg, pad_x, pill_h,
                           "Velocidade em tempo real (janela recente) | Velocidade de pico", true);

            // 4. Real-time recent latency + Global max (peak) latency pill (purple matching latency line; values only)
            ImGui::SameLine(0, gap_x);
            char cur_lat_str[24], max_lat_str[24], lat_buf[64];
            if (st.pill_lat_ms >= 100.0) snprintf(cur_lat_str, sizeof(cur_lat_str), "%.1f ms", st.pill_lat_ms);
            else snprintf(cur_lat_str, sizeof(cur_lat_str), "%.2f ms", st.pill_lat_ms);
            if (sum.max_lat_ms >= 100.0) snprintf(max_lat_str, sizeof(max_lat_str), "%.1f ms", sum.max_lat_ms);
            else snprintf(max_lat_str, sizeof(max_lat_str), "%.2f ms", sum.max_lat_ms);
            snprintf(lat_buf, sizeof(lat_buf), "%s%s%s", cur_lat_str, sep, max_lat_str);
            draw_info_pill(lat_buf,
                           lt_bg(ImVec4(0.21f, 0.11f, 0.33f, 1.0f)),
                           lt_bd(ImVec4(0.66f, 0.33f, 0.97f, 0.85f)),
                           lt_fg(ImVec4(0.79f, 0.56f, 1.00f, 1.0f)),
                           pad_x, pill_h,
                           "Latência em tempo real (janela recente) | Latência máxima (pior pico)", true);
        }

        float rem_plot_h = std::max(85.0f, ImGui::GetContentRegionAvail().y);

        std::vector<double> xs, ys_speed, ys_lat;
        std::vector<double> noise_x, noise_y;
        std::vector<double> trim_x, trim_y;
        xs.reserve(snap.time_slices.size());
        ys_speed.reserve(snap.time_slices.size());
        if (st.show_latency) ys_lat.reserve(snap.time_slices.size());

        double t_max = snap.time_slices.empty() ? 0.0 : snap.time_slices.back().elapsed_sec;
        double x_max = std::max<double>(window_sec, t_max);
        double x_min = std::max(0.0, x_max - window_sec);

        double y_spd_max = use_gb ? 0.25 : 100.0;
        double y_ms_max  = 2.0;

        for (const auto& pt : snap.time_slices) {
            double v = use_gb ? (pt.speed_mbps / 1000.0) : pt.speed_mbps;
            xs.push_back(pt.elapsed_sec);
            ys_speed.push_back(v);
            if (st.show_latency) ys_lat.push_back(pt.max_latency_ms);

            // Auto-scale vertical axes strictly against the currently visible window [x_min, x_max]!
            if (pt.elapsed_sec >= x_min - 0.1) {
                if (v > y_spd_max) y_spd_max = v;
                if (st.show_latency && pt.max_latency_ms > y_ms_max) y_ms_max = pt.max_latency_ms;
            }
        }

        double y_spd_top = std::max(use_gb ? 0.5 : 100.0, y_spd_max * 1.18);
        double y_ms_top  = (st.y2_cap_ms > 0.0f)
            ? std::max<double>(st.y2_cap_ms, y_ms_max * 1.05)
            : std::max(2.0, y_ms_max * 1.22);

        for (const auto& pt : snap.time_slices) {
            if (pt.elapsed_sec < x_min - 0.1) continue;
            if (pt.is_mostly_trim) {
                trim_x.push_back(pt.elapsed_sec);
                trim_y.push_back(y_spd_top * 0.05);
            }
            if (st.show_os_noise && pt.os_noise) {
                noise_x.push_back(pt.elapsed_sec);
                noise_y.push_back(y_spd_top * 0.05);
            }
        }

        // Left Y1 & X1 stay clean without side numbers; exact 10-division oscilloscope grid on X1!
        ImPlotFlags pflags = ImPlotFlags_NoTitle | ImPlotFlags_NoMenus | ImPlotFlags_NoBoxSelect | ImPlotFlags_NoLegend | ImPlotFlags_NoFrame;
        ImPlotAxisFlags clean_axis = ImPlotAxisFlags_NoTickLabels | ImPlotAxisFlags_NoTickMarks | ImPlotAxisFlags_NoHighlight;

        if (ImPlot::BeginPlot("##LivePerfPlot", ImVec2(-1, rem_plot_h), pflags)) {
            ImPlot::SetupAxes(nullptr, nullptr, clean_axis, clean_axis);
            ImPlot::SetupAxisLimits(ImAxis_X1, x_min, x_max, ImPlotCond_Always);
            ImPlot::SetupAxisTicks(ImAxis_X1, x_min, x_max, kHorizDivs + 1); // Exact 10 oscilloscope divisions!
            ImPlot::SetupAxisLimits(ImAxis_Y1, 0.0, y_spd_top, ImPlotCond_Always);

            if (show_y2) {
                // Omit vertical "ms" text to save ~18px horizontal width (header "Lat: 100ms" already states unit)
                ImPlot::SetupAxis(ImAxis_Y2, nullptr, ImPlotAxisFlags_Opposite | ImPlotAxisFlags_NoGridLines | ImPlotAxisFlags_NoHighlight);
                ImPlot::SetupAxisLimits(ImAxis_Y2, 0.0, y_ms_top, ImPlotCond_Always);
            }

            if (is_light()) {
                ImDrawList* pdl = ImPlot::GetPlotDrawList();
                ImVec2 ppos = ImPlot::GetPlotPos();
                ImVec2 psize = ImPlot::GetPlotSize();
                float mid_y = std::floor(ppos.y + psize.y * 0.5f) + 0.5f;
                ImPlot::PushPlotClipRect();
                pdl->AddLine(ImVec2(ppos.x, mid_y), ImVec2(ppos.x + psize.x, mid_y), IM_COL32(148, 163, 184, 255), 1.0f); // #94A3B8
                ImPlot::PopPlotClipRect();
            }

            if (!trim_x.empty()) {
                ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
                ImPlot::SetNextFillStyle(lt_pick(ImVec4(0.36f, 0.56f, 0.78f, 0.55f), ImVec4(0.20f, 0.34f, 0.58f, 0.60f)));
                ImPlot::PlotBars("TRIM", trim_x.data(), trim_y.data(), static_cast<int>(trim_x.size()), 0.05);
            }

            if (st.show_os_noise && !noise_x.empty()) {
                ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
                ImPlot::SetNextFillStyle(lt_pick(ImVec4(0.96f, 0.62f, 0.04f, 0.45f), ImVec4(0.80f, 0.42f, 0.00f, 0.55f)));
                ImPlot::PlotBars("Ruído SO", noise_x.data(), noise_y.data(), static_cast<int>(noise_x.size()), 0.05);
            }

            if (!xs.empty()) {
                // Main speed curve (thin 1.25px)
                ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
                ImPlot::SetNextFillStyle(speed_col, 0.18f);
                ImPlot::PlotShaded("Velocidade", xs.data(), ys_speed.data(), static_cast<int>(xs.size()), 0.0);
                ImPlot::SetNextLineStyle(speed_col, 1.25f);
                ImPlot::PlotLine("Velocidade", xs.data(), ys_speed.data(), static_cast<int>(xs.size()));

                // Optional Latency line (thin purple 1.1px, uses right Y2 scale + horizontal live tracker)
                if (st.show_latency && !ys_lat.empty()) {
                    ImPlot::SetAxes(ImAxis_X1, ImAxis_Y2);
                    ImPlot::SetNextLineStyle(ThemeColors::accent_purple, 1.10f);
                    ImPlot::PlotLine("Latência", xs.data(), ys_lat.data(), static_cast<int>(xs.size()));
                }

                // --- Dynamic Horizontal Tracker Bars (Speed + optional Latency) ---
                ImDrawList* pdl = ImPlot::GetPlotDrawList();
                ImVec2 ppos = ImPlot::GetPlotPos();
                ImVec2 psize = ImPlot::GetPlotSize();
                std::vector<ImVec4> placed_boxes;

                ImPlot::PushPlotClipRect();

                // 1. Primary Speed horizontal bar + slightly bolder live speed readout
                {
                    double cur_v = ys_speed.back();
                    ImVec2 px = ImPlot::PlotToPixels(x_max, cur_v, ImAxis_X1, ImAxis_Y1);
                    char lbl[64];
                    snprintf(lbl, sizeof(lbl), "%s: %s",
                             is_write_now ? "Gravação" : "Velocidade",
                             format_speed(snap.time_slices.back().speed_mbps).c_str());
                    draw_horizontal_tracker(pdl, ppos, psize, px.y, speed_col, 1.10f,
                                            lbl, fonts.med_bold ? fonts.med_bold : fonts.regular,
                                            0.0f, placed_boxes);
                }

                // 2. Optional Latency horizontal bar + live peak readout (when Latency overlay is enabled)
                if (st.show_latency && !ys_lat.empty()) {
                    double cur_lat = ys_lat.back();
                    ImVec2 px = ImPlot::PlotToPixels(x_max, cur_lat, ImAxis_X1, ImAxis_Y2);
                    char lbl[48];
                    if (cur_lat >= 100.0) snprintf(lbl, sizeof(lbl), "Latência: %.1f ms", cur_lat);
                    else snprintf(lbl, sizeof(lbl), "Latência: %.2f ms", cur_lat);
                    const ImVec4 lat_tracker_col = lt_pick(ImVec4(0.76f, 0.50f, 1.00f, 1.0f), ThemeColors::accent_purple);
                    draw_horizontal_tracker(pdl, ppos, psize, px.y, lat_tracker_col, 1.00f,
                                            lbl, fonts.small_thin ? fonts.small_thin : fonts.regular,
                                            0.0f, placed_boxes);
                }

                ImPlot::PopPlotClipRect();
            }
            ImPlot::EndPlot();
        }
    }
    // =========================================================================
    // MODE 2: GENERAL (0% -> 100% full-disk view + drag-to-retest)
    // =========================================================================
    if (st.view_mode == ChartViewMode::General) {
        float plot_h = std::max(100.0f, ImGui::GetContentRegionAvail().y);
        const ImVec4 pass_colors[3] = {
            ThemeColors::accent_cyan,
            ThemeColors::accent_amber,
            ThemeColors::accent_purple
        };
        const char* pass_names[3] = { "Passada 1", "Passada 2", "Passada 3" };

        double max_spd = 100.0;
        for (int p = 0; p < 3; ++p) {
            for (const auto& b : snap.pass_bins[p]) {
                if (b.populated && b.speed_mbps > max_spd) max_spd = b.speed_mbps;
            }
        }
        double y_top = max_spd * 1.18;

        ImPlotFlags pflags = ImPlotFlags_NoTitle | ImPlotFlags_NoMenus | ImPlotFlags_NoBoxSelect | ImPlotFlags_NoFrame;
        ImPlotAxisFlags clean_y = ImPlotAxisFlags_NoTickLabels | ImPlotAxisFlags_NoTickMarks | ImPlotAxisFlags_NoHighlight;
        if (ImPlot::BeginPlot("##GeneralPlot", ImVec2(-1, plot_h), pflags)) {
            ImPlot::SetupAxes(nullptr, nullptr, ImPlotAxisFlags_NoHighlight, clean_y);
            ImPlot::SetupAxisLimits(ImAxis_X1, 0.0, 100.0, ImPlotCond_Always);
            ImPlot::SetupAxisLimits(ImAxis_Y1, 0.0, y_top, ImPlotCond_Always);
            ImPlot::SetupLegend(ImPlotLocation_NorthEast, ImPlotLegendFlags_Horizontal);

            if (is_light()) {
                ImDrawList* pdl = ImPlot::GetPlotDrawList();
                ImVec2 ppos = ImPlot::GetPlotPos();
                ImVec2 psize = ImPlot::GetPlotSize();
                float mid_y = std::floor(ppos.y + psize.y * 0.5f) + 0.5f;
                ImPlot::PushPlotClipRect();
                pdl->AddLine(ImVec2(ppos.x, mid_y), ImVec2(ppos.x + psize.x, mid_y), IM_COL32(148, 163, 184, 255), 1.0f); // #94A3B8
                ImPlot::PopPlotClipRect();
            }

            for (int p = 0; p < 3; ++p) {
                std::vector<double> gx, gy;
                for (const auto& b : snap.pass_bins[p]) {
                    if (b.populated) {
                        gx.push_back(b.lba_center_pct);
                        gy.push_back(b.speed_mbps);
                    }
                }
                if (!gx.empty()) {
                    if (p == 0) {
                        ImPlot::SetNextFillStyle(pass_colors[p], 0.14f);
                        ImPlot::PlotShaded(pass_names[p], gx.data(), gy.data(), static_cast<int>(gx.size()), 0.0);
                    }
                    ImPlot::SetNextLineStyle(pass_colors[p], 1.20f);
                    ImPlot::PlotLine(pass_names[p], gx.data(), gy.data(), static_cast<int>(gx.size()));
                }
            }

            const double disk_total = static_cast<double>(std::max<uint64_t>(1, sum.disk_total_lbas));
            const double disk_cursor_pct = (is_running || sum.total_cmds > 0)
                ? std::clamp(100.0 * static_cast<double>(sum.current_lba) / disk_total, 0.0, 100.0)
                : 0.0;

            if (sum.is_partial_retest) {
                double r0 = std::clamp(100.0 * static_cast<double>(sum.range_start_lba) / disk_total, 0.0, 100.0);
                double r1 = std::clamp(100.0 * static_cast<double>(sum.range_end_lba)   / disk_total, 0.0, 100.0);
                ImDrawList* pdl = ImPlot::GetPlotDrawList();
                ImPlot::PushPlotClipRect();
                if (r0 > 0.01) {
                    pdl->AddRectFilled(ImPlot::PlotToPixels(0.0, y_top), ImPlot::PlotToPixels(r0, 0.0), lt_pick<ImU32>(IM_COL32(10, 13, 19, 170), IM_COL32(205, 210, 218, 185)));
                }
                if (r1 < 99.99) {
                    pdl->AddRectFilled(ImPlot::PlotToPixels(r1, y_top), ImPlot::PlotToPixels(100.0, 0.0), lt_pick<ImU32>(IM_COL32(10, 13, 19, 170), IM_COL32(205, 210, 218, 185)));
                }
                pdl->AddRect(ImPlot::PlotToPixels(r0, y_top), ImPlot::PlotToPixels(r1, 0.0), lt_bd(IM_COL32(250, 204, 21, 230)), 0.0f, 0, 1.4f);
                ImPlot::PopPlotClipRect();
            }

            if (is_running || sum.total_cmds > 0) {
                double cur_x = disk_cursor_pct;
                ImPlot::SetNextLineStyle(lt_pick(ImVec4(1.0f, 1.0f, 1.0f, 0.45f), ImVec4(0.06f, 0.08f, 0.12f, 0.65f)), 1.0f);
                ImPlot::PlotInfLines("##Cursor", &cur_x, 1);

                // Horizontal tracker line in General mode too!
                if (sum.current_speed_mbps > 0.0) {
                    ImDrawList* pdl = ImPlot::GetPlotDrawList();
                    ImVec2 ppos = ImPlot::GetPlotPos();
                    ImVec2 psize = ImPlot::GetPlotSize();
                    std::vector<ImVec4> placed;
                    ImPlot::PushPlotClipRect();
                    ImVec2 px = ImPlot::PlotToPixels(100.0, sum.current_speed_mbps, ImAxis_X1, ImAxis_Y1);
                    char lbl[64];
                    snprintf(lbl, sizeof(lbl), "Velocidade: %s", format_speed(sum.current_speed_mbps).c_str());
                    draw_horizontal_tracker(pdl, ppos, psize, px.y, ThemeColors::accent_cyan, 1.0f,
                                            lbl, fonts.med_bold ? fonts.med_bold : fonts.regular,
                                            0.0f, placed);
                    ImPlot::PopPlotClipRect();
                }
            }

            if (ImPlot::IsPlotHovered()) {
                sel.keep_this_frame = true;
                ImPlotPoint mp = ImPlot::GetPlotMousePos();
                double mx = std::clamp(mp.x, 0.0, 100.0);
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    st.dragging_general = true;
                    sel.active    = true;
                    sel.start_pct = mx;
                    sel.end_pct   = mx;
                }
                if (st.dragging_general && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    sel.end_pct = mx;
                }
            }
            if (st.dragging_general && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                st.dragging_general = false;
            }
            if (st.dragging_general) sel.dragging_any = true;

            if (sel.active) {
                double s0 = std::min(sel.start_pct, sel.end_pct);
                double s1 = std::max(sel.start_pct, sel.end_pct);
                if (s1 - s0 < 0.05) { s0 = std::max(0.0, s0 - 1.0); s1 = std::min(100.0, s1 + 1.0); }
                ImVec2 pmin = ImPlot::PlotToPixels(s0, y_top);
                ImVec2 pmax = ImPlot::PlotToPixels(s1, 0.0);
                ImDrawList* dl = ImPlot::GetPlotDrawList();
                ImPlot::PushPlotClipRect();
                dl->AddRectFilled(pmin, pmax, lt_bg(IM_COL32(250, 204, 21, 55)));
                dl->AddRect(pmin, pmax, lt_bd(IM_COL32(250, 204, 21, 220)), 0.0f, 0, 1.2f);
                ImPlot::PopPlotClipRect();
            }

            ImPlot::EndPlot();
        }
    }

    ImGui::EndChild();
}

} // namespace md::ui
