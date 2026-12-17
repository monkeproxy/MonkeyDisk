#include "ui/top_bar/top_bar.h"
#include "ui/top_bar/top_bar_icons.h"
#include "ui/theme.h"
#include "imgui.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

namespace md::ui {

namespace {

std::string disk_combo_label(const DiskInfo& d) {
    char buf[256];
    snprintf(buf, sizeof(buf), "#%d %s (%s) — %s",
             d.disk_number,
             d.model.c_str(),
             format_bytes(d.total_bytes).c_str(),
             d.volumes_summary().c_str());
    return buf;
}

ImU32 col_u32(const ImVec4& c, float alpha_mul = 1.0f) {
    return IM_COL32(
        static_cast<int>(std::clamp(c.x, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.y, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.z, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.w * alpha_mul, 0.0f, 1.0f) * 255.0f)
    );
}

float draw_combo_pill(ImDrawList* dl, ImFont* font, float font_sz,
                      ImVec2 pos, const char* text,
                      const ImVec4& bg, const ImVec4& bd, const ImVec4& fg,
                      float pad_x = 4.5f, float height = 16.5f) {
    ImVec2 tsz = font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, text);
    float w = std::ceil(tsz.x + pad_x * 2.0f);
    ImVec2 p1(pos.x + w, pos.y + height);
    dl->AddRectFilled(pos, p1, col_u32(bg), 4.0f);
    dl->AddRect(pos, p1, col_u32(bd), 4.0f, 0, 1.0f);
    dl->AddText(font, font_sz,
                ImVec2(std::floor(pos.x + pad_x), std::floor(pos.y + (height - tsz.y) * 0.5f)),
                col_u32(fg), text);
    return w;
}

// Draws [SSD/HD] + [NVMe/SATA] + optional [SO/WinPE/App] pills + clean disk label inside a combo preview or dropdown row.
void draw_disk_entry_with_pills(ImDrawList* dl, ImVec2 row_min, ImVec2 row_max,
                                const DiskInfo& d, ImFont* small_font,
                                float clip_right, bool highlight_hd_text = false) {
    const float sm_sz  = small_font ? small_font->FontSize : ImGui::GetFontSize();
    ImFont* pfont      = small_font ? small_font : ImGui::GetFont();
    const float row_h  = row_max.y - row_min.y;
    const float pill_h = 16.5f;
    const float pill_y = std::floor(row_min.y + (row_h - pill_h) * 0.5f);

    dl->PushClipRect(row_min, ImVec2(clip_right, row_max.y), true);

    float x = row_min.x + 6.0f;

    // 1. Media type pill: SSD (blue) or HD (amber)
    if (d.is_ssd_likely) {
        x += draw_combo_pill(dl, pfont, sm_sz, ImVec2(x, pill_y), "SSD",
                             lt_bg(ImVec4(0.08f, 0.24f, 0.42f, 1.0f)),
                             lt_bd(ImVec4(0.24f, 0.64f, 0.98f, 0.95f)),
                             lt_fg(ImVec4(0.72f, 0.92f, 1.00f, 1.0f)), 4.5f, pill_h);
    } else {
        x += draw_combo_pill(dl, pfont, sm_sz, ImVec2(x, pill_y), "HD",
                             lt_bg(ImVec4(0.44f, 0.25f, 0.06f, 1.0f)),
                             lt_bd(ImVec4(0.95f, 0.64f, 0.14f, 0.95f)),
                             lt_fg(ImVec4(1.00f, 0.88f, 0.54f, 1.0f)), 4.5f, pill_h);
    }
    x += 4.0f;

    // 2. Protocol pill: NVMe (cyan) / SATA (green) / fallback
    const char* proto_lbl = "N/D";
    ImVec4 pr_bg = lt_bg(ImVec4(0.12f, 0.16f, 0.23f, 1.0f));
    ImVec4 pr_bd = lt_bd(ImVec4(0.30f, 0.38f, 0.50f, 0.92f));
    ImVec4 pr_fg = ThemeColors::text_muted;
    if (is_nvme_like(d.interface_kind)) {
        proto_lbl = "NVMe";
        pr_bg = lt_bg(ImVec4(0.08f, 0.24f, 0.35f, 1.0f));
        pr_bd = lt_bd(ImVec4(0.22f, 0.74f, 0.97f, 0.95f));
        pr_fg = lt_fg(ImVec4(0.66f, 0.92f, 1.00f, 1.0f));
    } else if (d.interface_kind == InterfaceKind::SATA || d.interface_kind == InterfaceKind::USB_SATA) {
        proto_lbl = "SATA";
        pr_bg = lt_bg(ImVec4(0.08f, 0.28f, 0.18f, 1.0f));
        pr_bd = lt_bd(ImVec4(0.18f, 0.74f, 0.40f, 0.92f));
        pr_fg = lt_fg(ImVec4(0.56f, 0.96f, 0.72f, 1.0f));
    } else if (d.interface_kind == InterfaceKind::USB_Generic) {
        proto_lbl = "USB";
        pr_bg = lt_bg(ImVec4(0.36f, 0.22f, 0.06f, 1.0f));
        pr_bd = lt_bd(ImVec4(0.92f, 0.60f, 0.14f, 0.95f));
        pr_fg = lt_fg(ImVec4(1.00f, 0.86f, 0.50f, 1.0f));
    } else if (d.interface_kind == InterfaceKind::SAS_SCSI) {
        proto_lbl = "SAS";
        pr_fg = ThemeColors::text_primary;
    } else if (d.interface_kind == InterfaceKind::Virtual) {
        proto_lbl = "Virt.";
        pr_fg = ThemeColors::text_muted;
    }
    x += draw_combo_pill(dl, pfont, sm_sz, ImVec2(x, pill_y), proto_lbl, pr_bg, pr_bd, pr_fg, 4.5f, pill_h);

    // 3. Optional protection pill: SO / WinPE / App/USB (replaces [SO] brackets)
    if (d.is_os_disk || d.is_winpe_ramdisk || d.is_self_boot_disk) {
        x += 4.0f;
        const char* prot_lbl = d.is_os_disk ? "SO" : (d.is_winpe_ramdisk ? "WinPE" : "App/USB");
        ImVec4 pt_bg = d.is_os_disk
            ? lt_bg(ImVec4(0.24f, 0.16f, 0.34f, 1.0f))
            : (d.is_winpe_ramdisk ? lt_bg(ImVec4(0.20f, 0.18f, 0.34f, 1.0f)) : lt_bg(ImVec4(0.28f, 0.20f, 0.10f, 1.0f)));
        ImVec4 pt_bd = d.is_os_disk
            ? lt_bd(ImVec4(0.66f, 0.44f, 0.92f, 0.92f))
            : (d.is_winpe_ramdisk ? lt_bd(ImVec4(0.56f, 0.52f, 0.94f, 0.92f)) : lt_bd(ImVec4(0.84f, 0.58f, 0.22f, 0.92f)));
        ImVec4 pt_fg = d.is_os_disk
            ? lt_fg(ImVec4(0.86f, 0.74f, 1.00f, 1.0f))
            : (d.is_winpe_ramdisk ? lt_fg(ImVec4(0.82f, 0.80f, 1.00f, 1.0f)) : lt_fg(ImVec4(0.98f, 0.84f, 0.56f, 1.0f)));
        x += draw_combo_pill(dl, pfont, sm_sz, ImVec2(x, pill_y), prot_lbl, pt_bg, pt_bd, pt_fg, 4.5f, pill_h);
    }
    x += 6.0f;

    // 4. Disk label text
    std::string lbl = disk_combo_label(d);
    ImFont* main_font = ImGui::GetFont();
    float main_sz = ImGui::GetFontSize();
    ImVec2 lsz = main_font->CalcTextSizeA(main_sz, FLT_MAX, 0.0f, lbl.c_str());
    ImVec4 txt_col = highlight_hd_text ? lt_fg(ImVec4(1.00f, 0.90f, 0.66f, 1.0f)) : ThemeColors::text_primary;
    dl->AddText(main_font, main_sz,
                ImVec2(std::floor(x), std::floor(row_min.y + (row_h - lsz.y) * 0.5f)),
                col_u32(txt_col), lbl.c_str());

    dl->PopClipRect();
}

// Measures exact pixel width required to render a disk entry (left pad + pills + label) without clipping.
float measure_disk_entry_width(const DiskInfo& d, ImFont* small_font) {
    ImFont* pfont     = small_font ? small_font : ImGui::GetFont();
    const float sm_sz = pfont->FontSize;
    auto pill_w = [&](const char* txt) -> float {
        return std::ceil(pfont->CalcTextSizeA(sm_sz, FLT_MAX, 0.0f, txt).x + 9.0f);
    };

    float w = 6.0f;
    w += pill_w(d.is_ssd_likely ? "SSD" : "HD") + 4.0f;

    const char* proto_lbl = "N/D";
    if (is_nvme_like(d.interface_kind))                                                     proto_lbl = "NVMe";
    else if (d.interface_kind == InterfaceKind::SATA || d.interface_kind == InterfaceKind::USB_SATA) proto_lbl = "SATA";
    else if (d.interface_kind == InterfaceKind::USB_Generic)                                proto_lbl = "USB";
    else if (d.interface_kind == InterfaceKind::SAS_SCSI)                                   proto_lbl = "SAS";
    else if (d.interface_kind == InterfaceKind::Virtual)                                    proto_lbl = "Virt.";
    w += pill_w(proto_lbl);

    if (d.is_os_disk || d.is_winpe_ramdisk || d.is_self_boot_disk) {
        const char* prot_lbl = d.is_os_disk ? "SO" : (d.is_winpe_ramdisk ? "WinPE" : "App/USB");
        w += 4.0f + pill_w(prot_lbl);
    }
    w += 6.0f;

    std::string lbl = disk_combo_label(d);
    ImFont* main_font = ImGui::GetFont();
    w += std::ceil(main_font->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, 0.0f, lbl.c_str()).x);
    return w;
}

