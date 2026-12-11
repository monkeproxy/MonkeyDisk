#pragma once

#include "imgui.h"
#include "implot.h"
#include "core/types.h"

namespace md::ui {

struct ThemeColors {
    static inline ImVec4 bg_main      = ImVec4(0.06f, 0.08f, 0.11f, 1.00f);
    static inline ImVec4 bg_panel     = ImVec4(0.09f, 0.11f, 0.16f, 1.00f);
    static inline ImVec4 bg_card      = ImVec4(0.12f, 0.15f, 0.21f, 1.00f);
    static inline ImVec4 border       = ImVec4(0.18f, 0.23f, 0.31f, 1.00f);
    static inline ImVec4 text_primary = ImVec4(0.92f, 0.95f, 0.98f, 1.00f);
    static inline ImVec4 text_muted   = ImVec4(0.56f, 0.64f, 0.75f, 1.00f);

    static inline ImVec4 accent_cyan   = ImVec4(0.22f, 0.74f, 0.97f, 1.00f);
    static inline ImVec4 accent_green  = ImVec4(0.13f, 0.77f, 0.37f, 1.00f);
    static inline ImVec4 accent_amber  = ImVec4(0.96f, 0.62f, 0.04f, 1.00f);
    static inline ImVec4 accent_red    = ImVec4(0.94f, 0.27f, 0.27f, 1.00f);
    static inline ImVec4 accent_purple = ImVec4(0.66f, 0.33f, 0.97f, 1.00f);
};

inline ImU32 bucket_color_u32(LatencyBucket b) {
    switch (b) {
        case LatencyBucket::Untested:       return IM_COL32(34,  42,  56,  255);
        case LatencyBucket::ZeroedTrim:     return IM_COL32(58,  84,  112, 255); // Distinct slate-blue for TRIM/zeroed
        case LatencyBucket::Optimal:        return IM_COL32(12,  128, 60,  255); // Deep emerald green
        case LatencyBucket::Good:           return IM_COL32(115, 232, 92,  255); // Luminous lime-green (distinct from Optimal & Yellow)
        case LatencyBucket::MildDelay:      return IM_COL32(250, 204, 21,  255); // Yellow
        case LatencyBucket::ModerateDelay:  return IM_COL32(249, 115, 22,  255); // Orange
        case LatencyBucket::SevereSlowdown: return IM_COL32(168, 85,  247, 255); // Purple
        case LatencyBucket::Error:          return IM_COL32(239, 68,  68,  255); // Red
        default:                            return IM_COL32(34,  42,  56,  255);
    }
}

inline const char* bucket_label(LatencyBucket b) {
    switch (b) {
        case LatencyBucket::Untested:       return "Não testado";
        case LatencyBucket::ZeroedTrim:     return "Zerado / TRIM";
        case LatencyBucket::Optimal:        return "Ótimo";
        case LatencyBucket::Good:           return "Bom";
        case LatencyBucket::MildDelay:      return "Atraso leve";
        case LatencyBucket::ModerateDelay:  return "Atraso moderado";
        case LatencyBucket::SevereSlowdown: return "Lentidão severa";
        case LatencyBucket::Error:          return "Erro / Bad Block";
        default:                            return "";
    }
}

inline void apply_monkeydisk_theme() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 6.0f;
    s.ChildRounding     = 6.0f;
    s.FrameRounding     = 5.0f;
    s.PopupRounding     = 6.0f;
    s.ScrollbarRounding = 6.0f;
    s.GrabRounding      = 4.0f;
    s.TabRounding       = 5.0f;
    s.WindowBorderSize  = 1.0f;
    s.ChildBorderSize   = 1.0f;
    s.FrameBorderSize   = 1.0f;
    s.ItemSpacing       = ImVec2(8.0f, 6.0f);
    s.FramePadding      = ImVec2(8.0f, 5.0f);
    s.WindowPadding     = ImVec2(10.0f, 10.0f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = ThemeColors::text_primary;
    c[ImGuiCol_TextDisabled]         = ThemeColors::text_muted;
    c[ImGuiCol_WindowBg]             = ThemeColors::bg_main;
    c[ImGuiCol_ChildBg]              = ThemeColors::bg_panel;
    c[ImGuiCol_PopupBg]              = ImVec4(0.10f, 0.13f, 0.18f, 0.98f);
    c[ImGuiCol_Border]               = ThemeColors::border;
    c[ImGuiCol_FrameBg]              = ThemeColors::bg_card;
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.16f, 0.21f, 0.29f, 1.00f);
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.20f, 0.26f, 0.36f, 1.00f);
    c[ImGuiCol_TitleBg]              = ThemeColors::bg_panel;
    c[ImGuiCol_TitleBgActive]        = ImVec4(0.11f, 0.15f, 0.22f, 1.00f);
    c[ImGuiCol_Button]               = ImVec4(0.15f, 0.20f, 0.28f, 1.00f);
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.20f, 0.28f, 0.39f, 1.00f);
    c[ImGuiCol_ButtonActive]         = ImVec4(0.22f, 0.50f, 0.72f, 1.00f);
    c[ImGuiCol_Header]               = ImVec4(0.16f, 0.24f, 0.35f, 1.00f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.20f, 0.32f, 0.46f, 1.00f);
    c[ImGuiCol_HeaderActive]         = ImVec4(0.22f, 0.45f, 0.65f, 1.00f);
    c[ImGuiCol_Separator]            = ThemeColors::border;
    c[ImGuiCol_CheckMark]            = ThemeColors::accent_cyan;
    c[ImGuiCol_SliderGrab]           = ThemeColors::accent_cyan;
    c[ImGuiCol_SliderGrabActive]     = ImVec4(0.38f, 0.82f, 1.00f, 1.00f);
    c[ImGuiCol_PlotHistogram]        = ThemeColors::accent_cyan;
    c[ImGuiCol_TableHeaderBg]        = ImVec4(0.13f, 0.17f, 0.24f, 1.00f);
    c[ImGuiCol_TableRowBg]           = ImVec4(0.09f, 0.11f, 0.16f, 1.00f);
    c[ImGuiCol_TableRowBgAlt]        = ImVec4(0.11f, 0.14f, 0.19f, 1.00f);

    // ImPlot matching dark style (thin, crisp lines, flush rounded plot inside panel)
    ImPlotStyle& ps = ImPlot::GetStyle();
    ps.LineWeight  = 1.25f;
    ps.FillAlpha   = 0.20f;
    ps.PlotPadding = ImVec2(0.0f, 8.0f);
    ps.Colors[ImPlotCol_PlotBg]     = ImVec4(0.07f, 0.09f, 0.13f, 1.00f);
    ps.Colors[ImPlotCol_FrameBg]    = ImVec4(0.09f, 0.11f, 0.16f, 1.00f);
    ps.Colors[ImPlotCol_PlotBorder] = ThemeColors::border;
}

} // namespace md::ui
