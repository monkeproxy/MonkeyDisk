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

    // Extra surface colors (top bar). Dark values == the v1.8.8 literals.
    static inline ImVec4 topbar_bg     = ImVec4(0.135f, 0.168f, 0.235f, 1.00f);
    static inline ImVec4 topbar_border = ImVec4(0.24f, 0.31f, 0.42f, 1.00f);
    // Light Mode state (false == Dark Mode, pixel-identical to v1.8.8)
    static inline bool   light = false;
};

inline bool is_light() { return ThemeColors::light; }

// ---------------------------------------------------------------------------
// Light Mode colour mapping.
// All the UI was designed with dark-theme literals. In Dark Mode these helpers
// are the identity function (zero regression). In Light Mode they convert a
// dark-theme colour to a high-contrast light-theme equivalent, keeping the hue
// (so semantic colours - green/amber/red/blue... - stay recognisable):
//   lt_bg : fills (dark tints  -> light tints)
//   lt_bd : borders/outlines   (-> dark, saturated)
//   lt_fg : text/icons         (light ink -> dark ink)
//   lt_ov : white translucent overlays (hover shine) -> dark translucent
// ---------------------------------------------------------------------------
namespace lt_detail {
    inline ImVec4 hsv(float h, float s, float v, float a) {
        ImVec4 o; ImGui::ColorConvertHSVtoRGB(h, s < 0 ? 0 : (s > 1 ? 1 : s), v < 0 ? 0 : (v > 1 ? 1 : v), o.x, o.y, o.z);
        o.w = a; return o;
    }
    inline ImVec4 bg(const ImVec4& c) {
        float h, s, v; ImGui::ColorConvertRGBtoHSV(c.x, c.y, c.z, h, s, v);
        if (c.w < 0.75f) {                        // translucent zone/overlay tint
            return hsv(h, s < 0.2f ? 0.0f : 0.62f, s < 0.2f ? 0.55f : 0.86f, c.w * 0.85f);
        }
        float s2 = (s < 0.45f) ? s * 0.18f : (s * 0.38f > 0.40f ? 0.40f : s * 0.38f);
        float v2 = 0.975f - 0.25f * v;
        return hsv(h, s2, v2, c.w);
    }
    inline ImVec4 bd(const ImVec4& c) {
        float h, s, v; ImGui::ColorConvertRGBtoHSV(c.x, c.y, c.z, h, s, v);
        float a = c.w < 0.92f ? 0.92f : c.w;
        if (s < 0.5f && v < 0.65f)                // slate/neutral border -> dark grey
            return hsv(h, s * 0.25f, 0.46f - 0.30f * v, a);
        return hsv(h, s + 0.10f, v * 0.68f, a);   // accent border -> deeper accent
    }
    inline ImVec4 fg(const ImVec4& c) {
        float h, s, v; ImGui::ColorConvertRGBtoHSV(c.x, c.y, c.z, h, s, v);
        if (s < 0.30f)                            // white / grey / slate text -> charcoal
            return hsv(h, s * 0.5f, 0.10f + (1.0f - v) * 0.50f, c.w);
        return hsv(h, s + 0.55f, 0.26f + 0.20f * (1.0f - v), c.w); // coloured text -> dark ink of same hue
    }
    inline ImVec4 ov(const ImVec4& c) {           // white shine -> dark shade
        return ImVec4(0.0f, 0.0f, 0.0f, c.w * 2.4f > 1.0f ? 1.0f : c.w * 2.4f);
    }
    inline ImVec4 u2v(ImU32 u) { return ImGui::ColorConvertU32ToFloat4(u); }
    inline ImU32  v2u(const ImVec4& v) { return ImGui::ColorConvertFloat4ToU32(v); }
}
inline ImVec4 lt_bg(const ImVec4& c) { return is_light() ? lt_detail::bg(c) : c; }
inline ImVec4 lt_bd(const ImVec4& c) { return is_light() ? lt_detail::bd(c) : c; }
inline ImVec4 lt_fg(const ImVec4& c) { return is_light() ? lt_detail::fg(c) : c; }
inline ImVec4 lt_ov(const ImVec4& c) { return is_light() ? lt_detail::ov(c) : c; }
inline ImU32  lt_bg(ImU32 c) { return is_light() ? lt_detail::v2u(lt_detail::bg(lt_detail::u2v(c))) : c; }
inline ImU32  lt_bd(ImU32 c) { return is_light() ? lt_detail::v2u(lt_detail::bd(lt_detail::u2v(c))) : c; }
inline ImU32  lt_fg(ImU32 c) { return is_light() ? lt_detail::v2u(lt_detail::fg(lt_detail::u2v(c))) : c; }
inline ImU32  lt_ov(ImU32 c) { return is_light() ? lt_detail::v2u(lt_detail::ov(lt_detail::u2v(c))) : c; }
// pick(dark, light): explicit per-theme value
template <typename T> inline T lt_pick(const T& dark, const T& light) { return is_light() ? light : dark; }