// Draws a 1:1 pixel-aligned baked reference icon from ImGui's font atlas with dynamic tint color.
void draw_atlas_icon(ImDrawList* dl, ImVec2 btn_p0, float btn_w, float btn_h, ImVec2 uv0, ImVec2 uv1, ImU32 col) {
    const auto& atlas = top_bar_icon_atlas();
    if (!atlas.ready) return;
    const float icon_px = static_cast<float>(kTopBarIconSize);
    const float x0 = std::floor(btn_p0.x + (btn_w - icon_px) * 0.5f);
    const float y0 = std::floor(btn_p0.y + (btn_h - icon_px) * 0.5f);
    dl->AddImage(ImGui::GetIO().Fonts->TexID,
                 ImVec2(x0, y0),
                 ImVec2(x0 + icon_px, y0 + icon_px),
                 uv0, uv1, col);
}

struct SquarePillStyle {
    ImVec4 bg;
    ImVec4 bg_hover;
    ImVec4 border;
    ImVec4 icon;
    float  border_thick = 1.15f;
};

struct TransportPillPalette {
    ImVec4 bg_on,  bd_on,  ic_on;
    ImVec4 bg_hov, bd_hov, ic_hov;
    ImVec4 bg_off, bd_off, ic_off;
};

bool render_square_icon_pill(const char* id,
                             float side,
                             bool enabled,
                             const SquarePillStyle& st,
                             const char* tooltip,
                             ImVec2 uv0,
                             ImVec2 uv1) {
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + side, p0.y + side);

    bool clicked = false;
    if (enabled) {
        clicked = ImGui::InvisibleButton(id, ImVec2(side, side));
    } else {
        ImGui::Dummy(ImVec2(side, side));
    }
    bool hovered = ImGui::IsItemHovered();

    ImVec4 bg = (enabled && hovered) ? st.bg_hover : st.bg;
    float alpha_mul = enabled ? 1.0f : (is_light() ? 0.62f : 0.42f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, col_u32(bg, enabled ? 1.0f : 0.65f), 4.5f);
    dl->AddRect(p0, p1, col_u32(st.border, alpha_mul), 4.5f, 0, st.border_thick);

    draw_atlas_icon(dl, p0, side, side, uv0, uv1, col_u32(st.icon, alpha_mul));

    if (hovered && tooltip && tooltip[0]) {
        ImGui::SetTooltip("%s", tooltip);
    }
    return clicked;
}

