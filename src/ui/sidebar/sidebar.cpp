#include "ui/sidebar/sidebar.h"
#include "ui/theme.h"
#include "imgui.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace md::ui {

namespace {

ImU32 to_u32(const ImVec4& c, float alpha_mul = 1.0f) {
    return IM_COL32(
        static_cast<int>(std::clamp(c.x, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.y, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.z, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.w * alpha_mul, 0.0f, 1.0f) * 255.0f)
    );
}

// Draws a sleek rounded colored badge pill matching MonkeyDisk's visual language.
// Returns total pill width and outputs screen rect for optional hover tooltip.
float draw_badge_pill(ImDrawList* dl,
                      ImVec2 pos,
                      const char* text,
                      const ImVec4& bg,
                      const ImVec4& border,
                      const ImVec4& fg,
                      float pad_x = 7.0f,
                      float height = 19.0f,
                      ImVec2* out_max = nullptr,
                      bool trailing_peak_tri = false) {
    ImVec2 tsz = ImGui::CalcTextSize(text);
    const float tri_extra = trailing_peak_tri ? 9.0f : 0.0f;
    float w = std::ceil(tsz.x + pad_x * 2.0f + tri_extra);
    ImVec2 p1(pos.x + w, pos.y + height);
    dl->AddRectFilled(pos, p1, to_u32(bg), 4.5f);
    dl->AddRect(pos, p1, to_u32(border), 4.5f, 0, 1.05f);
    float tx = std::floor(pos.x + pad_x);
    float ty = std::floor(pos.y + (height - tsz.y) * 0.5f);
    ImU32 fg_u32 = to_u32(fg);
    dl->AddText(ImVec2(tx, ty), fg_u32, text);
    if (trailing_peak_tri) {
        float tcx = std::floor(tx + tsz.x + 5.5f) + 0.5f;
        float tcy = std::floor(pos.y + height * 0.5f) + 0.5f;
        dl->AddTriangleFilled(
            ImVec2(tcx, tcy - 2.6f),
            ImVec2(tcx - 2.9f, tcy + 2.4f),
            ImVec2(tcx + 2.9f, tcy + 2.4f),
            fg_u32
        );
    }
    if (out_max) *out_max = p1;
    return w;
}

void draw_thin_bar(ImDrawList* dl, ImVec2 p0, float w, float h, float frac, ImU32 track_col, ImU32 fill_col) {
    frac = std::clamp(frac, 0.0f, 1.0f);
    const float r = h * 0.5f;
    dl->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + h), track_col, r);
    if (frac > 0.005f) {
        float fw = std::max(h, w * frac);
        dl->AddRectFilled(p0, ImVec2(p0.x + std::min(w, fw), p0.y + h), fill_col, r);
    }
}

// Typical consumer TLC reference TBW (in GB) based on drive capacity (~0.6 TB per GB, snapped to industry tiers)
double typical_tbw_ref_gb(uint64_t total_bytes) {
    double cap_gb = static_cast<double>(total_bytes) / (1000.0 * 1000.0 * 1000.0);
    if (cap_gb <= 160.0)  return 75.0   * 1024.0;
    if (cap_gb <= 320.0)  return 150.0  * 1024.0;
    if (cap_gb <= 640.0)  return 300.0  * 1024.0;
    if (cap_gb <= 1280.0) return 600.0  * 1024.0;
    if (cap_gb <= 2560.0) return 1200.0 * 1024.0;
    if (cap_gb <= 5120.0) return 2400.0 * 1024.0;
    return std::max(150.0, cap_gb * 0.60) * 1024.0;
}

void format_tb_or_gb_compact(double gb, char* buf, size_t sz) {
    if (gb >= 1024.0) {
        double tb = gb / 1024.0;
        if (tb >= 100.0) snprintf(buf, sz, "%.0f TB", tb);
        else snprintf(buf, sz, "%.1f TB", tb);
    } else if (gb >= 10.0) {
        snprintf(buf, sz, "%.0f GB", gb);
    } else {
        snprintf(buf, sz, "%.1f GB", gb);
    }
}

} // namespace