inline ImU32 bucket_color_u32(LatencyBucket b) {
    if (is_light()) {
        // Light Mode: only the two neutral buckets change (functional colours stay identical)
        if (b == LatencyBucket::Untested)   return IM_COL32(246, 247, 249, 255); // near-white
        if (b == LatencyBucket::ZeroedTrim) return IM_COL32(96,  108, 126, 255); // clearly darker slate
    }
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

inline void apply_monkeydisk_theme(bool light = false) {
    // --- 1. Palette ---------------------------------------------------------
    if (light) {
        ThemeColors::bg_main       = ImVec4(1.000f, 1.000f, 1.000f, 1.0f); // white program background
        ThemeColors::bg_panel      = ImVec4(0.855f, 0.867f, 0.886f, 1.0f); // light-grey section cards
        ThemeColors::bg_card       = ImVec4(0.945f, 0.950f, 0.961f, 1.0f); // inner cards
        ThemeColors::border        = ImVec4(0.290f, 0.322f, 0.373f, 1.0f); // dark-grey borders
        ThemeColors::text_primary  = ImVec4(0.040f, 0.055f, 0.075f, 1.0f); // near-black
        ThemeColors::text_muted    = ImVec4(0.205f, 0.230f, 0.275f, 1.0f); // dark charcoal (still clearly a secondary text)
        ThemeColors::accent_cyan   = ImVec4(0.030f, 0.360f, 0.640f, 1.0f); // deep blue
        ThemeColors::accent_green  = ImVec4(0.040f, 0.440f, 0.200f, 1.0f); // deep green
        ThemeColors::accent_amber  = ImVec4(0.690f, 0.370f, 0.000f, 1.0f); // deep amber
        ThemeColors::accent_red    = ImVec4(0.780f, 0.100f, 0.100f, 1.0f); // deep red
        ThemeColors::accent_purple = ImVec4(0.420f, 0.140f, 0.760f, 1.0f); // deep purple
        ThemeColors::topbar_bg     = ImVec4(0.745f, 0.769f, 0.800f, 1.0f); // darker grey top bar
        ThemeColors::topbar_border = ImVec4(0.050f, 0.060f, 0.080f, 1.0f); // near-black border
    } else {
        ThemeColors::bg_main       = ImVec4(0.06f, 0.08f, 0.11f, 1.00f);
        ThemeColors::bg_panel      = ImVec4(0.09f, 0.11f, 0.16f, 1.00f);
        ThemeColors::bg_card       = ImVec4(0.12f, 0.15f, 0.21f, 1.00f);
        ThemeColors::border        = ImVec4(0.18f, 0.23f, 0.31f, 1.00f);
        ThemeColors::text_primary  = ImVec4(0.92f, 0.95f, 0.98f, 1.00f);
        ThemeColors::text_muted    = ImVec4(0.56f, 0.64f, 0.75f, 1.00f);
        ThemeColors::accent_cyan   = ImVec4(0.22f, 0.74f, 0.97f, 1.00f);
        ThemeColors::accent_green  = ImVec4(0.13f, 0.77f, 0.37f, 1.00f);
        ThemeColors::accent_amber  = ImVec4(0.96f, 0.62f, 0.04f, 1.00f);
        ThemeColors::accent_red    = ImVec4(0.94f, 0.27f, 0.27f, 1.00f);
        ThemeColors::accent_purple = ImVec4(0.66f, 0.33f, 0.97f, 1.00f);
        ThemeColors::topbar_bg     = ImVec4(0.135f, 0.168f, 0.235f, 1.00f);
        ThemeColors::topbar_border = ImVec4(0.24f, 0.31f, 0.42f, 1.00f);
    }
    ThemeColors::light = light;

    // --- 2. Style metrics (identical in both themes) ------------------------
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
    s.DisabledAlpha     = light ? 0.78f : 0.60f; // Light Mode: disabled controls stay legible

    // --- 3. Colours ---------------------------------------------------------
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = ThemeColors::text_primary;
    c[ImGuiCol_TextDisabled]         = light ? ImVec4(0.38f, 0.41f, 0.46f, 1.0f) : ThemeColors::text_muted;
    c[ImGuiCol_WindowBg]             = ThemeColors::bg_main;
    c[ImGuiCol_ChildBg]              = ThemeColors::bg_panel;
    c[ImGuiCol_PopupBg]              = light ? ImVec4(0.965f, 0.970f, 0.978f, 1.0f) : ImVec4(0.10f, 0.13f, 0.18f, 0.98f);
    c[ImGuiCol_Border]               = ThemeColors::border;
    c[ImGuiCol_FrameBg]              = ThemeColors::bg_card;
    c[ImGuiCol_FrameBgHovered]       = lt_bg(ImVec4(0.16f, 0.21f, 0.29f, 1.00f));
    c[ImGuiCol_FrameBgActive]        = lt_bg(ImVec4(0.20f, 0.26f, 0.36f, 1.00f));
    c[ImGuiCol_TitleBg]              = ThemeColors::bg_panel;
    c[ImGuiCol_TitleBgActive]        = lt_bg(ImVec4(0.11f, 0.15f, 0.22f, 1.00f));
    c[ImGuiCol_Button]               = light ? ImVec4(0.875f, 0.890f, 0.910f, 1.0f) : ImVec4(0.15f, 0.20f, 0.28f, 1.00f);
    c[ImGuiCol_ButtonHovered]        = light ? ImVec4(0.760f, 0.825f, 0.905f, 1.0f) : ImVec4(0.20f, 0.28f, 0.39f, 1.00f);
    c[ImGuiCol_ButtonActive]         = light ? ImVec4(0.630f, 0.745f, 0.870f, 1.0f) : ImVec4(0.22f, 0.50f, 0.72f, 1.00f);
    c[ImGuiCol_Header]               = light ? ImVec4(0.800f, 0.850f, 0.910f, 1.0f) : ImVec4(0.16f, 0.24f, 0.35f, 1.00f);
    c[ImGuiCol_HeaderHovered]        = light ? ImVec4(0.700f, 0.785f, 0.890f, 1.0f) : ImVec4(0.20f, 0.32f, 0.46f, 1.00f);
    c[ImGuiCol_HeaderActive]         = light ? ImVec4(0.600f, 0.710f, 0.850f, 1.0f) : ImVec4(0.22f, 0.45f, 0.65f, 1.00f);
    c[ImGuiCol_Separator]            = ThemeColors::border;
    c[ImGuiCol_CheckMark]            = ThemeColors::accent_cyan;
    c[ImGuiCol_SliderGrab]           = ThemeColors::accent_cyan;
    c[ImGuiCol_SliderGrabActive]     = light ? ImVec4(0.02f, 0.25f, 0.50f, 1.0f) : ImVec4(0.38f, 0.82f, 1.00f, 1.00f);
    c[ImGuiCol_PlotHistogram]        = ThemeColors::accent_cyan;
    c[ImGuiCol_TableHeaderBg]        = lt_bg(ImVec4(0.13f, 0.17f, 0.24f, 1.00f));
    c[ImGuiCol_TableRowBg]           = lt_bg(ImVec4(0.09f, 0.11f, 0.16f, 1.00f));
    c[ImGuiCol_TableRowBgAlt]        = lt_bg(ImVec4(0.11f, 0.14f, 0.19f, 1.00f));
    c[ImGuiCol_TableBorderStrong]    = light ? ThemeColors::border : ImVec4(0.31f, 0.31f, 0.35f, 1.00f);
    c[ImGuiCol_TableBorderLight]     = light ? ImVec4(0.58f, 0.61f, 0.66f, 1.0f) : ImVec4(0.23f, 0.23f, 0.25f, 1.00f);
    c[ImGuiCol_ScrollbarBg]          = light ? ImVec4(0.90f, 0.91f, 0.93f, 1.0f) : ImVec4(0.02f, 0.02f, 0.02f, 0.53f);
    c[ImGuiCol_ScrollbarGrab]        = light ? ImVec4(0.55f, 0.58f, 0.63f, 1.0f) : ImVec4(0.31f, 0.31f, 0.31f, 1.00f);
    c[ImGuiCol_ScrollbarGrabHovered] = light ? ImVec4(0.42f, 0.45f, 0.50f, 1.0f) : ImVec4(0.41f, 0.41f, 0.41f, 1.00f);
    c[ImGuiCol_ScrollbarGrabActive]  = light ? ImVec4(0.30f, 0.33f, 0.38f, 1.0f) : ImVec4(0.51f, 0.51f, 0.51f, 1.00f);
    c[ImGuiCol_ModalWindowDimBg]     = light ? ImVec4(0.10f, 0.12f, 0.16f, 0.45f) : ImVec4(0.80f, 0.80f, 0.80f, 0.35f);

    // ImPlot matching style (thin, crisp lines, flush rounded plot inside panel)
    ImPlotStyle& ps = ImPlot::GetStyle();
    ps.LineWeight  = 1.25f;
    ps.FillAlpha   = 0.20f;
    ps.PlotPadding = ImVec2(0.0f, 8.0f);
    ps.Colors[ImPlotCol_PlotBg]     = light ? ImVec4(0.985f, 0.988f, 0.992f, 1.0f) : ImVec4(0.07f, 0.09f, 0.13f, 1.00f);
    ps.Colors[ImPlotCol_FrameBg]    = light ? ThemeColors::bg_card : ImVec4(0.09f, 0.11f, 0.16f, 1.00f);
    ps.Colors[ImPlotCol_PlotBorder] = ThemeColors::border;
}

} // namespace md::ui