// Theme toggle pill (same square pill aesthetic). Icon is drawn procedurally:
//   Light Mode active -> sun  (☼)    Dark Mode active -> crescent moon (☾)
bool render_theme_pill(const char* id, float side, const SquarePillStyle& st, bool light_active, const char* tooltip) {
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + side, p0.y + side);
    bool clicked = ImGui::InvisibleButton(id, ImVec2(side, side));
    bool hovered = ImGui::IsItemHovered();

    const ImVec4 bg = hovered ? st.bg_hover : st.bg;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, col_u32(bg), 4.5f);
    dl->AddRect(p0, p1, col_u32(st.border), 4.5f, 0, st.border_thick);

    const ImU32 ic = col_u32(st.icon);
    const ImVec2 c(std::floor(p0.x + side * 0.5f) + 0.5f, std::floor(p0.y + side * 0.5f) + 0.5f);
    if (light_active) {
        // ☼ : ring + 8 rays
        dl->AddCircle(c, 3.6f, ic, 20, 1.5f);
        for (int i = 0; i < 8; ++i) {
            const float a  = static_cast<float>(i) * 0.78539816f;
            const float ca = std::cos(a), sa = std::sin(a);
            dl->AddLine(ImVec2(c.x + ca * 6.0f, c.y + sa * 6.0f),
                        ImVec2(c.x + ca * 8.3f, c.y + sa * 8.3f), ic, 1.5f);
        }
    } else {
        // ☾ : filled disc with an offset disc carved out using the pill background
        dl->AddCircleFilled(c, 6.6f, ic, 28);
        dl->AddCircleFilled(ImVec2(c.x + 3.6f, c.y - 2.6f), 5.6f, col_u32(bg), 28);
    }

    if (hovered && tooltip && tooltip[0]) {
        ImGui::SetTooltip("%s", tooltip);
    }
    return clicked;
}

bool render_transport_pill(const char* id,
                           float w,
                           float h,
                           bool enabled,
                           const TransportPillPalette& pal,
                           const char* tooltip,
                           ImVec2 uv0,
                           ImVec2 uv1) {
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + w, p0.y + h);

    bool clicked = false;
    if (enabled) {
        clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    } else {
        ImGui::Dummy(ImVec2(w, h));
    }
    bool hovered = ImGui::IsItemHovered();

    const ImVec4& bg = !enabled ? pal.bg_off : (hovered ? pal.bg_hov : pal.bg_on);
    const ImVec4& bd = !enabled ? pal.bd_off : (hovered ? pal.bd_hov : pal.bd_on);
    const ImVec4& ic = !enabled ? pal.ic_off : (hovered ? pal.ic_hov : pal.ic_on);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, col_u32(bg), 5.0f);
    dl->AddRect(p0, p1, col_u32(bd), 5.0f, 0, enabled ? 1.20f : 1.00f);
    draw_atlas_icon(dl, p0, w, h, uv0, uv1, col_u32(ic));

    if (hovered && tooltip && tooltip[0]) {
        ImGui::SetTooltip("%s", tooltip);
    }
    return clicked;
}

} // namespace