SidebarActions render_sidebar(const DiskInfo* disk,
                              const TelemetrySnapshot& tel,
                              float width,
                              bool& pause_telemetry_during_scan,
                              bool is_scanning_active) {
    SidebarActions act;

    ImGui::BeginChild("##Sidebar", ImVec2(width, 0), true);

    if (!disk) {
        ImGui::TextDisabled("Nenhum SSD selecionado.");
        ImGui::EndChild();
        return act;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float card_pad = 7.0f;
    const ImU32 card_bg  = lt_pick<ImU32>(IM_COL32(25, 32, 46, 255), IM_COL32(255, 255, 255, 255)); // #FFFFFF
    const ImU32 card_bd  = lt_pick<ImU32>(IM_COL32(46, 58, 80, 235), IM_COL32(203, 213, 225, 255)); // #CBD5E1
    const ImU32 chip_bg  = lt_pick<ImU32>(IM_COL32(19, 25, 36, 255), IM_COL32(248, 250, 252, 255)); // #F8FAFC
    const ImU32 chip_bd  = lt_pick<ImU32>(IM_COL32(42, 54, 74, 210), IM_COL32(203, 213, 225, 255)); // #CBD5E1
    const ImU32 track_bg = lt_pick<ImU32>(IM_COL32(16, 21, 31, 255), IM_COL32(226, 232, 240, 255)); // #E2E8F0

    // =========================================================================
    // SECTION 1: TELEMETRIA (Cards gráficos — Temperatura + Saúde/Dados + SMART)
    // =========================================================================
    const float full_w = ImGui::GetContentRegionAvail().x;
    ImGuiIO& io = ImGui::GetIO();
    ImFont* small_font = (io.Fonts->Fonts.Size >= 3 && io.Fonts->Fonts[2]) ? io.Fonts->Fonts[2] : ImGui::GetFont();
    ImFont* bold_font  = (io.Fonts->Fonts.Size >= 2 && io.Fonts->Fonts[1]) ? io.Fonts->Fonts[1] : ImGui::GetFont();
    ImFont* pct_font   = (io.Fonts->Fonts.Size >= 5 && io.Fonts->Fonts[4]) ? io.Fonts->Fonts[4] : ImGui::GetFont();
    const float sm_sz  = small_font->FontSize;
    const float bd_sz  = bold_font->FontSize;
    const float pct_sz = pct_font->FontSize;

    // -------------------------------------------------------------------------
    // Card 1: TEMPERATURA (Título + [Cur | Peak ▴] + [Sensor] + [SMART] + Bar)
    // -------------------------------------------------------------------------
    {
        const float title_gap = 4.0f;
        const float title_h   = bd_sz;
        const float pill_h    = 19.0f;
        const float bar_h     = 6.0f;
        const bool has_bar    = tel.has_temperature;
        const float card_h    = card_pad * 2.0f + title_h + title_gap + pill_h + (has_bar ? (6.0f + bar_h) : 0.0f);

        ImU32 temp_card_bg = card_bg;
        ImU32 temp_card_bd = card_bd;
        float temp_bd_th   = 1.0f;
        ImVec4 temp_title_col = ThemeColors::text_muted;
        if (tel.has_temperature) {
            if (tel.temperature_c >= 70) {
                temp_card_bg   = lt_pick<ImU32>(IM_COL32(38, 16, 19, 235), card_bg);
                temp_card_bd   = lt_bd(IM_COL32(239, 68, 68, 225));
                temp_bd_th     = 1.25f;
                temp_title_col = lt_fg(ImVec4(1.00f, 0.56f, 0.56f, 1.0f));
            } else if (tel.temperature_c >= 55) {
                temp_card_bg   = lt_pick<ImU32>(IM_COL32(34, 24, 14, 235), card_bg);
                temp_card_bd   = lt_bd(IM_COL32(242, 158, 31, 215));
                temp_bd_th     = 1.20f;
                temp_title_col = lt_fg(ImVec4(1.00f, 0.80f, 0.34f, 1.0f));
            } else {
                temp_card_bg   = lt_pick<ImU32>(IM_COL32(14, 28, 24, 235), card_bg);
                temp_card_bd   = lt_bd(IM_COL32(34, 138, 82, 180));
                temp_bd_th     = 1.10f;
                temp_title_col = lt_fg(ImVec4(0.42f, 0.95f, 0.64f, 1.0f));
            }
        }

        ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImVec2 p1(p0.x + full_w, p0.y + card_h);
        dl->AddRectFilled(p0, p1, temp_card_bg, 5.0f);
        dl->AddRect(p0, p1, temp_card_bd, 5.0f, 0, temp_bd_th);

        float ix = p0.x + card_pad;
        float ty = p0.y + card_pad;
        float inner_w = full_w - card_pad * 2.0f;

        // Card title: TEMPERATURA (uppercase, bold, centered, dynamic thermal color)
        const char* temp_hdr = "TEMPERATURA";
        ImVec2 th_sz = bold_font->CalcTextSizeA(bd_sz, FLT_MAX, 0.0f, temp_hdr);
        dl->AddText(bold_font, bd_sz,
                    ImVec2(std::floor(ix + (inner_w - th_sz.x) * 0.5f), std::floor(ty)),
                    to_u32(temp_title_col), temp_hdr);

        float iy = ty + title_h + title_gap;

        bool has_minmax = tel.has_temperature &&
                          tel.temp_max_observed_c >= tel.temp_min_observed_c &&
                          tel.temp_min_observed_c < 200;

        // 1. Combined Temperature Pill: [Current | Peak ▴] (values only, no labels)
        char temp_lbl[32];
        bool show_peak_tri = false;
        ImVec4 t_bg, t_bd, t_fg;
        if (tel.has_temperature) {
            if (has_minmax) {
                snprintf(temp_lbl, sizeof(temp_lbl), "%d° | %d°", tel.temperature_c, tel.temp_max_observed_c);
                show_peak_tri = true;
            } else {
                snprintf(temp_lbl, sizeof(temp_lbl), "%d°", tel.temperature_c);
            }
            if (tel.temperature_c >= 70) {
                t_bg = lt_bg(ImVec4(0.46f, 0.11f, 0.13f, 1.0f));
                t_bd = lt_bd(ImVec4(0.94f, 0.28f, 0.30f, 0.95f));
                t_fg = lt_fg(ImVec4(1.00f, 0.78f, 0.78f, 1.0f));
            } else if (tel.temperature_c >= 55) {
                t_bg = lt_bg(ImVec4(0.42f, 0.24f, 0.06f, 1.0f));
                t_bd = lt_bd(ImVec4(0.95f, 0.62f, 0.12f, 0.95f));
                t_fg = lt_fg(ImVec4(1.00f, 0.86f, 0.50f, 1.0f));
            } else {
                t_bg = lt_bg(ImVec4(0.08f, 0.32f, 0.20f, 1.0f));
                t_bd = lt_bd(ImVec4(0.18f, 0.78f, 0.42f, 0.95f));
                t_fg = lt_fg(ImVec4(0.52f, 0.98f, 0.70f, 1.0f));
            }
        } else {
            snprintf(temp_lbl, sizeof(temp_lbl), "N/D");
            t_bg = lt_bg(ImVec4(0.14f, 0.17f, 0.23f, 1.0f));
            t_bd = lt_bd(ImVec4(0.30f, 0.36f, 0.46f, 0.9f));
            t_fg = ThemeColors::text_muted;
        }
        ImVec2 temp_p0(ix, iy), temp_p1;
        float tw = draw_badge_pill(dl, temp_p0, temp_lbl, t_bg, t_bd, t_fg, 4.5f, pill_h, &temp_p1, show_peak_tri);

        // 2. Right-aligned "SMART" live/frozen status pill (always visible)
        const bool smart_frozen = (is_scanning_active && pause_telemetry_during_scan);
        const char* smart_lbl   = "SMART";
        const float smart_pad_x = 4.5f;
        const float smart_w     = std::ceil(ImGui::CalcTextSize(smart_lbl).x + smart_pad_x * 2.0f);
        ImVec2 sm_p0(ix + inner_w - smart_w, iy), sm_p1;
        ImVec4 sm_bg = smart_frozen ? lt_bg(ImVec4(0.20f, 0.16f, 0.12f, 1.0f)) : lt_bg(ImVec4(0.08f, 0.24f, 0.35f, 1.0f));
        ImVec4 sm_bd = smart_frozen ? lt_bd(ImVec4(0.62f, 0.46f, 0.22f, 0.88f)) : lt_bd(ImVec4(0.22f, 0.74f, 0.97f, 0.95f));
        ImVec4 sm_fg = smart_frozen ? lt_fg(ImVec4(0.82f, 0.68f, 0.44f, 1.0f)) : lt_fg(ImVec4(0.66f, 0.92f, 1.00f, 1.0f));
        draw_badge_pill(dl, sm_p0, smart_lbl, sm_bg, sm_bd, sm_fg, smart_pad_x, pill_h, &sm_p1);

        // 3. Compact Sensor Status Pill between Temp and SMART
        const char* sens_lbl = "N/D";
        const char* sens_tip = "Sem leitura de sensor térmico neste SSD.";
        ImVec4 s_bg = lt_bg(ImVec4(0.14f, 0.17f, 0.23f, 1.0f));
        ImVec4 s_bd = lt_bd(ImVec4(0.30f, 0.36f, 0.46f, 0.85f));
        ImVec4 s_fg = ThemeColors::text_muted;
        const float mid_avail = sm_p0.x - (ix + tw + 6.0f);
        switch (tel.temp_status) {
            case TempSensorStatus::RealVarying:
                sens_lbl = "Real";
                sens_tip = "Sensor térmico real confirmado: a temperatura variou nesta sessão.";
                s_bg = lt_bg(ImVec4(0.08f, 0.25f, 0.17f, 1.0f));
                s_bd = lt_bd(ImVec4(0.18f, 0.65f, 0.36f, 0.90f));
                s_fg = lt_fg(ImVec4(0.52f, 0.94f, 0.68f, 1.0f));
                break;
            case TempSensorStatus::PossiblyFixed:
                sens_lbl = "Fixo?";
                sens_tip = "Sensor possivelmente fixo/simulado: a temperatura não variou mesmo após carga.";
                s_bg = lt_bg(ImVec4(0.36f, 0.22f, 0.06f, 1.0f));
                s_bd = lt_bd(ImVec4(0.88f, 0.56f, 0.14f, 0.90f));
                s_fg = lt_fg(ImVec4(1.00f, 0.82f, 0.45f, 1.0f));
                break;
            case TempSensorStatus::WaitingLoad:
                sens_lbl = (mid_avail < 48.0f) ? "Ag." : "Aguard.";
                sens_tip = "Aguardando carga (inicie um teste de leitura/escrita) para confirmar se o sensor varia de verdade.";
                break;
            default:
                sens_lbl = "N/D";
                break;
        }
        ImVec2 sens_p0(ix + tw + 3.0f, iy), sens_p1{};
        if (mid_avail >= 24.0f) {
            draw_badge_pill(dl, sens_p0, sens_lbl, s_bg, s_bd, s_fg, 4.0f, pill_h, &sens_p1);
        }

        const char* smart_tip = smart_frozen
            ? "SMART: Leitura CONGELADA durante o teste\nA atualização de temperatura e S.M.A.R.T. está pausada enquanto a varredura roda.\nVocê pode alterar isso no botão \"Pausar SMART no teste\" abaixo."
            : "SMART: Leitura em tempo real ATIVA\nA temperatura e os contadores S.M.A.R.T. estão sendo atualizados ao vivo.\nVocê pode pausar durante os testes no botão \"Pausar SMART no teste\" abaixo.";

        // 4. Thermal Gauge Bar (20°C -> 80°C) showing session min..max span + live pip
        if (has_bar) {
            float bar_y = iy + pill_h + 6.0f;
            const float t_lo = 20.0f;
            const float t_hi = 80.0f;
            auto t_to_x = [&](float tc) {
                float f = std::clamp((tc - t_lo) / (t_hi - t_lo), 0.0f, 1.0f);
                return ix + f * inner_w;
            };

            float x55 = t_to_x(55.0f);
            float x70 = t_to_x(70.0f);
            dl->AddRectFilled(ImVec2(ix, bar_y), ImVec2(ix + inner_w, bar_y + bar_h), track_bg, 3.0f);
            dl->AddRectFilled(ImVec2(ix, bar_y), ImVec2(x55, bar_y + bar_h), lt_bg(IM_COL32(22, 68, 44, 110)), 3.0f, ImDrawFlags_RoundCornersLeft);
            dl->AddRectFilled(ImVec2(x55, bar_y), ImVec2(x70, bar_y + bar_h), lt_bg(IM_COL32(115, 74, 16, 120)), 0.0f);
            dl->AddRectFilled(ImVec2(x70, bar_y), ImVec2(ix + inner_w, bar_y + bar_h), lt_bg(IM_COL32(120, 32, 36, 125)), 3.0f, ImDrawFlags_RoundCornersRight);

            if (has_minmax) {
                float xm0 = t_to_x(static_cast<float>(tel.temp_min_observed_c));
                float xm1 = t_to_x(static_cast<float>(tel.temp_max_observed_c));
                if (xm1 - xm0 < 3.0f) { xm0 = std::max(ix, xm0 - 1.5f); xm1 = std::min(ix + inner_w, xm0 + 3.0f); }
                dl->AddRectFilled(ImVec2(xm0, bar_y + 1.0f), ImVec2(xm1, bar_y + bar_h - 1.0f),
                                  lt_pick<ImU32>(IM_COL32(190, 220, 255, 130), IM_COL32(16, 36, 84, 150)), 2.0f);
            }

            float xc = t_to_x(static_cast<float>(tel.temperature_c));
            ImU32 cur_col = (tel.temperature_c >= 70) ? to_u32(ThemeColors::accent_red)
                          : (tel.temperature_c >= 55) ? to_u32(ThemeColors::accent_amber)
                          : to_u32(ThemeColors::accent_green);
            dl->AddRectFilled(ImVec2(std::max(ix, xc - 2.5f), bar_y - 1.0f),
                              ImVec2(std::min(ix + inner_w, xc + 2.5f), bar_y + bar_h + 1.0f),
                              cur_col, 2.0f);
        }

        ImGui::Dummy(ImVec2(full_w, card_h));
        if (ImGui::IsItemHovered()) {
            if (ImGui::IsMouseHoveringRect(sm_p0, sm_p1)) {
                ImGui::SetTooltip("%s", smart_tip);
            } else if (ImGui::IsMouseHoveringRect(sens_p0, sens_p1)) {
                ImGui::SetTooltip("%s", sens_tip);
            } else if (tel.has_temperature) {
                ImGui::SetTooltip("Temperatura atual: %d °C  |  Pico na sessão: %d °C (Mín: %d °C)\nStatus do sensor: %s\nEscala da barra: 20 °C (frio) → 55 °C (morno) → 70+ °C (quente).",
                                  tel.temperature_c, tel.temp_max_observed_c, tel.temp_min_observed_c, sens_tip);
            } else {
                ImGui::SetTooltip("%s", sens_tip);
            }
        }
    }

    // -------------------------------------------------------------------------
    // Card 2: UNIFICADO (SAÚDE | SPARE + USO | LIGADO + GRAVADO | LIDO)
    // -------------------------------------------------------------------------
    {
        enum class CardLevel : uint8_t { Unavailable = 0, Healthy, Warning, Critical };

        // --- Saúde classification (internal NAND wear % only; media/firmware alerts belong to the S.M.A.R.T. card) ---
        CardLevel health_lvl = CardLevel::Unavailable;
        if (tel.available && tel.has_health_percent) {
            if (tel.health_percent <= 20) {
                health_lvl = CardLevel::Critical;
            } else if (tel.health_percent <= 60) {
                health_lvl = CardLevel::Warning;
            } else {
                health_lvl = CardLevel::Healthy;
            }
        }

        // --- Spare classification (strict NAND reserve block thresholds) ---
        // 95-100% = Saudável | 80-94% = Alerta | < 80% = Crítico
        CardLevel spare_lvl = CardLevel::Unavailable;
        if (tel.available && tel.has_available_spare) {
            if (tel.available_spare_percent < 80) {
                spare_lvl = CardLevel::Critical;
            } else if (tel.available_spare_percent < 95) {
                spare_lvl = CardLevel::Warning;
            } else {
                spare_lvl = CardLevel::Healthy;
            }
        }

        const bool any_critical = (health_lvl == CardLevel::Critical || spare_lvl == CardLevel::Critical);
        const bool any_warning  = !any_critical && (health_lvl == CardLevel::Warning || spare_lvl == CardLevel::Warning);

        const UsageEstimate usage_est = estimate_real_usage(tel);
        const bool show_usage_est     = usage_est.valid;

        const float hs_pad_y   = 6.0f;
        const float hs_pill_h  = 18.0f;
        const float hs_sub_h   = hs_pad_y + sm_sz + 4.0f + hs_pill_h + 4.0f + pct_sz + hs_pad_y;

        const float row_gap    = 6.0f;
        const float sub_pad_y  = 5.0f;
        const float sub_pad_x  = 6.0f;
        const float uso_top_h  = sub_pad_y + sm_sz + 3.0f + bd_sz + sub_pad_y;
        const float est_pad_y  = 4.5f;
        const float uso_foot_h = show_usage_est ? (1.0f + est_pad_y + sm_sz + est_pad_y) : 0.0f;
        const float uso_sub_h  = uso_top_h + uso_foot_h;

        const float bar_h      = 5.0f;
        const float io_sub_h   = sub_pad_y + sm_sz + 3.0f + sm_sz + 4.0f + bar_h + sub_pad_y;

        const float card_h     = card_pad * 2.0f + hs_sub_h + row_gap + uso_sub_h + row_gap + io_sub_h;

        ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImVec2 p1(p0.x + full_w, p0.y + card_h);
        dl->AddRectFilled(p0, p1, card_bg, 5.0f);
        ImU32 outer_bd = any_critical ? lt_bd(IM_COL32(239, 68, 68, 210))
                       : (any_warning ? lt_bd(IM_COL32(242, 158, 31, 175)) : card_bd);
        dl->AddRect(p0, p1, outer_bd, 5.0f, 0, any_critical ? 1.2f : 1.0f);

        const float ix      = p0.x + card_pad;
        float iy            = p0.y + card_pad;
        const float inner_w = full_w - card_pad * 2.0f;

        // --- Row 1: SAÚDE | SPARE ---
        const float hs_gap_x  = 6.0f;
        const float hs_left_w = std::floor((inner_w - hs_gap_x) * 0.5f);
        const float hs_right_w = inner_w - hs_gap_x - hs_left_w;

        auto draw_metric_subcard = [&](ImVec2 s0, float sw, const char* title, CardLevel lvl, const char* pct_txt) {
            ImVec2 s1(s0.x + sw, s0.y + hs_sub_h);

            ImU32 s_bg = chip_bg;
            ImU32 s_bd = chip_bd;
            ImVec4 p_bg = lt_bg(ImVec4(0.14f, 0.17f, 0.23f, 1.0f));
            ImVec4 p_bd = lt_bd(ImVec4(0.30f, 0.36f, 0.46f, 0.90f));
            ImVec4 p_fg = ThemeColors::text_muted;
            ImVec4 v_fg = ThemeColors::text_muted;
            const char* st_lbl = "N/D";

            switch (lvl) {
                case CardLevel::Healthy:
                    st_lbl = "Saudável";
                    s_bg   = lt_bg(IM_COL32(14, 28, 24, 235));
                    s_bd   = lt_bd(IM_COL32(34, 118, 72, 165));
                    p_bg   = lt_bg(ImVec4(0.08f, 0.32f, 0.20f, 1.0f));
                    p_bd   = lt_bd(ImVec4(0.18f, 0.78f, 0.42f, 0.95f));
                    p_fg   = lt_fg(ImVec4(0.56f, 0.98f, 0.72f, 1.0f));
                    v_fg   = lt_fg(ImVec4(0.62f, 0.98f, 0.76f, 1.0f));
                    break;
                case CardLevel::Warning:
                    st_lbl = "Alerta";
                    s_bg   = lt_bg(IM_COL32(34, 24, 13, 235));
                    s_bd   = lt_bd(IM_COL32(180, 118, 24, 185));
                    p_bg   = lt_bg(ImVec4(0.42f, 0.24f, 0.06f, 1.0f));
                    p_bd   = lt_bd(ImVec4(0.95f, 0.62f, 0.12f, 0.95f));
                    p_fg   = lt_fg(ImVec4(1.00f, 0.86f, 0.50f, 1.0f));
                    v_fg   = lt_fg(ImVec4(1.00f, 0.84f, 0.46f, 1.0f));
                    break;
                case CardLevel::Critical:
                    st_lbl = "Crítico";
                    s_bg   = lt_bg(IM_COL32(38, 16, 19, 235));
                    s_bd   = lt_bd(IM_COL32(215, 62, 66, 200));
                    p_bg   = lt_bg(ImVec4(0.44f, 0.11f, 0.13f, 1.0f));
                    p_bd   = lt_bd(ImVec4(0.94f, 0.28f, 0.30f, 0.95f));
                    p_fg   = lt_fg(ImVec4(1.00f, 0.78f, 0.78f, 1.0f));
                    v_fg   = lt_fg(ImVec4(1.00f, 0.62f, 0.62f, 1.0f));
                    break;
                default:
                    break;
            }

            dl->AddRectFilled(s0, s1, s_bg, 4.5f);
            dl->AddRect(s0, s1, s_bd, 4.5f, 0, 1.0f);

            const float cx = s0.x + sw * 0.5f;
            float cy = s0.y + hs_pad_y;

            ImVec2 tsz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, title);
            dl->AddText(small_font, sm_sz, ImVec2(std::floor(cx - tsz.x * 0.5f), std::floor(cy)),
                        to_u32(ThemeColors::text_muted), title);
            cy += sm_sz + 4.0f;

            float pw = std::ceil(ImGui::CalcTextSize(st_lbl).x + 12.0f);
            draw_badge_pill(dl, ImVec2(std::floor(cx - pw * 0.5f), std::floor(cy)),
                            st_lbl, p_bg, p_bd, p_fg, 6.0f, hs_pill_h);
            cy += hs_pill_h + 4.0f;

            ImVec2 vsz = pct_font->CalcTextSizeA(pct_sz, FLT_MAX, 0.0f, pct_txt);
            dl->AddText(pct_font, pct_sz, ImVec2(std::floor(cx - vsz.x * 0.5f), std::floor(cy)),
                        to_u32(v_fg), pct_txt);
        };

        char health_pct_buf[16];
        if (tel.available && tel.has_health_percent) snprintf(health_pct_buf, sizeof(health_pct_buf), "%d%%", tel.health_percent);
        else snprintf(health_pct_buf, sizeof(health_pct_buf), "N/D");

        char spare_pct_buf[16];
        if (tel.available && tel.has_available_spare) snprintf(spare_pct_buf, sizeof(spare_pct_buf), "%d%%", tel.available_spare_percent);
        else snprintf(spare_pct_buf, sizeof(spare_pct_buf), "N/D");

        ImVec2 h0(ix, iy), h1(ix + hs_left_w, iy + hs_sub_h);
        ImVec2 sp0(ix + hs_left_w + hs_gap_x, iy), sp1(ix + inner_w, iy + hs_sub_h);
        draw_metric_subcard(h0,  hs_left_w,  "SAÚDE", health_lvl, health_pct_buf);
        draw_metric_subcard(sp0, hs_right_w, "SPARE", spare_lvl,  spare_pct_buf);

        // --- Row 2: Unified rounded pill [USO | LIGADO] + integrated footer [Uso estimado] ---
        const float uso_y     = iy + hs_sub_h + row_gap;
        const float div_x     = std::floor(ix + inner_w * 0.62f);
        const float left_w    = div_x - ix;
        const float right_w   = (ix + inner_w) - div_x;
        const float uso_mid_y = uso_y + uso_top_h;
        const ImU32 inner_div = lt_pick<ImU32>(chip_bd, IM_COL32(226, 232, 240, 255)); // #E2E8F0 in Light Mode

        ImVec2 uso0(ix, uso_y), uso1(ix + inner_w, uso_y + uso_sub_h);
        ImVec2 u0(ix, uso_y), u1(div_x, uso_mid_y);
        ImVec2 c0(div_x, uso_y), c1(ix + inner_w, uso_mid_y);
        ImVec2 est0(ix, uso_mid_y), est1(ix + inner_w, uso_y + uso_sub_h);

        dl->AddRectFilled(uso0, uso1, chip_bg, 4.5f);
        dl->AddLine(ImVec2(div_x, uso0.y + 6.0f), ImVec2(div_x, uso_mid_y - 6.0f), inner_div, 1.0f);
        if (show_usage_est) {
            dl->AddLine(ImVec2(uso0.x + 1.0f, uso_mid_y), ImVec2(uso1.x - 1.0f, uso_mid_y), inner_div, 1.0f);
        }
        dl->AddRect(uso0, uso1, chip_bd, 4.5f, 0, 1.0f);

        const double usage_days = tel.has_power_on_hours
            ? (static_cast<double>(tel.power_on_hours) / 24.0) : 0.0;
        const bool high_usage   = tel.has_power_on_hours && (usage_days >= 300.0);

        // Left section: USO
        {
            const float ucx = u0.x + left_w * 0.5f;
            const float uty = u0.y + sub_pad_y;

            const char* u_title = "USO";
            ImVec2 tsz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, u_title);
            dl->AddText(small_font, sm_sz, ImVec2(std::floor(ucx - tsz.x * 0.5f), std::floor(uty)),
                        to_u32(ThemeColors::text_muted), u_title);

            char u_str[36];
            ImVec4 u_col = ThemeColors::text_muted;
            if (tel.has_power_on_hours) {
                snprintf(u_str, sizeof(u_str), "%lluh (%.0fd)",
                         static_cast<unsigned long long>(tel.power_on_hours), usage_days);
                u_col = high_usage ? ThemeColors::accent_amber : ThemeColors::text_primary;
            } else {
                snprintf(u_str, sizeof(u_str), "N/D");
            }

            ImFont* u_font = bold_font;
            float u_fsz = bd_sz;
            ImVec2 usz = u_font->CalcTextSizeA(u_fsz, FLT_MAX, 0.0f, u_str);
            if (usz.x > left_w - 8.0f) {
                u_font = small_font;
                u_fsz = sm_sz;
                usz = u_font->CalcTextSizeA(u_fsz, FLT_MAX, 0.0f, u_str);
            }
            const float rem_top = uty + sm_sz + 2.0f;
            const float rem_bot = u1.y - sub_pad_y;
            const float val_y = rem_top + (rem_bot - rem_top - usz.y) * 0.5f;
            dl->AddText(u_font, u_fsz, ImVec2(std::floor(ucx - usz.x * 0.5f), std::floor(val_y)),
                        to_u32(u_col), u_str);
        }

        // Right section: LIGADO
        {
            const float ccx = c0.x + right_w * 0.5f;
            const float cty = c0.y + sub_pad_y;

            const char* c_title = "LIGADO";
            ImVec2 tsz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, c_title);
            dl->AddText(small_font, sm_sz, ImVec2(std::floor(ccx - tsz.x * 0.5f), std::floor(cty)),
                        to_u32(ThemeColors::text_muted), c_title);

            char c_str[24];
            ImVec4 c_col = ThemeColors::text_muted;
            if (tel.has_power_cycles) {
                snprintf(c_str, sizeof(c_str), "%llux", static_cast<unsigned long long>(tel.power_cycles));
                c_col = ThemeColors::text_primary;
            } else {
                snprintf(c_str, sizeof(c_str), "N/D");
            }

            ImFont* c_font = bold_font;
            float c_fsz = bd_sz;
            ImVec2 csz = c_font->CalcTextSizeA(c_fsz, FLT_MAX, 0.0f, c_str);
            if (csz.x > right_w - 8.0f) {
                c_font = small_font;
                c_fsz = sm_sz;
                csz = c_font->CalcTextSizeA(c_fsz, FLT_MAX, 0.0f, c_str);
            }
            const float rem_top = cty + sm_sz + 2.0f;
            const float rem_bot = c1.y - sub_pad_y;
            const float val_y = rem_top + (rem_bot - rem_top - csz.y) * 0.5f;
            dl->AddText(c_font, c_fsz, ImVec2(std::floor(ccx - csz.x * 0.5f), std::floor(val_y)),
                        to_u32(c_col), c_str);
        }

        // Integrated single-line footer: Uso estimado (hidden when Power-On Hours is unavailable)
        if (show_usage_est) {
            const float est_lx = std::floor(est0.x + sub_pad_x + 1.0f);
            const float est_ty = std::floor(est0.y + 1.0f + est_pad_y);
            const char* est_lbl = "Uso estimado";
            ImVec2 lsz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, est_lbl);
            dl->AddText(small_font, sm_sz, ImVec2(est_lx, est_ty),
                        to_u32(ThemeColors::text_muted), est_lbl);

            const char* est_val = usage_est.compact_label.c_str();
            ImVec2 vsz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, est_val);
            const float est_rx = std::max(est_lx + lsz.x + 4.0f,
                                          std::floor(est1.x - sub_pad_x - 1.0f - vsz.x));
            const ImVec4 est_col = high_usage ? ThemeColors::accent_amber : ThemeColors::text_primary;
            dl->AddText(small_font, sm_sz, ImVec2(est_rx, est_ty),
                        to_u32(est_col), est_val);
        }

        // --- Row 3: Unified rounded pill [GRAVADO | LIDO] separated by a vertical divider ---
        const float io_y = uso_y + uso_sub_h + row_gap;
        ImVec2 io0(ix, io_y), io1(ix + inner_w, io_y + io_sub_h);
        ImVec2 w0(ix, io_y), w1(div_x, io_y + io_sub_h);
        ImVec2 r0(div_x, io_y), r1(ix + inner_w, io_y + io_sub_h);

        // Compute TBW & wear percentage
        double tbw_limit_gb = typical_tbw_ref_gb(disk->total_bytes);
        bool tbw_is_derived = false;
        int wear_pct = tel.has_health_percent ? (100 - tel.health_percent) : 0;
        if (tel.has_total_written && tel.has_health_percent && wear_pct >= 2 && tel.total_written_gb >= 100.0) {
            tbw_limit_gb = tel.total_written_gb / (static_cast<double>(wear_pct) / 100.0);
            tbw_is_derived = true;
        }
        float tbw_frac = (tel.has_total_written && tbw_limit_gb > 0.0)
            ? static_cast<float>(tel.total_written_gb / tbw_limit_gb) : 0.0f;

        ImU32 io_bd = chip_bd;
        dl->AddRectFilled(io0, io1, chip_bg, 4.5f);
        if (tel.has_total_written) {
            if (tbw_frac >= 0.85f) {
                dl->AddRectFilled(w0, w1, lt_bg(IM_COL32(38, 16, 19, 235)), 4.5f, ImDrawFlags_RoundCornersLeft);
                io_bd = lt_bd(IM_COL32(215, 62, 66, 190));
            } else if (tbw_frac >= 0.60f) {
                dl->AddRectFilled(w0, w1, lt_bg(IM_COL32(34, 24, 13, 235)), 4.5f, ImDrawFlags_RoundCornersLeft);
                io_bd = lt_bd(IM_COL32(180, 118, 24, 175));
            }
        }
        dl->AddLine(ImVec2(div_x, io0.y + 6.0f), ImVec2(div_x, io1.y - 6.0f), chip_bd, 1.0f);
        dl->AddRect(io0, io1, io_bd, 4.5f, 0, 1.0f);

        // Left section: GRAVADO
        {
            const float wx = w0.x + sub_pad_x;
            const float ww = left_w - sub_pad_x * 2.0f;
            const float wcx = w0.x + left_w * 0.5f;
            float wy = w0.y + sub_pad_y;

            const char* w_title = "GRAVADO";
            ImVec2 tsz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, w_title);
            if (tel.has_total_written) {
                char pct_buf[16];
                double pct = std::min(999.0, static_cast<double>(tbw_frac) * 100.0);
                if (pct > 0.0 && pct < 1.0) snprintf(pct_buf, sizeof(pct_buf), "<1%%");
                else snprintf(pct_buf, sizeof(pct_buf), "%.0f%%", pct);

                ImVec4 pct_col = (tbw_frac >= 0.85f) ? ThemeColors::accent_red
                               : (tbw_frac >= 0.60f ? ThemeColors::accent_amber : ThemeColors::accent_cyan);
                ImVec2 psz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, pct_buf);
                const float gap = 5.0f;
                const float tot_w = tsz.x + gap + psz.x;
                const float start_x = std::floor(wcx - tot_w * 0.5f);
                dl->AddText(small_font, sm_sz, ImVec2(start_x, std::floor(wy)),
                            to_u32(ThemeColors::text_muted), w_title);
                dl->AddText(small_font, sm_sz, ImVec2(start_x + tsz.x + gap, std::floor(wy)),
                            to_u32(pct_col), pct_buf);
            } else {
                dl->AddText(small_font, sm_sz, ImVec2(std::floor(wcx - tsz.x * 0.5f), std::floor(wy)),
                            to_u32(ThemeColors::text_muted), w_title);
            }
            wy += sm_sz + 3.0f;

            ImVec4 wv_col = !tel.has_total_written ? ThemeColors::text_muted
                          : (tbw_frac >= 0.85f ? ThemeColors::accent_red
                            : (tbw_frac >= 0.60f ? ThemeColors::accent_amber : ThemeColors::text_primary));
            if (tel.has_total_written) {
                char cur_s[24], max_s[24], max_lbl[28];
                format_tb_or_gb_compact(tel.total_written_gb, cur_s, sizeof(cur_s));
                format_tb_or_gb_compact(tbw_limit_gb, max_s, sizeof(max_s));
                snprintf(max_lbl, sizeof(max_lbl), "~%s", max_s);

                ImVec2 csz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, cur_s);
                ImVec2 msz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, max_lbl);
                if (csz.x + msz.x + 4.0f <= ww) {
                    dl->AddText(small_font, sm_sz, ImVec2(std::floor(wx), std::floor(wy)),
                                to_u32(wv_col), cur_s);
                    dl->AddText(small_font, sm_sz, ImVec2(std::floor(wx + ww - msz.x), std::floor(wy)),
                                to_u32(ThemeColors::text_muted), max_lbl);
                } else {
                    char comb[40];
                    snprintf(comb, sizeof(comb), "%s/%s", cur_s, max_lbl);
                    ImVec2 xsz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, comb);
                    dl->AddText(small_font, sm_sz, ImVec2(std::floor(wcx - xsz.x * 0.5f), std::floor(wy)),
                                to_u32(wv_col), comb);
                }
            } else {
                ImVec2 nsz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, "N/D");
                dl->AddText(small_font, sm_sz, ImVec2(std::floor(wcx - nsz.x * 0.5f), std::floor(wy)),
                            to_u32(ThemeColors::text_muted), "N/D");
            }
            wy += sm_sz + 4.0f;

            ImU32 tbw_bar_col = (tbw_frac >= 0.85f) ? to_u32(ThemeColors::accent_red)
                              : (tbw_frac >= 0.60f) ? to_u32(ThemeColors::accent_amber)
                              : to_u32(ThemeColors::accent_cyan);
            draw_thin_bar(dl, ImVec2(wx, wy), ww, bar_h, tbw_frac, track_bg, tbw_bar_col);
        }

        // Right section: LIDO
        {
            const float rcx = r0.x + right_w * 0.5f;
            float ry = r0.y + sub_pad_y;

            const char* r_title = "LIDO";
            ImVec2 tsz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, r_title);
            dl->AddText(small_font, sm_sz, ImVec2(std::floor(rcx - tsz.x * 0.5f), std::floor(ry)),
                        to_u32(ThemeColors::text_muted), r_title);

            char r_str[24];
            if (tel.has_total_read) {
                format_tb_or_gb_compact(tel.total_read_gb, r_str, sizeof(r_str));
            } else {
                snprintf(r_str, sizeof(r_str), "N/D");
            }
            ImFont* r_font = bold_font;
            float r_fsz = bd_sz;
            ImVec2 rsz = r_font->CalcTextSizeA(r_fsz, FLT_MAX, 0.0f, r_str);
            if (rsz.x > right_w - 8.0f) {
                r_font = small_font;
                r_fsz = sm_sz;
                rsz = r_font->CalcTextSizeA(r_fsz, FLT_MAX, 0.0f, r_str);
            }
            const float rem_top = ry + sm_sz + 2.0f;
            const float rem_bot = r1.y - sub_pad_y;
            const float val_y = rem_top + (rem_bot - rem_top - rsz.y) * 0.5f;
            ImVec4 r_col = tel.has_total_read ? ThemeColors::text_primary : ThemeColors::text_muted;
            dl->AddText(r_font, r_fsz, ImVec2(std::floor(rcx - rsz.x * 0.5f), std::floor(val_y)),
                        to_u32(r_col), r_str);
        }

        ImGui::Dummy(ImVec2(full_w, card_h));
        if (ImGui::IsItemHovered()) {
            if (ImGui::IsMouseHoveringRect(sp0, sp1)) {
                if (tel.available && tel.has_available_spare) {
                    ImGui::SetTooltip(
                        "SPARE (Blocos Reserva da NAND): %d%%\n"
                        "Representa a reserva de blocos sobressalentes usada pelo firmware para substituir blocos defeituosos.\n"
                        "- 95%% a 100%%: Saudável (reserva íntegra)\n"
                        "- 80%% a 94%%: Alerta (consumo perceptível de blocos reserva)\n"
                        "- Abaixo de 80%%: Crítico (degradação severa da NAND — risco de falha iminente)",
                        tel.available_spare_percent);
                } else {
                    ImGui::SetTooltip("SPARE indisponível: este SSD não reporta percentual de blocos reserva no S.M.A.R.T.");
                }
            } else if (ImGui::IsMouseHoveringRect(h0, h1)) {
                if (tel.available && tel.has_health_percent) {
                    ImGui::SetTooltip(
                        "SAÚDE DA NAND: %d%% (desgaste: %d%%)\n"
                        "Baseado no contador interno de ciclos P/E do firmware (%s).\n"
                        "- Acima de 60%%: Saudável\n"
                        "- 21%% a 60%%: Alerta (desgaste moderado)\n"
                        "- Até 20%%: Crítico (desgaste severo / fim da vida útil nominal)\n"
                        "Erros críticos de mídia, setores ou firmware são sinalizados no card S.M.A.R.T. abaixo.",
                        tel.health_percent, 100 - tel.health_percent,
                        tel.is_nvme_native ? "NVMe Percentage Used" : "S.M.A.R.T. ATA");
                } else if (tel.available) {
                    ImGui::SetTooltip(
                        "SAÚDE indisponível: este SSD não reporta percentual de vida útil da NAND no S.M.A.R.T.\n"
                        "Consulte o card S.M.A.R.T. abaixo para verificar eventuais alertas de mídia ou setores.");
                } else {
                    ImGui::SetTooltip("Telemetria S.M.A.R.T. indisponível para este disco.");
                }
            } else if (show_usage_est && ImGui::IsMouseHoveringRect(est0, est1)) {
                ImGui::SetTooltip("%s", usage_est.tooltip.c_str());
            } else if (ImGui::IsMouseHoveringRect(u0, u1)) {
                if (tel.has_power_on_hours) {
                    ImGui::SetTooltip("Tempo ligado acumulado: %llu horas (%.1f dias).\nAcima de 300 dias fica destacado em âmbar para atenção.",
                                      static_cast<unsigned long long>(tel.power_on_hours), usage_days);
                } else {
                    ImGui::SetTooltip("Tempo ligado (Power-On Hours) indisponível no S.M.A.R.T. deste SSD.");
                }
            } else if (ImGui::IsMouseHoveringRect(c0, c1)) {
                if (tel.has_power_cycles) {
                    ImGui::SetTooltip("Quantidade de vezes que o SSD foi energizado: %llu ciclos.",
                                      static_cast<unsigned long long>(tel.power_cycles));
                } else {
                    ImGui::SetTooltip("Contagem de ciclos (Power Cycle Count) indisponível no S.M.A.R.T. deste SSD.");
                }
            } else if (ImGui::IsMouseHoveringRect(r0, r1)) {
                if (tel.has_total_read) {
                    double r_tb = tel.total_read_gb / 1024.0;
                    std::string rtip;
                    char b1[160];
                    snprintf(b1, sizeof(b1),
                             "Total lido: %.2f TB\nLeitura não desgasta as células NAND (não possui limite TBW).",
                             r_tb);
                    rtip = b1;
                    if (tel.has_total_written && tel.total_written_gb > 1.0) {
                        double ratio = tel.total_read_gb / tel.total_written_gb;
                        char b2[96];
                        snprintf(b2, sizeof(b2), "\nProporção Lido / Gravado: %.1fx", ratio);
                        rtip += b2;
                    }
                    if (tel.has_power_on_hours && tel.power_on_hours >= 24) {
                        double days = static_cast<double>(tel.power_on_hours) / 24.0;
                        char b3[96];
                        snprintf(b3, sizeof(b3), "\nMédia de leitura: %.1f GB/dia ligado", tel.total_read_gb / days);
                        rtip += b3;
                    }
                    ImGui::SetTooltip("%s", rtip.c_str());
                } else {
                    ImGui::SetTooltip("Total lido indisponível neste SSD.");
                }
            } else if (ImGui::IsMouseHoveringRect(w0, w1) && tel.has_total_written) {
                double w_tb = tel.total_written_gb / 1024.0;
                double l_tb = tbw_limit_gb / 1024.0;
                if (tbw_is_derived) {
                    ImGui::SetTooltip("Total gravado: %.2f TB\nLimite estimado (TBW): ~%.0f TB (calculado pelo desgaste real de %d%% na NAND)\nUso do limite estimado: %.1f%%",
                                      w_tb, l_tb, wear_pct, std::min(999.0, (tel.total_written_gb / tbw_limit_gb) * 100.0));
                } else {
                    ImGui::SetTooltip("Total gravado: %.2f TB\nLimite de referência (TBW): ~%.0f TB (referência típica TLC para esta capacidade;\ndesgaste real ainda < 2%% ou indisponível para projeção direta).",
                                      w_tb, l_tb);
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // Card 4: CONTROLES S.M.A.R.T. (Ver S.M.A.R.T. + Alert Pills + Pausar Pill)
    // -------------------------------------------------------------------------
    {
        struct SmartAlertPill {
            std::string label;
            std::string tooltip;
            bool critical = false;
        };

        std::vector<SmartAlertPill> alerts;
        if (tel.available) {
            auto find_raw = [&](uint8_t id) -> uint64_t {
                for (const auto& a : tel.attributes) {
                    if (a.id == id) return a.raw_value;
                }
                return 0;
            };

            // 1. CRITICAL alerts first (red)
            if (tel.is_nvme_native) {
                if (tel.nvme_critical_warning != 0) {
                    char tip[160];
                    snprintf(tip, sizeof(tip), "[NVMe] Aviso Crítico do Firmware (flags 0x%02X).", tel.nvme_critical_warning);
                    alerts.push_back({"Aviso NVMe", tip, true});
                }
                if (tel.media_errors > 0) {
                    char tip[160];
                    snprintf(tip, sizeof(tip), "[NVMe] Erros de Mídia e Integridade: %llu.",
                             static_cast<unsigned long long>(tel.media_errors));
                    alerts.push_back({"Erros mídia", tip, true});
                }
            } else {
                uint64_t realloc_cnt = find_raw(0x05);
                uint64_t pend_cnt    = find_raw(0xC5) + find_raw(0xC6) + find_raw(0xBB) + find_raw(0xA0);
                uint64_t nand_fail   = find_raw(0xAB) + find_raw(0xAC) + find_raw(0xB5) + find_raw(0xB6);
                if (realloc_cnt > 0 || pend_cnt > 0) {
                    char tip[160];
                    snprintf(tip, sizeof(tip), "[SATA] Setores realocados/incorrigíveis: %llu.",
                             static_cast<unsigned long long>(realloc_cnt + pend_cnt));
                    alerts.push_back({"Setores", tip, true});
                }
                if (nand_fail > 0) {
                    char tip[160];
                    snprintf(tip, sizeof(tip), "[SATA] Falhas de gravação/apagamento NAND: %llu.",
                             static_cast<unsigned long long>(nand_fail));
                    alerts.push_back({"NAND", tip, true});
                }
            }

            if (tel.has_health_percent && tel.health_percent <= 20) {
                char tip[160];
                snprintf(tip, sizeof(tip), "[Geral] Vida útil crítica da NAND (%d%%).", tel.health_percent);
                alerts.push_back({"Saúde baixa", tip, true});
            }
            if (tel.has_temperature && tel.temperature_c >= 70) {
                char tip[160];
                snprintf(tip, sizeof(tip), "[Geral] Temperatura elevada (%d °C).", tel.temperature_c);
                alerts.push_back({"Temp. alta", tip, true});
            }

            // 2. WARNING alerts next (amber)
            if (!tel.is_nvme_native) {
                uint64_t crc_cnt   = find_raw(0xC7);
                uint64_t downshift = find_raw(0xB7);
                uint64_t timeouts  = find_raw(0xBC);
                if (crc_cnt > 0) {
                    char tip[160];
                    snprintf(tip, sizeof(tip), "[SATA] Erros de cabo/CRC (0xC7): %llu.",
                             static_cast<unsigned long long>(crc_cnt));
                    alerts.push_back({"Cabo/CRC", tip, false});
                }
                if (downshift > 0) {
                    char tip[160];
                    snprintf(tip, sizeof(tip), "[SATA] Queda de velocidade do link SATA (0xB7): %llu.",
                             static_cast<unsigned long long>(downshift));
                    alerts.push_back({"Link SATA", tip, false});
                }
                if (timeouts > 0) {
                    char tip[160];
                    snprintf(tip, sizeof(tip), "[SATA] Timeouts de comando (0xBC): %llu.",
                             static_cast<unsigned long long>(timeouts));
                    alerts.push_back({"Timeout", tip, false});
                }
            }
            if (tel.unsafe_shutdowns >= 50) {
                char tip[160];
                snprintf(tip, sizeof(tip), "[%s] Desligamentos inesperados elevados: %llu.",
                         tel.is_nvme_native ? "NVMe" : "SATA",
                         static_cast<unsigned long long>(tel.unsafe_shutdowns));
                alerts.push_back({"Quedas", tip, false});
            }
            if (tel.has_health_percent && tel.health_percent > 20 && tel.health_percent <= 60) {
                char tip[160];
                snprintf(tip, sizeof(tip), "[Geral] Desgaste moderado da NAND (Saúde: %d%%).", tel.health_percent);
                alerts.push_back({"Desgaste", tip, false});
            }
            if (tel.temp_status == TempSensorStatus::PossiblyFixed) {
                alerts.push_back({"Sensor fixo?", "[Geral] Sensor térmico possivelmente fixo/simulado.", false});
            }
        }

        const bool has_alerts   = !alerts.empty();
        const bool any_critical = has_alerts && alerts.front().critical;

        const float btn_h        = ImGui::GetFrameHeight();
        const float alert_pill_h = 18.0f;
        const float pill_h       = 22.0f;
        const float gap_y        = 5.0f;
        const float card_h       = card_pad * 2.0f + btn_h
                                 + (has_alerts ? (gap_y + alert_pill_h) : 0.0f)
                                 + gap_y + pill_h;
        const float inner_w = full_w - card_pad * 2.0f;

        ImU32 smart_card_bg = card_bg;
        ImU32 smart_card_bd = card_bd;
        float smart_bd_th   = 1.0f;
        if (any_critical) {
            smart_card_bg = lt_pick<ImU32>(IM_COL32(34, 17, 21, 235), card_bg);
            smart_card_bd = lt_bd(IM_COL32(239, 68, 68, 220));
            smart_bd_th   = 1.25f;
        } else if (has_alerts) {
            smart_card_bg = lt_pick<ImU32>(IM_COL32(34, 24, 14, 235), card_bg);
            smart_card_bd = lt_bd(IM_COL32(242, 158, 31, 215));
            smart_bd_th   = 1.20f;
        }

        ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImVec2 p1(p0.x + full_w, p0.y + card_h);
        dl->AddRectFilled(p0, p1, smart_card_bg, 5.0f);
        dl->AddRect(p0, p1, smart_card_bd, 5.0f, 0, smart_bd_th);

        // Top button: Ver S.M.A.R.T. Completo... (highlighted subtly in red/amber when alerts exist)
        float cur_y = p0.y + card_pad;
        ImGui::SetCursorScreenPos(ImVec2(p0.x + card_pad, cur_y));
        ImGui::BeginDisabled(!tel.available);
        int pushed_cols = 0;
        if (any_critical) {
            ImGui::PushStyleColor(ImGuiCol_Button,        lt_bg(ImVec4(0.46f, 0.12f, 0.14f, 1.0f)));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, lt_bg(ImVec4(0.60f, 0.17f, 0.19f, 1.0f)));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive,  lt_bg(ImVec4(0.38f, 0.09f, 0.11f, 1.0f)));
            ImGui::PushStyleColor(ImGuiCol_Text,          lt_fg(ImVec4(1.00f, 0.86f, 0.86f, 1.0f)));
            pushed_cols = 4;
        } else if (has_alerts) {
            ImGui::PushStyleColor(ImGuiCol_Button,        lt_bg(ImVec4(0.42f, 0.25f, 0.06f, 1.0f)));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, lt_bg(ImVec4(0.55f, 0.34f, 0.09f, 1.0f)));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive,  lt_bg(ImVec4(0.34f, 0.20f, 0.05f, 1.0f)));
            ImGui::PushStyleColor(ImGuiCol_Text,          lt_fg(ImVec4(1.00f, 0.90f, 0.62f, 1.0f)));
            pushed_cols = 4;
        }
        if (ImGui::Button("Ver S.M.A.R.T. Completo...", ImVec2(inner_w, btn_h))) {
            act.open_smart_modal = true;
        }
        if (pushed_cols > 0) ImGui::PopStyleColor(pushed_cols);
        ImGui::EndDisabled();
        cur_y += btn_h + gap_y;

        // Alert pills row right below "Ver S.M.A.R.T. Completo..." (max 3 pills + optional +N badge)
        if (has_alerts) {
            const float right_limit = p0.x + card_pad + inner_w;
            float ax = p0.x + card_pad;
            const float pill_gap = 4.0f;
            const size_t total = alerts.size();
            const size_t max_show = std::min<size_t>(total, 3);

            size_t shown = 0;
            for (size_t i = 0; i < max_show; ++i) {
                const auto& al = alerts[i];
                float pw = std::ceil(ImGui::CalcTextSize(al.label.c_str()).x + 10.0f);

                // Reserve space for "+N" if there are more alerts after this one
                size_t rem_after = total - (i + 1);
                float more_reserve = 0.0f;
                if (rem_after > 0) {
                    char mb[12];
                    snprintf(mb, sizeof(mb), "+%zu", rem_after);
                    more_reserve = std::ceil(ImGui::CalcTextSize(mb).x + 10.0f) + pill_gap;
                }

                // Always allow at least 1 pill; stop early if next pill + "+N" wouldn't fit
                if (i > 0 && (ax + pw + more_reserve > right_limit + 1.0f)) {
                    break;
                }

                char bid[24];
                snprintf(bid, sizeof(bid), "##smart_al_%zu", i);
                ImGui::SetCursorScreenPos(ImVec2(ax, cur_y));
                if (ImGui::InvisibleButton(bid, ImVec2(pw, alert_pill_h))) {
                    act.open_smart_modal = true;
                }
                bool hov = ImGui::IsItemHovered();
                if (hov) {
                    ImGui::SetTooltip("%s\nClique para abrir o Resumo S.M.A.R.T.", al.tooltip.c_str());
                }

                ImVec4 abg = al.critical
                    ? (hov ? lt_bg(ImVec4(0.56f, 0.15f, 0.17f, 1.0f)) : lt_bg(ImVec4(0.42f, 0.10f, 0.12f, 1.0f)))
                    : (hov ? lt_bg(ImVec4(0.52f, 0.31f, 0.08f, 1.0f)) : lt_bg(ImVec4(0.38f, 0.22f, 0.06f, 1.0f)));
                ImVec4 abd = al.critical
                    ? lt_bd(ImVec4(0.95f, 0.30f, 0.32f, 0.95f))
                    : lt_bd(ImVec4(0.95f, 0.65f, 0.15f, 0.95f));
                ImVec4 afg = al.critical
                    ? lt_fg(ImVec4(1.00f, 0.80f, 0.80f, 1.0f))
                    : lt_fg(ImVec4(1.00f, 0.88f, 0.56f, 1.0f));
                draw_badge_pill(dl, ImVec2(ax, cur_y), al.label.c_str(), abg, abd, afg, 5.0f, alert_pill_h);
                ax += pw + pill_gap;
                shown = i + 1;
            }

            if (shown < total) {
                size_t rem = total - shown;
                bool rem_crit = false;
                std::string rem_tip = "Outros alertas S.M.A.R.T.:";
                for (size_t i = shown; i < total; ++i) {
                    if (alerts[i].critical) rem_crit = true;
                    rem_tip += "\n- " + alerts[i].tooltip;
                }
                rem_tip += "\nClique para abrir o Resumo S.M.A.R.T.";

                char mb[12];
                snprintf(mb, sizeof(mb), "+%zu", rem);
                float mw = std::ceil(ImGui::CalcTextSize(mb).x + 10.0f);
                if (ax + mw <= right_limit + 2.0f) {
                    ImGui::SetCursorScreenPos(ImVec2(ax, cur_y));
                    if (ImGui::InvisibleButton("##smart_al_more", ImVec2(mw, alert_pill_h))) {
                        act.open_smart_modal = true;
                    }
                    bool hov = ImGui::IsItemHovered();
                    if (hov) {
                        ImGui::SetTooltip("%s", rem_tip.c_str());
                    }
                    ImVec4 mbg = rem_crit
                        ? (hov ? lt_bg(ImVec4(0.56f, 0.15f, 0.17f, 1.0f)) : lt_bg(ImVec4(0.42f, 0.10f, 0.12f, 1.0f)))
                        : (hov ? lt_bg(ImVec4(0.52f, 0.31f, 0.08f, 1.0f)) : lt_bg(ImVec4(0.38f, 0.22f, 0.06f, 1.0f)));
                    ImVec4 mbd = rem_crit
                        ? lt_bd(ImVec4(0.95f, 0.30f, 0.32f, 0.95f))
                        : lt_bd(ImVec4(0.95f, 0.65f, 0.15f, 0.95f));
                    ImVec4 mfg = rem_crit
                        ? lt_fg(ImVec4(1.00f, 0.80f, 0.80f, 1.0f))
                        : lt_fg(ImVec4(1.00f, 0.88f, 0.56f, 1.0f));
                    draw_badge_pill(dl, ImVec2(ax, cur_y), mb, mbg, mbd, mfg, 5.0f, alert_pill_h);
                }
            }
            cur_y += alert_pill_h + gap_y;
        }

        // Bottom toggle pill: Pausar SMART no teste (lit amber when ON, muted when OFF)
        ImVec2 tp0(p0.x + card_pad, cur_y);
        ImVec2 tp1(tp0.x + inner_w, tp0.y + pill_h);
        ImGui::SetCursorScreenPos(tp0);
        if (ImGui::InvisibleButton("##PauseSmartPill", ImVec2(inner_w, pill_h))) {
            pause_telemetry_during_scan = !pause_telemetry_during_scan;
        }
        bool thov = ImGui::IsItemHovered();
        const bool p_on = pause_telemetry_during_scan;

        ImVec4 p_bg, p_bd, p_fg;
        if (p_on) {
            p_bg = thov ? lt_bg(ImVec4(0.46f, 0.28f, 0.07f, 1.0f)) : lt_bg(ImVec4(0.36f, 0.21f, 0.05f, 1.0f));
            p_bd = lt_bd(ImVec4(0.95f, 0.62f, 0.12f, 0.95f));
            p_fg = lt_fg(ImVec4(1.00f, 0.87f, 0.48f, 1.0f));
        } else {
            p_bg = thov ? lt_bg(ImVec4(0.16f, 0.20f, 0.27f, 1.0f)) : lt_bg(ImVec4(0.11f, 0.14f, 0.19f, 1.0f));
            p_bd = thov ? lt_bd(ImVec4(0.85f, 0.56f, 0.14f, 0.55f)) : lt_bd(ImVec4(0.24f, 0.30f, 0.39f, 0.82f));
            p_fg = thov ? lt_fg(ImVec4(0.78f, 0.83f, 0.90f, 1.0f)) : lt_fg(ImVec4(0.54f, 0.61f, 0.70f, 1.0f));
        }
        dl->AddRectFilled(tp0, tp1, to_u32(p_bg), 4.5f);
        dl->AddRect(tp0, tp1, to_u32(p_bd), 4.5f, 0, p_on ? 1.15f : 1.0f);
        const char* p_lbl = "Pausar SMART no teste";
        ImVec2 lsz = ImGui::CalcTextSize(p_lbl);
        dl->AddText(ImVec2(std::floor(tp0.x + (inner_w - lsz.x) * 0.5f),
                           std::floor(tp0.y + (pill_h - lsz.y) * 0.5f)),
                    to_u32(p_fg), p_lbl);
        if (thov) {
            ImGui::SetTooltip("%s", p_on
                ? "ATIVADO: pausa consultas S.M.A.R.T. enquanto o teste está rodando (evita qualquer interferência em SSDs antigos).\nClique para desativar e acompanhar a temperatura ao vivo durante o teste."
                : "DESATIVADO: a temperatura e o S.M.A.R.T. continuam atualizando ao vivo (a cada 2s) durante o teste.\nClique para ativar a pausa automática durante varreduras.");
        }

        // Advance layout cursor cleanly below card
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
        ImGui::Dummy(ImVec2(full_w, 0.0f));
    }

    // =========================================================================
    // Card 5: INFORMAÇÕES DO DISCO (Unificado & Retrátil — Resumo + Detalhes)
    // =========================================================================
    {
        static bool disk_info_expanded = false;

        const float inner_w = full_w - card_pad * 2.0f;
        const float hdr_h   = 22.0f;

        ImVec2 card_p0 = ImGui::GetCursorScreenPos();

        // Use DrawList channels so background + border wrap the exact dynamic height cleanly
        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(1);

        // Clickable header row
        ImVec2 hdr_p0(card_p0.x + card_pad, card_p0.y + card_pad);
        ImVec2 hdr_p1(hdr_p0.x + inner_w, hdr_p0.y + hdr_h);
        ImGui::SetCursorScreenPos(hdr_p0);
        if (ImGui::InvisibleButton("##DiskInfoHeaderBtn", ImVec2(inner_w, hdr_h))) {
            disk_info_expanded = !disk_info_expanded;
        }
        bool hdr_hov = ImGui::IsItemHovered();
        if (hdr_hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            dl->AddRectFilled(ImVec2(hdr_p0.x - 3.0f, hdr_p0.y - 1.0f),
                              ImVec2(hdr_p1.x + 3.0f, hdr_p1.y + 1.0f),
                              lt_ov(IM_COL32(255, 255, 255, 14)), 4.0f);
            ImGui::SetTooltip("%s", disk_info_expanded
                ? "Clique para recolher Informações do disco"
                : "Clique para expandir Informações do disco");
        }

        // Crisp geometric triangle: ▸ (right) when collapsed, ▾ (down) when expanded
        const float tri_cx = hdr_p0.x + 6.0f;
        const float tri_cy = hdr_p0.y + hdr_h * 0.5f;
        const ImU32 tri_col = hdr_hov ? to_u32(ThemeColors::text_primary) : to_u32(ThemeColors::accent_cyan);
        if (disk_info_expanded) {
            dl->AddTriangleFilled(
                ImVec2(tri_cx - 4.0f, tri_cy - 2.5f),
                ImVec2(tri_cx + 4.0f, tri_cy - 2.5f),
                ImVec2(tri_cx,        tri_cy + 3.5f),
                tri_col
            );
        } else {
            dl->AddTriangleFilled(
                ImVec2(tri_cx - 2.5f, tri_cy - 4.0f),
                ImVec2(tri_cx + 3.5f, tri_cy),
                ImVec2(tri_cx - 2.5f, tri_cy + 4.0f),
                tri_col
            );
        }

        // Bold header title
        const char* di_title = "Informações do disco";
        ImVec2 di_sz = bold_font->CalcTextSizeA(bd_sz, FLT_MAX, 0.0f, di_title);
        dl->AddText(bold_font, bd_sz,
                    ImVec2(std::floor(hdr_p0.x + 16.0f), std::floor(hdr_p0.y + (hdr_h - di_sz.y) * 0.5f)),
                    hdr_hov ? to_u32(ThemeColors::text_primary) : to_u32(ThemeColors::accent_cyan),
                    di_title);

        float cur_y = hdr_p1.y + 5.0f;

        // --- Always-visible summary pills row: [SSD/HD] [GPT/MBR] [NVMe/SATA] [Capacidade] [% uso] ---
        {
            const float sum_pill_h = 17.0f;
            const float sum_gap_x  = 3.5f;
            const float sum_gap_y  = 4.0f;
            const float right_lim  = hdr_p1.x;
            float px = hdr_p0.x;
            float py = cur_y;

            ImGui::PushFont(small_font);
            auto emit_sum_pill = [&](const char* id, const char* txt,
                                     const ImVec4& bg, const ImVec4& bd, const ImVec4& fg,
                                     const char* tip) {
                float pw = std::ceil(ImGui::CalcTextSize(txt).x + 8.0f);
                if (px > hdr_p0.x && px + pw > right_lim + 1.0f) {
                    px = hdr_p0.x;
                    py += sum_pill_h + sum_gap_y;
                }
                ImGui::SetCursorScreenPos(ImVec2(px, py));
                ImGui::InvisibleButton(id, ImVec2(pw, sum_pill_h));
                if (ImGui::IsItemHovered() && tip && tip[0]) {
                    ImGui::SetTooltip("%s", tip);
                }
                draw_badge_pill(dl, ImVec2(px, py), txt, bg, bd, fg, 4.0f, sum_pill_h);
                px += pw + sum_gap_x;
            };

            // 0. Media type pill: SSD (blue) or HD (amber) — matching top disk selector
            if (disk->is_ssd_likely) {
                emit_sum_pill("##di_media", "SSD",
                              lt_bg(ImVec4(0.08f, 0.24f, 0.42f, 1.0f)),
                              lt_bd(ImVec4(0.24f, 0.64f, 0.98f, 0.95f)),
                              lt_fg(ImVec4(0.72f, 0.92f, 1.00f, 1.0f)),
                              "Tipo de mídia: SSD (estado sólido — otimizado para análise no MonkeyDisk).");
            } else {
                emit_sum_pill("##di_media", "HD",
                              lt_bg(ImVec4(0.44f, 0.25f, 0.06f, 1.0f)),
                              lt_bd(ImVec4(0.95f, 0.64f, 0.14f, 0.95f)),
                              lt_fg(ImVec4(1.00f, 0.88f, 0.54f, 1.0f)),
                              "Tipo de mídia: HD mecânico (disco rígido magnético).\nAtenção: o MonkeyDisk é otimizado para SSDs SATA/NVMe; para HDs mecânicos recomenda-se ferramentas dedicadas a discos mecânicos.");
            }

            // 1. Partition style pill (GPT / MBR / RAW)
            const std::string pstyle = disk->partition_style.empty() ? "RAW" : disk->partition_style;
            char tip_ps[96];
            snprintf(tip_ps, sizeof(tip_ps), "Tabela de partições: %s (%zu partições detectadas).",
                     pstyle.c_str(), disk->partitions.size());
            emit_sum_pill("##di_ps", pstyle.c_str(),
                          lt_bg(ImVec4(0.12f, 0.16f, 0.23f, 1.0f)),
                          lt_bd(ImVec4(0.28f, 0.36f, 0.48f, 0.92f)),
                          ThemeColors::text_primary, tip_ps);

            // 2. Protocol pill (NVMe / SATA / SAS / USB)
            const char* proto_lbl = "N/D";
            ImVec4 pr_bg = lt_bg(ImVec4(0.12f, 0.16f, 0.23f, 1.0f));
            ImVec4 pr_bd = lt_bd(ImVec4(0.28f, 0.36f, 0.48f, 0.92f));
            ImVec4 pr_fg = ThemeColors::text_muted;
            if (is_nvme_like(disk->interface_kind)) {
                proto_lbl = "NVMe";
                pr_bg = lt_bg(ImVec4(0.08f, 0.24f, 0.35f, 1.0f));
                pr_bd = lt_bd(ImVec4(0.22f, 0.74f, 0.97f, 0.95f));
                pr_fg = lt_fg(ImVec4(0.66f, 0.92f, 1.00f, 1.0f));
            } else if (disk->interface_kind == InterfaceKind::SATA || disk->interface_kind == InterfaceKind::USB_SATA) {
                proto_lbl = "SATA";
                pr_bg = lt_bg(ImVec4(0.08f, 0.28f, 0.18f, 1.0f));
                pr_bd = lt_bd(ImVec4(0.18f, 0.74f, 0.40f, 0.92f));
                pr_fg = lt_fg(ImVec4(0.56f, 0.96f, 0.72f, 1.0f));
            } else if (disk->interface_kind == InterfaceKind::SAS_SCSI) {
                proto_lbl = "SAS";
                pr_fg = ThemeColors::text_primary;
            } else if (disk->interface_kind == InterfaceKind::USB_Generic) {
                proto_lbl = "USB";
                pr_bg = lt_bg(ImVec4(0.36f, 0.22f, 0.06f, 1.0f));
                pr_bd = lt_bd(ImVec4(0.92f, 0.60f, 0.14f, 0.95f));
                pr_fg = lt_fg(ImVec4(1.00f, 0.86f, 0.50f, 1.0f));
            }
            std::string tip_pr = "Interface: " + disk->active_interface_summary();
            std::string spec_pr = disk->native_spec_summary();
            if (!spec_pr.empty() && spec_pr != "N/D") {
                tip_pr += "\nEspecificação: " + spec_pr;
            }
            emit_sum_pill("##di_proto", proto_lbl, pr_bg, pr_bd, pr_fg, tip_pr.c_str());

            // 2b. Native PCIe generation pill (strictly NVMe when max generation was read from PCIe endpoint)
            if (disk->has_nvme_gen_pill()) {
                std::string gen_lbl = disk->nvme_gen_pill_label();
                std::string gen_tip = disk->nvme_gen_pill_tooltip();
                emit_sum_pill("##di_pcie_gen", gen_lbl.c_str(),
                              lt_bg(ImVec4(0.15f, 0.16f, 0.34f, 1.0f)),
                              lt_bd(ImVec4(0.48f, 0.56f, 0.96f, 0.95f)),
                              lt_fg(ImVec4(0.78f, 0.86f, 1.00f, 1.0f)),
                              gen_tip.c_str());
            }

            // 3. Compact Capacity pill (e.g. 238 GB / 1.0 TB)
            char cap_lbl[24];
            double cap_gb = static_cast<double>(disk->total_bytes) / (1024.0 * 1024.0 * 1024.0);
            if (cap_gb >= 1000.0) snprintf(cap_lbl, sizeof(cap_lbl), "%.1f TB", cap_gb / 1024.0);
            else if (cap_gb >= 1.0) snprintf(cap_lbl, sizeof(cap_lbl), "%.0f GB", cap_gb);
            else snprintf(cap_lbl, sizeof(cap_lbl), "%s", format_bytes(disk->total_bytes).c_str());
            char tip_cap[128];
            snprintf(tip_cap, sizeof(tip_cap), "Capacidade total: %s\nLBAs: %llu (%u B/setor)",
                     format_bytes(disk->total_bytes).c_str(),
                     static_cast<unsigned long long>(disk->total_lbas), disk->sector_size);
            emit_sum_pill("##di_cap", cap_lbl,
                          lt_bg(ImVec4(0.12f, 0.16f, 0.23f, 1.0f)),
                          lt_bd(ImVec4(0.28f, 0.36f, 0.48f, 0.92f)),
                          ThemeColors::text_primary, tip_cap);

            // 4. Space used % pill (when mounted volumes exist)
            if (!disk->volumes.empty() && disk->vol_total_bytes > 0) {
                float ufrac = static_cast<float>(disk->vol_used_bytes) / static_cast<float>(disk->vol_total_bytes);
                char upct_lbl[16];
                snprintf(upct_lbl, sizeof(upct_lbl), "%.0f%%", ufrac * 100.0f);
                ImVec4 u_bg, u_bd, u_fg;
                if (ufrac >= 0.90f) {
                    u_bg = lt_bg(ImVec4(0.42f, 0.10f, 0.12f, 1.0f));
                    u_bd = lt_bd(ImVec4(0.94f, 0.28f, 0.30f, 0.95f));
                    u_fg = lt_fg(ImVec4(1.00f, 0.80f, 0.80f, 1.0f));
                } else if (ufrac >= 0.75f) {
                    u_bg = lt_bg(ImVec4(0.38f, 0.22f, 0.06f, 1.0f));
                    u_bd = lt_bd(ImVec4(0.95f, 0.62f, 0.12f, 0.95f));
                    u_fg = lt_fg(ImVec4(1.00f, 0.86f, 0.52f, 1.0f));
                } else {
                    u_bg = lt_bg(ImVec4(0.08f, 0.24f, 0.35f, 1.0f));
                    u_bd = lt_bd(ImVec4(0.22f, 0.74f, 0.97f, 0.92f));
                    u_fg = lt_fg(ImVec4(0.68f, 0.92f, 1.00f, 1.0f));
                }
                char tip_u[160];
                snprintf(tip_u, sizeof(tip_u), "Espaço em uso: %.0f%% (%s)\nUsado: %s  |  Livre: %s",
                         ufrac * 100.0f,
                         disk->volumes_summary().c_str(),
                         format_bytes(disk->vol_used_bytes).c_str(),
                         format_bytes(disk->vol_free_bytes).c_str());
                emit_sum_pill("##di_use", upct_lbl, u_bg, u_bd, u_fg, tip_u);
            }
            ImGui::PopFont();

            cur_y = py + sum_pill_h;

            // 5. USB Adapter detection mini-card (shown whenever SSD is connected via USB bridge/dock)
            if (is_usb_interface(disk->interface_kind)) {
                cur_y += 5.0f;
                const float usb_h = 20.0f;
                ImVec2 ub0(hdr_p0.x, cur_y);
                ImVec2 ub1(hdr_p1.x, cur_y + usb_h);
                ImGui::SetCursorScreenPos(ub0);
                ImGui::InvisibleButton("##di_usb_card", ImVec2(inner_w, usb_h));
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Adaptador USB detectado (%s).\nA velocidade máxima e alguns comandos S.M.A.R.T. podem ser limitados pela ponte USB.",
                                      disk->active_interface_summary().c_str());
                }
                dl->AddRectFilled(ub0, ub1, lt_bg(IM_COL32(58, 36, 12, 245)), 4.0f);
                dl->AddRect(ub0, ub1, lt_bd(IM_COL32(242, 158, 31, 215)), 4.0f, 0, 1.1f);
                const char* usb_lbl = "Via Adaptador USB";
                ImVec2 usz = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, usb_lbl);
                dl->AddText(small_font, sm_sz,
                            ImVec2(std::floor(ub0.x + (inner_w - usz.x) * 0.5f),
                                   std::floor(ub0.y + (usb_h - sm_sz) * 0.5f)),
                            to_u32(lt_fg(ImVec4(1.00f, 0.86f, 0.50f, 1.0f))), usb_lbl);
                cur_y += usb_h;
            }
        }

        if (disk_info_expanded) {
            cur_y += 5.0f;
            dl->AddLine(ImVec2(hdr_p0.x, cur_y), ImVec2(hdr_p1.x, cur_y), chip_bd, 1.0f);
            cur_y += 6.0f;

            // Window-local right edge inside card so wrapped text never clips at the right border
            const float wrap_local_x = hdr_p1.x - ImGui::GetWindowPos().x;

            // --- Hardware block ---
            ImGui::SetCursorScreenPos(ImVec2(hdr_p0.x, cur_y));
            ImGui::PushTextWrapPos(wrap_local_x);
            ImGui::TextUnformatted(disk->model.c_str());
            ImGui::PopTextWrapPos();

            ImGui::SetCursorScreenPos(ImVec2(hdr_p0.x, ImGui::GetCursorScreenPos().y));
            ImGui::PushFont(small_font);
            ImGui::PushTextWrapPos(wrap_local_x);
            ImGui::TextDisabled("Serial: %s", disk->serial.empty() ? "N/D" : disk->serial.c_str());
            ImGui::SetCursorScreenPos(ImVec2(hdr_p0.x, ImGui::GetCursorScreenPos().y));
            ImGui::TextDisabled("Firmware: %s", disk->firmware.empty() ? "N/D" : disk->firmware.c_str());
            ImGui::PopTextWrapPos();

            auto emit_labeled_field = [&](const char* label,
                                          const std::string& value,
                                          const ImVec4& value_col,
                                          const std::string& tooltip) {
                ImVec2 f_start(hdr_p0.x, ImGui::GetCursorScreenPos().y + 2.0f);
                ImGui::SetCursorScreenPos(f_start);

                float lbl_w = ImGui::CalcTextSize(label).x;
                float val_w = ImGui::CalcTextSize(value.c_str()).x;
                if (lbl_w + 4.0f + val_w <= inner_w) {
                    ImGui::TextColored(ThemeColors::text_muted, "%s", label);
                    ImGui::SameLine(0.0f, 4.0f);
                    ImGui::TextColored(value_col, "%s", value.c_str());
                } else {
                    ImGui::TextColored(ThemeColors::text_muted, "%s", label);
                    ImGui::SetCursorScreenPos(ImVec2(hdr_p0.x, ImGui::GetCursorScreenPos().y - 3.0f));
                    ImGui::PushStyleColor(ImGuiCol_Text, value_col);
                    ImGui::PushTextWrapPos(wrap_local_x);
                    ImGui::TextUnformatted(value.c_str());
                    ImGui::PopTextWrapPos();
                    ImGui::PopStyleColor();
                }

                ImVec2 f_end(hdr_p1.x, ImGui::GetItemRectMax().y);
                if (!tooltip.empty() &&
                    ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                    ImGui::IsMouseHoveringRect(f_start, f_end)) {
                    ImGui::SetTooltip("%s", tooltip.c_str());
                }
            };

            // Especificação: native hardware capability (independent of active interface)
            emit_labeled_field("Especificação:",
                               disk->native_spec_summary(),
                               ThemeColors::text_primary,
                               disk->native_spec_tooltip());

            // Interface: active operating technology and bandwidth (strictly current link)
            ImVec4 iface_col = (is_usb_interface(disk->interface_kind) || disk->is_link_downgraded())
                ? ThemeColors::accent_amber
                : (is_nvme_like(disk->interface_kind) ? ThemeColors::accent_cyan : ThemeColors::accent_green);
            emit_labeled_field("Interface:",
                               disk->active_interface_summary(),
                               iface_col,
                               disk->active_interface_tooltip());

            if (is_usb_interface(disk->interface_kind)) {
                ImGui::SetCursorScreenPos(ImVec2(hdr_p0.x, ImGui::GetCursorScreenPos().y));
                ImGui::PushStyleColor(ImGuiCol_Text, ThemeColors::accent_amber);
                ImGui::PushTextWrapPos(wrap_local_x);
                ImGui::TextUnformatted("Aviso: via ponte USB — velocidade pode ser limitada pelo adaptador.");
                ImGui::PopTextWrapPos();
                ImGui::PopStyleColor();
            }

            ImGui::SetCursorScreenPos(ImVec2(hdr_p0.x, ImGui::GetCursorScreenPos().y + 2.0f));
            ImGui::Text("Capacidade: %s", format_bytes(disk->total_bytes).c_str());
            ImGui::SetCursorScreenPos(ImVec2(hdr_p0.x, ImGui::GetCursorScreenPos().y));
            ImGui::TextDisabled("LBAs: %llu (%u B/setor)",
                                static_cast<unsigned long long>(disk->total_lbas), disk->sector_size);
            ImGui::PopFont();

            // Divider before Espaço & Partições
            cur_y = ImGui::GetCursorScreenPos().y + 3.0f;
            dl->AddLine(ImVec2(hdr_p0.x, cur_y), ImVec2(hdr_p1.x, cur_y), chip_bd, 1.0f);
            cur_y += 6.0f;

            // --- Espaço ocupado (mounted volumes summary bar) ---
            if (!disk->volumes.empty() && disk->vol_total_bytes > 0) {
                float used_frac = static_cast<float>(disk->vol_used_bytes) / static_cast<float>(disk->vol_total_bytes);
                ImU32 ubar_col = (used_frac >= 0.90f) ? to_u32(ThemeColors::accent_red)
                               : (used_frac >= 0.75f) ? to_u32(ThemeColors::accent_amber)
                               : to_u32(ThemeColors::accent_cyan);

                char sp_hdr[48];
                snprintf(sp_hdr, sizeof(sp_hdr), "Espaço usado (%.0f%%)", used_frac * 100.0f);
                dl->AddText(small_font, sm_sz, ImVec2(hdr_p0.x, std::floor(cur_y)),
                            to_u32(ThemeColors::text_muted), sp_hdr);
                cur_y += sm_sz + 3.0f;

                draw_thin_bar(dl, ImVec2(hdr_p0.x, cur_y), inner_w, 5.5f, used_frac, track_bg, ubar_col);
                cur_y += 5.5f + 4.0f;

                char uf_buf[64];
                snprintf(uf_buf, sizeof(uf_buf), "Usado: %s  |  Livre: %s",
                         format_bytes(disk->vol_used_bytes).c_str(),
                         format_bytes(disk->vol_free_bytes).c_str());
                dl->AddText(small_font, sm_sz, ImVec2(hdr_p0.x, std::floor(cur_y)),
                            to_u32(ThemeColors::text_primary), uf_buf);
                cur_y += sm_sz + 6.0f;
            }

            // --- Lista completa de partições físicas (GPT / MBR + letras montadas) ---
            char part_hdr[48];
            if (!disk->partitions.empty()) {
                snprintf(part_hdr, sizeof(part_hdr), "Partições (%zu)", disk->partitions.size());
            } else {
                snprintf(part_hdr, sizeof(part_hdr), "Partições");
            }
            dl->AddText(small_font, sm_sz, ImVec2(hdr_p0.x, std::floor(cur_y)),
                        to_u32(ThemeColors::text_muted), part_hdr);
            cur_y += sm_sz + 4.0f;

            if (disk->partitions.empty()) {
                dl->AddText(small_font, sm_sz, ImVec2(hdr_p0.x, std::floor(cur_y)),
                            to_u32(ThemeColors::text_muted), "Sem partições (RAW / Limpo)");
                cur_y += sm_sz + 2.0f;
            } else {
                const float row_h = 21.0f;
                const float row_gap_p = 3.5f;
                for (size_t pi_idx = 0; pi_idx < disk->partitions.size(); ++pi_idx) {
                    const auto& pt = disk->partitions[pi_idx];
                    ImVec2 rp0(hdr_p0.x, cur_y);
                    ImVec2 rp1(hdr_p1.x, cur_y + row_h);

                    char pid[24];
                    snprintf(pid, sizeof(pid), "##part_row_%zu", pi_idx);
                    ImGui::SetCursorScreenPos(rp0);
                    ImGui::InvisibleButton(pid, ImVec2(inner_w, row_h));
                    bool rhov = ImGui::IsItemHovered();

                    dl->AddRectFilled(rp0, rp1, rhov ? lt_bg(IM_COL32(28, 36, 52, 255)) : chip_bg, 3.5f);
                    dl->AddRect(rp0, rp1, rhov ? lt_bd(IM_COL32(72, 92, 124, 235)) : chip_bd, 3.5f, 0, 1.0f);

                    // Left badge: Drive letter (e.g. "C:") if mounted, otherwise type ("EFI", "MSR", "Recup.", etc.)
                    const bool mounted = !pt.letter.empty();
                    const std::string badge_txt = mounted ? pt.letter : pt.type_label;
                    ImVec4 b_bg = mounted ? lt_bg(ImVec4(0.08f, 0.25f, 0.36f, 1.0f)) : lt_bg(ImVec4(0.15f, 0.18f, 0.25f, 1.0f));
                    ImVec4 b_bd = mounted ? lt_bd(ImVec4(0.22f, 0.72f, 0.96f, 0.90f)) : lt_bd(ImVec4(0.32f, 0.39f, 0.50f, 0.85f));
                    ImVec4 b_fg = mounted ? lt_fg(ImVec4(0.68f, 0.92f, 1.00f, 1.0f)) : ThemeColors::text_muted;
                    if (!mounted && (pt.type_label == "EFI" || pt.type_label == "Recup.")) {
                        b_bg = lt_bg(ImVec4(0.24f, 0.19f, 0.10f, 1.0f));
                        b_bd = lt_bd(ImVec4(0.72f, 0.52f, 0.18f, 0.85f));
                        b_fg = lt_fg(ImVec4(0.95f, 0.80f, 0.48f, 1.0f));
                    }
                    const float b_h = 16.0f;
                    const float b_y = std::floor(rp0.y + (row_h - b_h) * 0.5f);
                    ImVec2 bp_end{};
                    ImGui::PushFont(small_font);
                    draw_badge_pill(dl, ImVec2(rp0.x + 4.0f, b_y), badge_txt.c_str(),
                                    b_bg, b_bd, b_fg, 4.0f, b_h, &bp_end);
                    ImGui::PopFont();

                    // Right-aligned size
                    std::string sz_txt = format_bytes(pt.length_bytes);
                    ImVec2 sz_dim = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, sz_txt.c_str());
                    float sz_x = std::floor(rp1.x - 5.0f - sz_dim.x);
                    dl->AddText(small_font, sm_sz,
                                ImVec2(sz_x, std::floor(rp0.y + (row_h - sm_sz) * 0.5f)),
                                to_u32(mounted ? ThemeColors::text_primary : ThemeColors::text_muted),
                                sz_txt.c_str());

                    // Middle label: filesystem (NTFS/FAT32) if mounted, or "Sistema" / label if fits
                    const float mid_x = bp_end.x + 5.0f;
                    const float mid_avail = sz_x - mid_x - 4.0f;
                    if (mid_avail >= 22.0f) {
                        std::string mid_txt;
                        if (mounted) {
                            mid_txt = !pt.fs_type.empty() ? pt.fs_type : pt.type_label;
                        } else if (pt.type_label == "EFI") {
                            mid_txt = "Sistema";
                        } else if (pt.type_label == "MSR") {
                            mid_txt = "Reserv.";
                        } else if (pt.type_label == "Recup.") {
                            mid_txt = "WinRE";
                        }
                        if (!mid_txt.empty()) {
                            ImVec2 mdim = small_font->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, mid_txt.c_str());
                            if (mdim.x <= mid_avail) {
                                dl->AddText(small_font, sm_sz,
                                            ImVec2(mid_x, std::floor(rp0.y + (row_h - sm_sz) * 0.5f)),
                                            to_u32(ThemeColors::text_muted), mid_txt.c_str());
                            }
                        }
                    }

                    if (rhov) {
                        std::string tip;
                        char tb[256];
                        if (mounted) {
                            uint64_t used_b = (pt.total_bytes >= pt.free_bytes) ? (pt.total_bytes - pt.free_bytes) : 0;
                            double upct = (pt.total_bytes > 0) ? (100.0 * static_cast<double>(used_b) / static_cast<double>(pt.total_bytes)) : 0.0;
                            snprintf(tb, sizeof(tb),
                                     "Partição #%u — %s%s%s (%s)\nTamanho: %s  |  Usado: %s (%.0f%%)  |  Livre: %s\nInício: %s",
                                     pt.number,
                                     pt.letter.c_str(),
                                     pt.label.empty() ? "" : " ",
                                     pt.label.c_str(),
                                     pt.fs_type.empty() ? pt.type_label.c_str() : pt.fs_type.c_str(),
                                     format_bytes(pt.length_bytes).c_str(),
                                     format_bytes(used_b).c_str(),
                                     upct,
                                     format_bytes(pt.free_bytes).c_str(),
                                     format_bytes(pt.start_offset).c_str());
                        } else {
                            snprintf(tb, sizeof(tb),
                                     "Partição #%u — %s (sem letra montada)\nTamanho: %s\nInício: %s",
                                     pt.number,
                                     pt.type_label.c_str(),
                                     format_bytes(pt.length_bytes).c_str(),
                                     format_bytes(pt.start_offset).c_str());
                        }
                        ImGui::SetTooltip("%s", tb);
                    }

                    cur_y += row_h + ((pi_idx + 1 < disk->partitions.size()) ? row_gap_p : 0.0f);
                }
            }
        }

        const float card_h = (cur_y - card_p0.y) + card_pad;
        ImVec2 card_p1(card_p0.x + full_w, card_p0.y + card_h);

        // Draw outer card frame on background channel
        dl->ChannelsSetCurrent(0);
        dl->AddRectFilled(card_p0, card_p1, card_bg, 5.0f);
        dl->AddRect(card_p0, card_p1, card_bd, 5.0f, 0, 1.0f);
        dl->ChannelsMerge();

        // Advance layout cursor cleanly below card
        ImGui::SetCursorScreenPos(ImVec2(card_p0.x, card_p1.y));
        ImGui::Dummy(ImVec2(full_w, 0.0f));
    }

    ImGui::EndChild();
    return act;
}

} // namespace md::ui