TopBarActions render_top_bar(const std::vector<DiskInfo>& disks,
                             int selected_disk_idx,
                             TestConfig& config,
                             bool is_running,
                             bool is_paused,
                             bool is_bench_unlocked,
                             ImFont* brand_font) {
    TopBarActions act;

    const DiskInfo* cur = (selected_disk_idx >= 0 && selected_disk_idx < static_cast<int>(disks.size()))
        ? &disks[selected_disk_idx] : nullptr;

    // Distinct, elevated top-bar background color (clearly separated from main panels below)
    ImVec4 topbar_bg     = ThemeColors::topbar_bg;
    ImVec4 panel_border  = is_bench_unlocked ? ThemeColors::accent_red : ThemeColors::topbar_border;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, topbar_bg);
    ImGui::PushStyleColor(ImGuiCol_Border,  panel_border);
    ImGui::BeginChild("##TopBar", ImVec2(0, 76.0f), true, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleColor(2);

    const float full_w  = ImGui::GetContentRegionAvail().x;
    const float sq_btn  = ImGui::GetFrameHeight(); // Square pill button matching combo height (~25px)

    // --- Row 1: Emphasized Brand + Disk Selector + Refresh + Settings + [Open Space] + Right-Aligned Shield & Padlock ---
    const float row1_y = ImGui::GetCursorPosY();
    if (brand_font) {
        const float brand_h = brand_font->FontSize;
        ImGui::SetCursorPosY(row1_y + std::max(0.0f, (sq_btn - brand_h) * 0.5f - 0.5f));
        ImGui::PushFont(brand_font);
        ImGui::TextColored(ThemeColors::accent_amber, "MonkeyDisk");
        ImGui::PopFont();
    } else {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ThemeColors::accent_amber, "MonkeyDisk");
    }
    ImGui::SameLine(0, 4);
    ImGui::SetCursorPosY(row1_y + std::max(0.0f, (sq_btn - ImGui::GetTextLineHeight()) * 0.5f + 1.0f));
    ImGui::TextDisabled("v2.1.0");

    // Square Instagram button right next to version (full-bleed icon + lilac highlight that lights up on hover)
    const auto& icons = top_bar_icon_atlas();
    ImGui::SameLine(0, 7.0f);
    ImGui::SetCursorPosY(row1_y);
    {
        ImVec2 ig_p0 = ImGui::GetCursorScreenPos();
        ImVec2 ig_p1(ig_p0.x + sq_btn, ig_p0.y + sq_btn);
        if (ImGui::InvisibleButton("##InstagramBtn", ImVec2(sq_btn, sq_btn))) {
            ShellExecuteW(nullptr, L"open", L"https://instagram.com/pedroinfonotebooks", nullptr, nullptr, SW_SHOWNORMAL);
        }
        bool ig_hov = ImGui::IsItemHovered();
        if (ig_hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("Me ajude com o projeto seguindo meu Instagram, obrigado :)");
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (ig_hov) {
            dl->AddRect(ImVec2(ig_p0.x - 1.5f, ig_p0.y - 1.5f),
                        ImVec2(ig_p1.x + 1.5f, ig_p1.y + 1.5f),
                        lt_bd(IM_COL32(204, 148, 255, 115)), 6.5f, 0, 2.5f);
        }
        if (icons.ready) {
            dl->AddImageRounded(ImGui::GetIO().Fonts->TexID,
                                ImVec2(ig_p0.x + 1.0f, ig_p0.y + 1.0f),
                                ImVec2(ig_p1.x - 1.0f, ig_p1.y - 1.0f),
                                icons.uv_instagram_min, icons.uv_instagram_max,
                                ig_hov ? IM_COL32(255, 255, 255, 255) : IM_COL32(240, 240, 240, 255),
                                4.2f);
        }
        ImU32 ig_border = ig_hov ? lt_bd(IM_COL32(224, 178, 255, 255)) : lt_bd(IM_COL32(182, 130, 232, 195));
        dl->AddRect(ig_p0, ig_p1, ig_border, 5.0f, 0, ig_hov ? 1.5f : 1.25f);
    }

    ImGui::SameLine(0, 8.0f);
    ImGui::SetCursorPosY(row1_y);

    ImGuiIO& io = ImGui::GetIO();
    ImFont* small_font = (io.Fonts->Fonts.Size >= 3 && io.Fonts->Fonts[2]) ? io.Fonts->Fonts[2] : ImGui::GetFont();
    const bool is_hd_selected = (cur && !cur->is_ssd_likely);

    // Size disk selector to comfortably fit the widest detected disk (pills + full name + small slack),
    // while capping gracefully for very long enterprise model names and never crowding the right-hand controls.
    const float left_btns_w    = sq_btn * 2.0f + 5.0f; // [Refresh] + [Settings]
    const float right_pair_w   = sq_btn * 3.0f + 10.0f; // [Theme] + [Shield] + [Padlock]
    const float avail_row1     = ImGui::GetContentRegionAvail().x;
    const float max_possible_w = std::max(140.0f, avail_row1 - left_btns_w - right_pair_w - 20.0f);
    const float arrow_reserve  = sq_btn + 3.0f;
    float max_entry_w = 0.0f;
    for (const auto& d : disks) {
        max_entry_w = std::max(max_entry_w, measure_disk_entry_width(d, small_font));
    }
    const float slack_px   = 26.0f; // small breathing room for slightly longer names
    const float desired_w  = std::clamp(max_entry_w + arrow_reserve + slack_px, 340.0f, 580.0f);
    float disk_combo_w     = std::min(max_possible_w, desired_w);

    ImDrawList* bar_dl = ImGui::GetWindowDrawList();
    ImVec2 combo_p0 = ImGui::GetCursorScreenPos();
    ImVec2 combo_p1(combo_p0.x + disk_combo_w, combo_p0.y + sq_btn);

    ImGui::BeginDisabled(is_running);
    if (is_hd_selected) {
        ImGui::PushStyleColor(ImGuiCol_FrameBg,        lt_bg(ImVec4(0.30f, 0.19f, 0.05f, 1.0f)));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, lt_bg(ImVec4(0.39f, 0.24f, 0.07f, 1.0f)));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive,  lt_bg(ImVec4(0.45f, 0.28f, 0.08f, 1.0f)));
        ImGui::PushStyleColor(ImGuiCol_Button,         lt_bg(ImVec4(0.42f, 0.25f, 0.06f, 1.0f)));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,  lt_bg(ImVec4(0.54f, 0.33f, 0.09f, 1.0f)));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,   lt_bg(ImVec4(0.36f, 0.21f, 0.05f, 1.0f)));
        ImGui::PushStyleColor(ImGuiCol_Border,         lt_bd(ImVec4(0.95f, 0.64f, 0.14f, 0.95f)));
    }
    ImGui::SetNextItemWidth(disk_combo_w);
    ImGui::SetNextWindowSizeConstraints(ImVec2(disk_combo_w, 0.0f), ImVec2(std::max(disk_combo_w, 640.0f), 360.0f));
    const char* empty_or_none = cur ? "" : "Nenhum disco detectado";
    bool combo_open = ImGui::BeginCombo("##DiskSelector", empty_or_none);
    if (combo_open) {
        ImDrawList* pop_dl = ImGui::GetWindowDrawList();
        const float item_h = 22.0f;
        for (int i = 0; i < static_cast<int>(disks.size()); ++i) {
            bool sel = (i == selected_disk_idx);
            const auto& d = disks[i];
            char sid[32];
            snprintf(sid, sizeof(sid), "##disk_opt_%d", i);
            ImVec2 rp0 = ImGui::GetCursorScreenPos();
            float rw = ImGui::GetContentRegionAvail().x;
            if (!d.is_ssd_likely) {
                ImGui::PushStyleColor(ImGuiCol_Header,        lt_bg(ImVec4(0.40f, 0.24f, 0.06f, 0.85f)));
                ImGui::PushStyleColor(ImGuiCol_HeaderHovered, lt_bg(ImVec4(0.48f, 0.29f, 0.08f, 0.95f)));
                ImGui::PushStyleColor(ImGuiCol_HeaderActive,  lt_bg(ImVec4(0.54f, 0.33f, 0.10f, 1.00f)));
            }
            if (ImGui::Selectable(sid, sel, 0, ImVec2(0.0f, item_h))) {
                if (i != selected_disk_idx) act.select_disk_idx = i;
            }
            if (!d.is_ssd_likely) {
                ImGui::PopStyleColor(3);
            }
            if (sel) ImGui::SetItemDefaultFocus();

            ImVec2 rp1(rp0.x + rw, rp0.y + item_h);
            draw_disk_entry_with_pills(pop_dl, rp0, rp1, d, small_font, rp1.x - 4.0f, !d.is_ssd_likely);
        }
        ImGui::EndCombo();
    } else if (is_hd_selected && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Disco mecânico (HD) selecionado.\nO MonkeyDisk é otimizado para SSDs SATA/NVMe; para HDs mecânicos recomenda-se ferramentas dedicadas a discos mecânicos.");
    }
    if (is_hd_selected) {
        ImGui::PopStyleColor(7);
    }
    ImGui::EndDisabled();

    // Draw custom pills + label onto the closed combo preview box (always visible on the top bar)
    if (cur) {
        const float arrow_reserve = sq_btn + 3.0f;
        draw_disk_entry_with_pills(bar_dl, combo_p0, combo_p1, *cur, small_font,
                                   combo_p1.x - arrow_reserve, is_hd_selected);
        if (is_hd_selected) {
            bar_dl->AddRect(combo_p0, combo_p1, lt_bd(IM_COL32(242, 162, 34, 235)),
                            ImGui::GetStyle().FrameRounding, 0, 1.25f);
        }
    }

    // Neutral panel-style button palette (matching standard panel buttons)
    const ImVec4* style_cols = ImGui::GetStyle().Colors;
    SquarePillStyle neutral_st{
        style_cols[ImGuiCol_Button],
        style_cols[ImGuiCol_ButtonHovered],
        style_cols[ImGuiCol_Border],
        is_light() ? ImVec4(0.200f, 0.255f, 0.333f, 1.0f) : ThemeColors::text_primary, // #334155 in Light Mode
        1.0f
    };

    // 1. Square Refresh button
    ImGui::SameLine(0, 5.0f);
    ImGui::SetCursorPosY(row1_y);
    if (render_square_icon_pill("##RefreshDisksPill", sq_btn, !is_running, neutral_st,
                                "Atualizar lista de discos (Hot-plug) sem fechar o programa.",
                                icons.uv_refresh_min, icons.uv_refresh_max)) {
        act.refresh_disks = true;
    }

    // 2. Square Settings button (right next to Refresh, same neutral panel aesthetic)
    ImGui::SameLine(0, 5.0f);
    ImGui::SetCursorPosY(row1_y);
    if (render_square_icon_pill("##SettingsPill", sq_btn, true, neutral_st,
                                "Configurações",
                                icons.uv_settings_min, icons.uv_settings_max)) {
        act.open_settings_modal = true;
    }

    // Always-visible right-aligned pair: [Shield (Modo Seguro)] [Open Padlock (Liberar Bancada)]
    ImGui::SameLine(0, 6.0f);
    ImGui::SetCursorPosY(row1_y);
    float avail_r1 = ImGui::GetContentRegionAvail().x;
    if (avail_r1 > right_pair_w) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail_r1 - right_pair_w));
    }

    const bool is_protected = (cur && cur->is_permanently_protected());
    const bool safe_active  = !is_bench_unlocked;

    // 0. Theme toggle pill (Light/Dark), immediately left of the Shield
    {
        const bool light_now = is_light();
        if (render_theme_pill("##ThemeTogglePill", sq_btn, neutral_st, light_now,
                              light_now ? "Modo Claro ativo\nClique para alternar para o Modo Escuro"
                                        : "Modo Escuro ativo\nClique para alternar para o Modo Claro")) {
            act.toggle_theme = true;
        }
        ImGui::SameLine(0, 5.0f);
        ImGui::SetCursorPosY(row1_y);
    }

    // 1. Shield pill (Modo Seguro — vivid green when active, vivid red when inactive / Bench Mode open)
    {
        SquarePillStyle shield_st = safe_active
            ? SquarePillStyle{
                lt_bg(ImVec4(0.08f, 0.34f, 0.21f, 1.0f)),
                lt_bg(ImVec4(0.10f, 0.40f, 0.25f, 1.0f)),
                lt_bd(ImVec4(0.18f, 0.80f, 0.44f, 0.95f)),
                lt_fg(ImVec4(0.46f, 0.98f, 0.68f, 1.0f))
              }
            : SquarePillStyle{
                lt_bg(ImVec4(0.52f, 0.12f, 0.14f, 1.0f)),
                lt_bg(ImVec4(0.68f, 0.17f, 0.19f, 1.0f)),
                lt_bd(ImVec4(0.96f, 0.32f, 0.34f, 0.98f)),
                lt_fg(ImVec4(1.00f, 0.78f, 0.78f, 1.0f))
              };

        const char* shield_tip = is_protected
            ? "Modo Seguro: ATIVO (Bloqueio Permanente)\nEste disco abriga o Windows (SO), o WinPE (X:) ou o pendrive do MonkeyDisk.\nEscrita destrutiva e formatação são permanentemente bloqueadas."
            : (safe_active
                ? "Modo Seguro: ATIVO (Somente Leitura)\nOs dados do cliente estão protegidos: testes destrutivos e formatação estão travados."
                : "Modo Seguro: INATIVO (Modo Bancada aberto neste SSD)\nATENÇÃO: escrita destrutiva e formatação estão liberadas.\nClique aqui para reativar o Modo Seguro.");

        // Clicking when inactive re-engages Safe Mode (unless a test is running)
        bool shield_clickable = (!safe_active && !is_running);
        ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImVec2 p1(p0.x + sq_btn, p0.y + sq_btn);
        bool clicked = shield_clickable ? ImGui::InvisibleButton("##SafeShieldPill", ImVec2(sq_btn, sq_btn))
                                        : (ImGui::Dummy(ImVec2(sq_btn, sq_btn)), false);
        bool hovered = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec4 bg = (shield_clickable && hovered) ? shield_st.bg_hover : shield_st.bg;
        dl->AddRectFilled(p0, p1, col_u32(bg), 4.5f);
        dl->AddRect(p0, p1, col_u32(shield_st.border), 4.5f, 0, 1.25f);
        draw_atlas_icon(dl, p0, sq_btn, sq_btn, icons.uv_shield_min, icons.uv_shield_max, col_u32(shield_st.icon));
        if (hovered) ImGui::SetTooltip("%s", shield_tip);
        if (clicked) act.relock_safe_mode = true;
    }

    // 2. Padlock pill (Liberar Modo Bancada — 🔒 blocked, 🔐 available, 🔓 unlocked)
    ImGui::SameLine(0, 5.0f);
    ImGui::SetCursorPosY(row1_y);
    {
        const bool can_unlock = (cur != nullptr && !is_protected && !is_running);

        SquarePillStyle lock_st;
        if (is_bench_unlocked) {
            // 🔓 Liberado: vermelho vivo (no Modo Claro usa preenchimento/borda pastel via lt_bg/lt_bd
            // igual ao escudo vermelho ao lado, mantendo tint branco para o ícone RGBA32 completo)
            lock_st = SquarePillStyle{
                lt_bg(ImVec4(0.58f, 0.13f, 0.14f, 1.0f)),
                lt_bg(ImVec4(0.72f, 0.18f, 0.19f, 1.0f)),
                lt_bd(ImVec4(0.96f, 0.34f, 0.34f, 0.95f)),
                ImVec4(1.00f, 1.00f, 1.00f, 1.0f),
                is_light() ? 1.25f : 1.15f
            };
        } else if (can_unlock) {
            // 🔐 Disponível para ativação: destaque âmbar/laranja (no Modo Claro usa preenchimento
            // laranja pastel claro harmonizado com o fundo branco + borda laranja viva, mantendo
            // tint branco (1,1,1,1) para preservar as cores vivas do ícone RGBA32 completo)
            lock_st = is_light()
                ? SquarePillStyle{
                    ImVec4(0.980f, 0.855f, 0.710f, 1.0f), // #FADAB5 pastel orange fill
                    ImVec4(0.965f, 0.788f, 0.588f, 1.0f), // #F6C996 pastel orange hover
                    ImVec4(0.851f, 0.467f, 0.024f, 1.0f), // #D97706 vivid orange border
                    ImVec4(1.000f, 1.000f, 1.000f, 1.0f), // no tint (preserve full-color RGBA32)
                    1.25f
                }
                : SquarePillStyle{
                    ImVec4(0.46f, 0.23f, 0.07f, 1.0f),
                    ImVec4(0.62f, 0.31f, 0.10f, 1.0f),
                    ImVec4(0.95f, 0.58f, 0.14f, 0.95f),
                    ImVec4(1.00f, 1.00f, 1.00f, 1.0f),
                    1.15f
                };
        } else {
            // 🔒 Bloqueado: cinza neutro apagado (Light Mode: #F8FAFC bg, #CBD5E1 border, #334155 icon)
            lock_st = is_light()
                ? SquarePillStyle{
                    ImVec4(0.973f, 0.980f, 0.988f, 1.0f), // #F8FAFC
                    ImVec4(0.973f, 0.980f, 0.988f, 1.0f), // #F8FAFC
                    ImVec4(0.796f, 0.835f, 0.882f, 1.0f), // #CBD5E1
                    ImVec4(0.200f, 0.255f, 0.333f, 1.0f), // #334155
                    1.0f
                }
                : SquarePillStyle{
                    ImVec4(0.15f, 0.18f, 0.24f, 1.0f),
                    ImVec4(0.15f, 0.18f, 0.24f, 1.0f),
                    ImVec4(0.32f, 0.38f, 0.48f, 0.85f),
                    ImVec4(0.92f, 0.92f, 0.92f, 1.0f),
                    1.0f
                };
        }

        ImVec2 lock_uv0 = icons.uv_lock_closed_min; // 🔒 Bloqueado
        ImVec2 lock_uv1 = icons.uv_lock_closed_max;
        if (is_bench_unlocked) {
            lock_uv0 = icons.uv_lock_open_min;      // 🔓 Liberado
            lock_uv1 = icons.uv_lock_open_max;
        } else if (can_unlock) {
            lock_uv0 = icons.uv_lock_key_min;       // 🔐 Disponível para ativação
            lock_uv1 = icons.uv_lock_key_max;
        }

        const char* lock_tip = nullptr;
        if (!cur) {
            lock_tip = "Liberar Modo Bancada (Bloqueado)\nNenhum disco selecionado.";
        } else if (is_protected) {
            lock_tip = "Liberar Modo Bancada (Bloqueado)\nProibido permanentemente em disco do SO, WinPE (X:) ou pendrive do MonkeyDisk.";
        } else if (is_running) {
            lock_tip = "Liberar Modo Bancada (Indisponível)\nPare o teste em andamento para alterar o modo de segurança.";
        } else if (is_bench_unlocked) {
            lock_tip = "Modo Bancada LIBERADO (Testes Destrutivos Ativos)\nLimpeza/formatação e testes de escrita estão liberados neste SSD.\nClique para travar de volta no Modo Seguro.";
        } else {
            lock_tip = "Liberar Modo Bancada / Formatar...\nPermite limpar partições e liberar testes destrutivos (Escrita + Integridade + SLC)\nmediante digitação de código aleatório de confirmação.";
        }

        if (render_square_icon_pill("##BenchUnlockPill", sq_btn, can_unlock, lock_st, lock_tip,
                                    lock_uv0, lock_uv1)) {
            if (is_bench_unlocked) act.relock_safe_mode = true;
            else act.open_unlock_modal = true;
        }
    }

    // --- Row 2: Test Mode + Block + QD + Always-Visible [Play] [Pause] [Stop] Icon Pills ---
    const float row2_y    = ImGui::GetCursorPosY();
    const float blk_w     = 80.0f;
    const float qd_w      = 54.0f;
    const float t_pill_w  = 30.0f;
    const float t_group_w = t_pill_w * 3.0f + 10.0f; // 3 pills + 2x5px gaps = 100px
    const float fixed_r2  = blk_w + qd_w + t_group_w + 104.0f;
    float mode_combo_w    = std::clamp(full_w - fixed_r2, 180.0f, 360.0f);

    auto test_mode_tip = [&](TestMode m, bool no_vol, bool bench_locked) -> std::string {
        switch (m) {
            case TestMode::SequentialRead:
                return "Leitura Sequencial com Filtro TRIM (padrão · 100% Somente Leitura)\n"
                       "Varre o SSD do início ao fim detectando blocos lentos, picos de latência e quedas de velocidade.\n"
                       "Filtra blocos zerados/TRIM para não mascarar a análise real.\n"
                       "Recomendado: Bloco 128 KB (padrão) · QD 1.";
            case TestMode::RandomReadFTL:
                return "Leitura Aleatória / FTL (100% Somente Leitura)\n"
                       "Lê blocos espaçados em áreas com dados reais para estressar a tabela FTL\n"
                       "e revelar engasgos que raramente aparecem em leitura sequencial pura.\n"
                       "Recomendado: Bloco 4 KB ou 64 KB · QD 1 a 4.";
            case TestMode::SafeMixedTempFile:
                if (no_vol) {
                    return "Teste Misto Seguro (Indisponível neste disco)\n"
                           "Requer uma partição montada com espaço livre (ex.: C:, D:) para criar\n"
                           "um arquivo temporário sem tocar nos dados do cliente.";
                }
                return "Teste Misto Seguro (Leitura + Escrita em Arquivo Temporário)\n"
                       "Cria um arquivo temporário no espaço livre da partição montada para simular\n"
                       "uso real (leitura + escrita leve) preservando intactos os arquivos existentes.\n"
                       "Recomendado: Bloco 64 KB ou 128 KB · QD 1 a 4.";
            case TestMode::FullBenchCycle: {
                std::string t =
                    "Ciclo Completo de Bancada (DESTRUTIVO: apaga todos os dados)\n"
                    "Grava padrão não-compressível em toda a superfície, lê de volta validando\n"
                    "integridade byte a byte (pega SSDs falsos/corrompidos) e aplica TRIM ao final.\n"
                    "Recomendado: Bloco 128 KB a 512 KB · QD 1 a 4.";
                if (bench_locked) {
                    t += "\n\nTravado no Modo Seguro — libere no botão de cadeado no canto superior direito.";
                }
                return t;
            }
            case TestMode::SlcTransitionWrite: {
                std::string t =
                    "Transição Cache SLC → NAND Nativa (DESTRUTIVO: apaga todos os dados)\n"
                    "Escrita contínua para esgotar o cache pseudo-SLC e medir a velocidade real\n"
                    "da NAND TLC/QLC nativa (expondo quedas bruscas em SSDs de entrada ou desgastados).\n"
                    "Recomendado: Bloco 1 MB · QD 1 a 4.";
                if (bench_locked) {
                    t += "\n\nTravado no Modo Seguro — libere no botão de cadeado no canto superior direito.";
                }
                return t;
            }
            default:
                return test_mode_label(m);
        }
    };

    const bool cur_mode_destructive = is_destructive_mode(config.mode);
    ImVec2 mode_p0 = ImGui::GetCursorScreenPos();
    ImVec2 mode_p1(mode_p0.x + mode_combo_w, mode_p0.y + sq_btn);

    ImGui::BeginDisabled(is_running);
    if (cur_mode_destructive) {
        ImGui::PushStyleColor(ImGuiCol_Border, lt_bd(ImVec4(0.92f, 0.30f, 0.32f, 0.90f)));
    }
    ImGui::SetNextItemWidth(mode_combo_w);
    ImGui::SetNextWindowSizeConstraints(ImVec2(std::max(mode_combo_w, 330.0f), 0.0f), ImVec2(480.0f, 300.0f));
    bool mode_open = ImGui::BeginCombo("##TestModeCombo", "");
    if (mode_open) {
        const TestMode safe_modes[] = {
            TestMode::SequentialRead,
            TestMode::RandomReadFTL,
            TestMode::SafeMixedTempFile
        };
        ImGui::TextColored(ThemeColors::accent_green, "  Modo Seguro (Dados Preservados)");
        ImGui::Separator();
        for (TestMode m : safe_modes) {
            bool no_vol = (m == TestMode::SafeMixedTempFile && (!cur || cur->volumes.empty()));
            if (no_vol) ImGui::BeginDisabled();
            const char* item_lbl = (m == TestMode::SequentialRead)
                ? "Leitura Sequencial (Filtro TRIM · padrão)"
                : test_mode_label(m);
            if (ImGui::Selectable(item_lbl, config.mode == m)) config.mode = m;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                std::string tip = test_mode_tip(m, no_vol, !is_bench_unlocked);
                ImGui::SetTooltip("%s", tip.c_str());
            }
            if (no_vol) ImGui::EndDisabled();
        }
        ImGui::Spacing();
        ImGui::TextColored(ThemeColors::accent_red, "  Modo Bancada (Destrutivo)");
        ImGui::Separator();
        const TestMode bench_modes[] = {
            TestMode::FullBenchCycle,
            TestMode::SlcTransitionWrite
        };
        for (TestMode m : bench_modes) {
            bool locked = !is_bench_unlocked;
            if (locked) ImGui::BeginDisabled();
            if (ImGui::Selectable(test_mode_label(m), config.mode == m)) config.mode = m;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                std::string tip = test_mode_tip(m, false, locked);
                ImGui::SetTooltip("%s", tip.c_str());
            }
            if (locked) ImGui::EndDisabled();
        }
        ImGui::EndCombo();
    } else if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        bool no_vol = (config.mode == TestMode::SafeMixedTempFile && (!cur || cur->volumes.empty()));
        std::string tip = test_mode_tip(config.mode, no_vol, !is_bench_unlocked);
        ImGui::SetTooltip("%s", tip.c_str());
    }
    if (cur_mode_destructive) {
        ImGui::PopStyleColor(1);
    }

    // Draw [Seguro]/[Bancada] pill + clean mode label onto the closed mode combo box
    {
        const float sm_sz  = small_font ? small_font->FontSize : ImGui::GetFontSize();
        ImFont* pfont      = small_font ? small_font : ImGui::GetFont();
        const float pill_h = 16.5f;
        const float pill_y = std::floor(mode_p0.y + (sq_btn - pill_h) * 0.5f);
        const float clip_r = mode_p1.x - (sq_btn + 3.0f);

        bar_dl->PushClipRect(mode_p0, ImVec2(clip_r, mode_p1.y), true);
        float mx = mode_p0.x + 6.0f;
        if (cur_mode_destructive) {
            mx += draw_combo_pill(bar_dl, pfont, sm_sz, ImVec2(mx, pill_y), "Bancada",
                                  lt_bg(ImVec4(0.46f, 0.11f, 0.13f, 1.0f)),
                                  lt_bd(ImVec4(0.94f, 0.30f, 0.32f, 0.95f)),
                                  lt_fg(ImVec4(1.00f, 0.80f, 0.80f, 1.0f)), 4.5f, pill_h);
        } else {
            mx += draw_combo_pill(bar_dl, pfont, sm_sz, ImVec2(mx, pill_y), "Seguro",
                                  lt_bg(ImVec4(0.08f, 0.28f, 0.18f, 1.0f)),
                                  lt_bd(ImVec4(0.18f, 0.74f, 0.40f, 0.92f)),
                                  lt_fg(ImVec4(0.56f, 0.96f, 0.72f, 1.0f)), 4.5f, pill_h);
        }
        mx += 6.0f;

        const char* cur_lbl = test_mode_label(config.mode);
        ImFont* mf = ImGui::GetFont();
        float msz  = ImGui::GetFontSize();
        ImVec2 lsz = mf->CalcTextSizeA(msz, FLT_MAX, 0.0f, cur_lbl);
        bar_dl->AddText(mf, msz,
                        ImVec2(std::floor(mx), std::floor(mode_p0.y + (sq_btn - lsz.y) * 0.5f)),
                        col_u32(ThemeColors::text_primary, is_running ? 0.60f : 1.0f),
                        cur_lbl);
        bar_dl->PopClipRect();
    }

    ImGui::SameLine(0, 8);
    ImGui::Text("Bloco:");
    ImGui::SameLine(0, 4);
    ImGui::SetNextItemWidth(blk_w);
    ImGui::SetNextWindowSizeConstraints(ImVec2(145.0f, 0.0f), ImVec2(220.0f, 260.0f));
    const uint32_t block_opts[] = { 4, 64, 128, 256, 512, 1024 };
    char blk_preview[24];
    if (config.block_size_kb >= 1024) snprintf(blk_preview, sizeof(blk_preview), "1 MB");
    else snprintf(blk_preview, sizeof(blk_preview), "%u KB", config.block_size_kb);
    if (ImGui::BeginCombo("##BlockKB", blk_preview)) {
        auto block_tip = [](uint32_t kb) -> const char* {
            switch (kb) {
                case 4:
                    return "4 KB — Acesso aleatório fino / FTL / Sistema Operacional\n"
                           "Ideal para reproduzir travamentos reais do Windows (arquivos pequenos)\n"
                           "e expor lentidão em SSDs DRAM-less ou com FTL degradada.";
                case 64:
                    return "64 KB — Diagnóstico detalhado em SSDs SATA\n"
                           "Alta sensibilidade para detectar engasgos pontuais de leitura\n"
                           "mantendo boa velocidade de varredura em SSDs SATA.";
                case 128:
                    return "128 KB (padrão) — Equilíbrio ideal para diagnóstico geral (SATA e NVMe)\n"
                           "Melhor relação entre velocidade de varredura e precisão para\n"
                           "detectar picos de latência e blocos lentos.";
                case 256:
                    return "256 KB — Varredura rápida em SSDs NVMe\n"
                           "Acelera a leitura completa em SSDs de maior capacidade\n"
                           "mantendo boa sensibilidade a regiões degradadas.";
                case 512:
                    return "512 KB — Leitura sequencial de alta taxa (NVMe 1 TB+)\n"
                           "Indicado para avaliar velocidade sustentada e estabilidade\n"
                           "na leitura de arquivos grandes.";
                case 1024:
                    return "1 MB — Velocidade máxima sequencial / Cache SLC\n"
                           "Ideal para medir o pico real de banda (MB/s) e testar\n"
                           "transição de Cache SLC → NAND nativa.";
                default:
                    return "Tamanho do bloco por comando de leitura/escrita.";
            }
        };
        for (uint32_t kb : block_opts) {
            char opt[32];
            if (kb >= 1024) snprintf(opt, sizeof(opt), "1 MB");
            else if (kb == 128) snprintf(opt, sizeof(opt), "128 KB (padrão)");
            else snprintf(opt, sizeof(opt), "%u KB", kb);
            if (ImGui::Selectable(opt, config.block_size_kb == kb)) config.block_size_kb = kb;
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", block_tip(kb));
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Tamanho do bloco por comando (padrão: 128 KB).\nPasse o mouse sobre cada opção para ver o cenário recomendado.");

    ImGui::SameLine(0, 8);
    ImGui::Text("QD:");
    ImGui::SameLine(0, 4);
    ImGui::SetNextItemWidth(qd_w);
    const uint32_t qd_opts[] = { 1, 2, 4, 8, 16 };
    char qd_prev[16];
    snprintf(qd_prev, sizeof(qd_prev), "%u", config.queue_depth);
    if (ImGui::BeginCombo("##QueueDepth", qd_prev)) {
        for (uint32_t q : qd_opts) {
            char opt[16];
            snprintf(opt, sizeof(opt), "QD %u", q);
            if (ImGui::Selectable(opt, config.queue_depth == q)) config.queue_depth = q;
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Fila de comandos: QD 1 para latência pura/engasgos; QD 4–16 para paralelismo NVMe.");
    }
    ImGui::EndDisabled();

    // Always-visible side-by-side transport pills: [Play] [Pause] [Stop]
    const bool can_play  = (cur != nullptr) && (!is_running || is_paused);
    const bool can_pause = is_running && !is_paused;
    const bool can_stop  = is_running;
    const bool destructive_play = (!is_running && is_destructive_mode(config.mode));

    const TransportPillPalette play_green_pal{
        lt_bg(ImVec4(0.08f, 0.34f, 0.21f, 1.0f)), lt_bd(ImVec4(0.18f, 0.80f, 0.44f, 1.0f)), lt_fg(ImVec4(0.52f, 0.98f, 0.72f, 1.0f)),
        lt_bg(ImVec4(0.12f, 0.46f, 0.28f, 1.0f)), lt_bd(ImVec4(0.30f, 0.92f, 0.56f, 1.0f)), lt_fg(ImVec4(0.76f, 1.00f, 0.86f, 1.0f)),
        lt_bg(ImVec4(0.09f, 0.16f, 0.14f, 1.0f)), lt_bd(ImVec4(0.17f, 0.32f, 0.25f, 0.9f)), lt_fg(ImVec4(0.32f, 0.48f, 0.40f, 0.9f))
    };
    const TransportPillPalette play_red_pal{
        lt_bg(ImVec4(0.52f, 0.12f, 0.14f, 1.0f)), lt_bd(ImVec4(0.96f, 0.32f, 0.34f, 1.0f)), lt_fg(ImVec4(1.00f, 0.78f, 0.78f, 1.0f)),
        lt_bg(ImVec4(0.68f, 0.17f, 0.19f, 1.0f)), lt_bd(ImVec4(1.00f, 0.46f, 0.48f, 1.0f)), lt_fg(ImVec4(1.00f, 0.90f, 0.90f, 1.0f)),
        lt_bg(ImVec4(0.19f, 0.11f, 0.13f, 1.0f)), lt_bd(ImVec4(0.38f, 0.20f, 0.22f, 0.9f)), lt_fg(ImVec4(0.50f, 0.32f, 0.34f, 0.9f))
    };
    const TransportPillPalette pause_amber_pal{
        lt_bg(ImVec4(0.42f, 0.24f, 0.06f, 1.0f)), lt_bd(ImVec4(0.95f, 0.62f, 0.12f, 1.0f)), lt_fg(ImVec4(1.00f, 0.86f, 0.48f, 1.0f)),
        lt_bg(ImVec4(0.56f, 0.33f, 0.08f, 1.0f)), lt_bd(ImVec4(1.00f, 0.76f, 0.24f, 1.0f)), lt_fg(ImVec4(1.00f, 0.94f, 0.72f, 1.0f)),
        lt_bg(ImVec4(0.18f, 0.14f, 0.10f, 1.0f)), lt_bd(ImVec4(0.36f, 0.27f, 0.16f, 0.9f)), lt_fg(ImVec4(0.48f, 0.40f, 0.28f, 0.9f))
    };
    const TransportPillPalette stop_red_pal{
        lt_bg(ImVec4(0.46f, 0.11f, 0.13f, 1.0f)), lt_bd(ImVec4(0.94f, 0.28f, 0.30f, 1.0f)), lt_fg(ImVec4(1.00f, 0.72f, 0.72f, 1.0f)),
        lt_bg(ImVec4(0.62f, 0.15f, 0.18f, 1.0f)), lt_bd(ImVec4(1.00f, 0.44f, 0.45f, 1.0f)), lt_fg(ImVec4(1.00f, 0.88f, 0.88f, 1.0f)),
        lt_bg(ImVec4(0.19f, 0.11f, 0.13f, 1.0f)), lt_bd(ImVec4(0.38f, 0.20f, 0.22f, 0.9f)), lt_fg(ImVec4(0.50f, 0.32f, 0.34f, 0.9f))
    };

    ImGui::SameLine(0, 10.0f);
    ImGui::SetCursorPosY(row2_y);
    const char* play_tip = is_paused ? "Continuar teste" : (destructive_play ? "Iniciar teste destrutivo (Modo Bancada)" : "Iniciar teste");
    if (render_transport_pill("##PlayPill", t_pill_w, sq_btn, can_play,
                              destructive_play ? play_red_pal : play_green_pal,
                              play_tip, icons.uv_play_min, icons.uv_play_max)) {
        if (is_paused) act.resume_test = true;
        else act.start_test = true;
    }

    ImGui::SameLine(0, 5.0f);
    ImGui::SetCursorPosY(row2_y);
    if (render_transport_pill("##PausePill", t_pill_w, sq_btn, can_pause,
                              pause_amber_pal, "Pausar teste",
                              icons.uv_pause_min, icons.uv_pause_max)) {
        act.pause_test = true;
    }

    ImGui::SameLine(0, 5.0f);
    ImGui::SetCursorPosY(row2_y);
    if (render_transport_pill("##StopPill", t_pill_w, sq_btn, can_stop,
                              stop_red_pal, "Parar teste",
                              icons.uv_stop_min, icons.uv_stop_max)) {
        act.stop_test = true;
    }

    ImGui::EndChild();
    return act;
}

} // namespace md::ui
