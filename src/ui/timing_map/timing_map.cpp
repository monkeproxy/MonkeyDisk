#include "ui/timing_map/timing_map.h"
#include "ui/theme.h"
#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace md::ui {

namespace {

void pct_to_lba_range(const MetricsSummary& sum, double p0, double p1, uint64_t& out_s, uint64_t& out_e) {
    if (p0 > p1) std::swap(p0, p1);
    p0 = std::clamp(p0, 0.0, 100.0);
    p1 = std::clamp(p1, 0.0, 100.0);
    if (p1 - p0 < 0.05) {
        double c = 0.5 * (p0 + p1);
        p0 = std::max(0.0, c - 1.0);
        p1 = std::min(100.0, c + 1.0);
    }
    uint64_t total = std::max<uint64_t>(1, sum.disk_total_lbas);
    out_s = static_cast<uint64_t>((p0 / 100.0) * static_cast<double>(total));
    out_e = static_cast<uint64_t>((p1 / 100.0) * static_cast<double>(total));
    if (out_e <= out_s) out_e = std::min(total, out_s + 2048);
}

std::string format_count(uint64_t n) {
    char buf[24];
    if (n >= 1000000ULL) {
        snprintf(buf, sizeof(buf), "%.1fM", static_cast<double>(n) / 1000000.0);
    } else if (n >= 10000ULL) {
        snprintf(buf, sizeof(buf), "%.1fk", static_cast<double>(n) / 1000.0);
    } else {
        snprintf(buf, sizeof(buf), "%llu", static_cast<unsigned long long>(n));
    }
    return buf;
}

ImU32 vec4_u32(const ImVec4& c) {
    return IM_COL32(
        static_cast<int>(std::clamp(c.x, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.y, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.z, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.w, 0.0f, 1.0f) * 255.0f)
    );
}

struct PillColors {
    ImVec4 bg;
    ImVec4 border;
    ImVec4 text;
};

PillColors bucket_pill_colors(LatencyBucket b) {
    switch (b) {
        case LatencyBucket::Optimal:
            return { lt_bg(ImVec4(0.04f, 0.22f, 0.11f, 1.0f)), lt_bd(ImVec4(0.06f, 0.56f, 0.26f, 0.90f)), lt_fg(ImVec4(0.32f, 0.88f, 0.52f, 1.0f)) };
        case LatencyBucket::Good:
            return { lt_bg(ImVec4(0.14f, 0.34f, 0.10f, 1.0f)), lt_bd(ImVec4(0.45f, 0.91f, 0.36f, 0.92f)), lt_fg(ImVec4(0.72f, 1.00f, 0.58f, 1.0f)) };
        case LatencyBucket::MildDelay:
            return { lt_bg(ImVec4(0.32f, 0.26f, 0.04f, 1.0f)), lt_bd(ImVec4(0.95f, 0.78f, 0.10f, 0.90f)), lt_fg(ImVec4(1.00f, 0.92f, 0.45f, 1.0f)) };
        case LatencyBucket::ModerateDelay:
            return { lt_bg(ImVec4(0.34f, 0.17f, 0.04f, 1.0f)), lt_bd(ImVec4(0.96f, 0.46f, 0.10f, 0.90f)), lt_fg(ImVec4(1.00f, 0.72f, 0.42f, 1.0f)) };
        case LatencyBucket::SevereSlowdown:
            return { lt_bg(ImVec4(0.21f, 0.11f, 0.33f, 1.0f)), lt_bd(ImVec4(0.66f, 0.33f, 0.97f, 0.90f)), lt_fg(ImVec4(0.81f, 0.60f, 1.00f, 1.0f)) };
        case LatencyBucket::Error:
            return { lt_bg(ImVec4(0.36f, 0.11f, 0.12f, 1.0f)), lt_bd(ImVec4(0.94f, 0.27f, 0.27f, 0.92f)), lt_fg(ImVec4(1.00f, 0.58f, 0.58f, 1.0f)) };
        case LatencyBucket::ZeroedTrim:
        default:
            return { lt_bg(ImVec4(0.13f, 0.20f, 0.29f, 1.0f)), lt_bd(ImVec4(0.34f, 0.52f, 0.70f, 0.90f)), lt_fg(ImVec4(0.66f, 0.82f, 0.96f, 1.0f)) };
    }
}

void draw_legend_pill(const char* text,
                      LatencyBucket b,
                      float pad_x,
                      float pill_h,
                      const char* tooltip) {
    PillColors pc = bucket_pill_colors(b);
    ImVec2 tsz = ImGui::CalcTextSize(text);
    float w = tsz.x + pad_x * 2.0f;
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + w, p0.y + pill_h);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, vec4_u32(pc.bg), 4.0f);
    dl->AddRect(p0, p1, vec4_u32(pc.border), 4.0f, 0, 1.0f);
    float ty = p0.y + (pill_h - tsz.y) * 0.5f;
    dl->AddText(ImVec2(p0.x + pad_x, ty), vec4_u32(pc.text), text);
    ImGui::Dummy(ImVec2(w, pill_h));
    if (tooltip && tooltip[0] && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tooltip);
    }
}

} // namespace

RetestRequest render_timing_map(const MetricsSnapshot& snap,
                                const LatencyThresholds& thresholds,
                                TimingMapState& st,
                                RangeSelection& sel,
                                const ChartFonts& fonts,
                                bool is_running) {
    RetestRequest req;
    const auto& sum = snap.summary;
    const bool is_live = (st.view_mode == ChartViewMode::Live);
    const auto& active_cells = (is_live && !snap.stream_cells.empty()) ? snap.stream_cells : snap.map_cells;

    ImGui::BeginChild("##TimingMapPanel", ImVec2(0, 0), true, ImGuiWindowFlags_NoScrollbar);

    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool compact  = (avail_w < 720.0f);

    // Count buckets: in Live mode, include scrolled-off archived blocks + currently visible tested blocks!
    std::array<uint64_t, 8> counts{};
    if (is_live) {
        counts = snap.stream_archived_counts;
    }
    for (const auto& cell : active_cells) {
        LatencyBucket b = MetricsStore::classify_cell(cell, thresholds);
        counts[static_cast<size_t>(b)]++;
    }

    // --- Header Row: TIMING MAP + [Tempo Real <-> Geral] toggle + 7 color-coded metric pills ---
    const float pill_h = 20.0f;
    const float pad_x  = compact ? 3.5f : 5.5f;
    const float gap_x  = compact ? 2.5f : 4.5f;

    {
        float title_y_off = std::max(0.0f, (pill_h - ImGui::GetTextLineHeight()) * 0.5f);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + title_y_off);
        if (fonts.med_bold) ImGui::PushFont(fonts.med_bold);
        ImGui::TextColored(ThemeColors::accent_cyan, "TIMING MAP");
        if (fonts.med_bold) ImGui::PopFont();
    }

    // Single unified toggle button: Tempo Real (DiskAnalyzer-style sliding flow) <-> Geral (0-100%)
    ImGui::SameLine(0, compact ? 5.0f : 8.0f);
    {
        ImFont* btn_font = (compact && fonts.small_thin) ? fonts.small_thin : fonts.regular;
        if (btn_font) ImGui::PushFont(btn_font);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(compact ? 4.0f : 6.0f, 2.0f));
        ImGui::PushStyleColor(ImGuiCol_Button,        is_live ? lt_bg(ImVec4(0.14f, 0.44f, 0.66f, 1.0f)) : lt_bg(ImVec4(0.16f, 0.36f, 0.46f, 1.0f)));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, is_live ? lt_bg(ImVec4(0.18f, 0.52f, 0.78f, 1.0f)) : lt_bg(ImVec4(0.22f, 0.46f, 0.58f, 1.0f)));
        const char* mode_lbl = is_live ? "Tempo Real##TMMode" : "Geral##TMMode";
        const float mode_w   = compact ? 70.0f : 84.0f;
        if (ImGui::Button(mode_lbl, ImVec2(mode_w, pill_h))) {
            st.view_mode = is_live ? ChartViewMode::General : ChartViewMode::Live;
        }
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar();
        if (btn_font) ImGui::PopFont();

        if (ImGui::IsItemHovered()) {
            if (is_live) {
                ImGui::SetTooltip("Modo Tempo Real (fluxo contínuo): cada bloquinho = %s.\nDesliza meia tela automaticamente ao chegar no fim.\nClique para alternar para visão Geral (0%% -> 100%%).",
                                  format_bytes(sum.stream_block_bytes).c_str());
            } else {
                ImGui::SetTooltip("%s", "Modo Geral (0% -> 100% do SSD inteiro em 1.760 blocos).\nClique para voltar ao modo Tempo Real (fluxo contínuo).");
            }
        }
    }

    struct PillItem {
        LatencyBucket bucket;
        char text[28];
        char tip[140];
    };

    double zero_pct = (sum.total_cmds > 0)
        ? (100.0 * static_cast<double>(sum.zeroed_cmds) / static_cast<double>(sum.total_cmds))
        : 0.0;
    double real_pct = (sum.total_cmds > 0) ? (100.0 - zero_pct) : 0.0;

    auto make_pill = [&](PillItem& it, LatencyBucket b, const char* prefix, const char* desc) {
        uint64_t cnt = counts[static_cast<size_t>(b)];
        it.bucket = b;
        snprintf(it.text, sizeof(it.text), "%s(%s)", prefix, format_count(cnt).c_str());
        snprintf(it.tip, sizeof(it.tip), "%s: %llu bloco(s)", desc, static_cast<unsigned long long>(cnt));
    };

    PillItem items[7]{};
    char pfx0[16], pfx1[16], pfx2[16], pfx3[16], pfx4[16];
    char dsc0[48], dsc1[48], dsc2[48], dsc3[48], dsc4[48];
    snprintf(pfx0, sizeof(pfx0), "<%.1f",  thresholds.optimal_ms);
    snprintf(pfx1, sizeof(pfx1), "<%.1f",  thresholds.good_ms);
    snprintf(pfx2, sizeof(pfx2), "<%.1f",  thresholds.mild_ms);
    snprintf(pfx3, sizeof(pfx3), "<%.0f",  thresholds.moderate_ms);
    snprintf(pfx4, sizeof(pfx4), ">=%.0f", thresholds.moderate_ms);
    snprintf(dsc0, sizeof(dsc0), "Ótimo (< %.1f ms)",            thresholds.optimal_ms);
    snprintf(dsc1, sizeof(dsc1), "Bom (< %.1f ms)",              thresholds.good_ms);
    snprintf(dsc2, sizeof(dsc2), "Atraso leve (< %.1f ms)",      thresholds.mild_ms);
    snprintf(dsc3, sizeof(dsc3), "Atraso moderado (< %.0f ms)",  thresholds.moderate_ms);
    snprintf(dsc4, sizeof(dsc4), "Lentidão severa (>= %.0f ms)", thresholds.moderate_ms);

    make_pill(items[0], LatencyBucket::Optimal,        pfx0,   dsc0);
    make_pill(items[1], LatencyBucket::Good,           pfx1,   dsc1);
    make_pill(items[2], LatencyBucket::MildDelay,      pfx2,   dsc2);
    make_pill(items[3], LatencyBucket::ModerateDelay,  pfx3,   dsc3);
    make_pill(items[4], LatencyBucket::SevereSlowdown, pfx4,   dsc4);
    make_pill(items[5], LatencyBucket::Error,          "Err",  "Erros / Bad Blocks");
    make_pill(items[6], LatencyBucket::ZeroedTrim,     "TRIM", "Blocos zerados / TRIM");
    if (sum.total_cmds > 0) {
        snprintf(items[6].tip, sizeof(items[6].tip),
                 "Blocos zerados / TRIM: %llu bloco(s) (%.0f%% TRIM | %.0f%% dados reais)",
                 static_cast<unsigned long long>(counts[static_cast<size_t>(LatencyBucket::ZeroedTrim)]),
                 zero_pct, real_pct);
    }

    ImFont* pill_font = (compact && fonts.small_thin) ? fonts.small_thin : fonts.regular;
    if (pill_font) ImGui::PushFont(pill_font);

    for (int i = 0; i < 7; ++i) {
        float w = ImGui::CalcTextSize(items[i].text).x + pad_x * 2.0f;
        float lead = (i == 0) ? (compact ? 5.0f : 8.0f) : gap_x;
        ImGui::SameLine(0, lead);
        if (ImGui::GetContentRegionAvail().x < w) {
            ImGui::NewLine(); // Clean auto-wrap if window is narrow (e.g. side-by-side mode)
        }
        draw_legend_pill(items[i].text, items[i].bucket, pad_x, pill_h, items[i].tip);
    }

    if (pill_font) ImGui::PopFont();

    ImGui::Separator();

    // Reserve space at bottom for the Global Minimap + unified "Testar seleção" button (24px)
    const float minimap_h = 24.0f;
    ImVec2 grid_avail = ImGui::GetContentRegionAvail();
    float gw = std::max(120.0f, grid_avail.x);
    float gh = std::max(54.0f, grid_avail.y - minimap_h - 6.0f);
    ImVec2 gpos = ImGui::GetCursorScreenPos();
    ImVec2 gmax(gpos.x + gw, gpos.y + gh);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(gpos, gmax, lt_pick<ImU32>(IM_COL32(14, 18, 26, 255), IM_COL32(74, 82, 95, 255)), 5.0f); // light: backdrop == grid line colour (matches border)

    const int cols = std::max(1, snap.map_cols);
    const int rows = std::max(1, snap.map_rows);
    const float pad = 3.0f;
    const float cw = std::max(1.0f, (gw - 2.0f * pad) / static_cast<float>(cols));
    const float ch = std::max(1.0f, (gh - 2.0f * pad) / static_cast<float>(rows));
    const float inset = (cw >= 6.0f && ch >= 6.0f) ? 0.55f : 0.35f;

    // Compute selected LBA span from shared RangeSelection (synced across Minimap, General Chart & Timing Map!)
    uint64_t sel_lba_lo = 0, sel_lba_hi = 0;
    if (sel.active) {
        pct_to_lba_range(sum, sel.start_pct, sel.end_pct, sel_lba_lo, sel_lba_hi);
    }

    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            int idx = r * cols + c;
            if (idx >= static_cast<int>(active_cells.size())) break;
            const auto& cell = active_cells[idx];
            LatencyBucket b = MetricsStore::classify_cell(cell, thresholds);

            float x0 = gpos.x + pad + c * cw + inset;
            float y0 = gpos.y + pad + r * ch + inset;
            float x1 = gpos.x + pad + (c + 1) * cw - inset;
            float y1 = gpos.y + pad + (r + 1) * ch - inset;
            if (x1 <= x0) x1 = x0 + 1.0f;
            if (y1 <= y0) y1 = y0 + 1.0f;

            dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), bucket_color_u32(b), 0.5f);

            if (b == LatencyBucket::ZeroedTrim && cw >= 4.5f && ch >= 4.5f) {
                dl->AddLine(ImVec2(x0 + 0.8f, y1 - 0.8f), ImVec2(x1 - 0.8f, y0 + 0.8f),
                            lt_pick<ImU32>(IM_COL32(150, 195, 235, 130), IM_COL32(236, 240, 247, 190)), 0.9f);
            }

            // In General mode, dim excluded cells during partial retest
            if (!is_live && sum.is_partial_retest) {
                bool in_retest = (cell.end_lba > sum.range_start_lba && cell.start_lba < sum.range_end_lba);
                if (!in_retest) {
                    dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), lt_pick<ImU32>(IM_COL32(10, 13, 19, 175), IM_COL32(255, 255, 255, 170)), 0.5f);
                } else {
                    dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), lt_bd(IM_COL32(250, 204, 21, 145)), 0.5f, 0, 1.0f);
                }
            }

            // Highlight user selection across matching blocks in BOTH Live and General modes!
            if (sel.active && cell.end_lba > sel_lba_lo && cell.start_lba < sel_lba_hi) {
                dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), lt_bd(IM_COL32(250, 204, 21, 240)), 0.5f, 0, 1.2f);
            }
        }
    }

    dl->AddRect(gpos, gmax, lt_bd(IM_COL32(46, 59, 79, 255)), 5.0f);

    // Interactive hover + drag selection on Timing Map grid (no manual scroll!)
    ImGui::InvisibleButton("##TimingMapGridHit", ImVec2(gw, gh));
    const double disk_total = static_cast<double>(std::max<uint64_t>(1, sum.disk_total_lbas));
    auto update_sel_from_cells = [&](int c_a, int c_b) {
        if (active_cells.empty()) return;
        int n = static_cast<int>(active_cells.size());
        int lo = std::clamp(std::min(c_a, c_b), 0, n - 1);
        int hi = std::clamp(std::max(c_a, c_b), 0, n - 1);
        uint64_t lba_lo = std::min(active_cells[lo].start_lba, active_cells[hi].start_lba);
        uint64_t lba_hi = std::max(active_cells[lo].end_lba,   active_cells[hi].end_lba);
        if (lba_hi <= lba_lo) return;
        sel.active    = true;
        sel.start_pct = std::clamp(100.0 * static_cast<double>(lba_lo) / disk_total, 0.0, 100.0);
        sel.end_pct   = std::clamp(100.0 * static_cast<double>(lba_hi) / disk_total, 0.0, 100.0);
    };

    if (ImGui::IsItemHovered()) {
        sel.keep_this_frame = true;
        ImVec2 mp = ImGui::GetIO().MousePos;
        int hc = std::clamp(static_cast<int>((mp.x - gpos.x - pad) / cw), 0, cols - 1);
        int hr = std::clamp(static_cast<int>((mp.y - gpos.y - pad) / ch), 0, rows - 1);
        int hidx = hr * cols + hc;

        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            st.dragging = true;
            st.drag_start_cell = hidx;
            update_sel_from_cells(hidx, hidx);
        }
        if (st.dragging && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            update_sel_from_cells(st.drag_start_cell, hidx);
        }

        if (hidx >= 0 && hidx < static_cast<int>(active_cells.size())) {
            const auto& cell = active_cells[hidx];
            LatencyBucket b = MetricsStore::classify_cell(cell, thresholds);
            uint64_t cell_bytes = (cell.end_lba > cell.start_lba) ? (cell.end_lba - cell.start_lba) * sum.sector_size : 0;

            ImGui::BeginTooltip();
            ImGui::TextColored(ThemeColors::accent_cyan, "Bloco #%d (%s) — %s",
                               hidx + 1, is_live ? "Tempo Real" : "Geral", bucket_label(b));
            ImGui::Separator();
            ImGui::Text("LBA: %llu -> %llu (%s)",
                        static_cast<unsigned long long>(cell.start_lba),
                        static_cast<unsigned long long>(cell.end_lba),
                        format_bytes(cell_bytes).c_str());
            if (cell.tested()) {
                ImGui::Text("Comandos: %u  |  Zerados/TRIM: %u  |  Erros: %u",
                            cell.cmd_count, cell.zeroed_count, cell.error_count);
                ImGui::Text("Latência Mín / Méd / Máx: %.2f / %.2f / %.2f ms",
                            cell.min_lat_ms, cell.avg_lat_ms(), cell.max_lat_ms);
                ImGui::Text("Velocidade média: %s", format_speed(cell.avg_speed_mbps()).c_str());
            } else {
                ImGui::TextDisabled("Ainda não testado.");
            }
            ImGui::TextDisabled("Arraste sobre blocos ou no Minimapa abaixo e clique em \"Testar seleção\".");
            ImGui::EndTooltip();
        }
    }
    if (st.dragging && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        st.dragging = false;
    }
    if (st.dragging) sel.dragging_any = true;

    // =========================================================================
    // GLOBAL MINIMAP BAR + UNIFIED "Testar seleção" BUTTON (at bottom of view)
    // =========================================================================
    const float retest_ctrl_w = 116.0f;
    float total_mm_avail = std::max(200.0f, ImGui::GetContentRegionAvail().x);
    float mm_w = std::max(80.0f, total_mm_avail - retest_ctrl_w - 6.0f);

    ImVec2 mm_pos = ImGui::GetCursorScreenPos();
    ImVec2 mm_max(mm_pos.x + mm_w, mm_pos.y + minimap_h);

    dl->AddRectFilled(mm_pos, mm_max, lt_bg(IM_COL32(18, 23, 33, 255)), 4.0f);

    const auto& bins0 = snap.pass_bins[0];
    if (!bins0.empty()) {
        double max_spd = std::max(100.0, sum.peak_speed_mbps);
        for (const auto& b : bins0) {
            if (b.populated && b.speed_mbps > max_spd) max_spd = b.speed_mbps;
        }
        float bw = mm_w / static_cast<float>(bins0.size());
        for (size_t i = 0; i < bins0.size(); ++i) {
            const auto& b = bins0[i];
            if (!b.populated) continue;
            float x0 = mm_pos.x + static_cast<float>(i) * bw;
            float x1 = x0 + std::max(1.2f, bw);
            float h_ratio = static_cast<float>(std::clamp(b.speed_mbps / max_spd, 0.08, 1.0));
            float y0 = mm_max.y - h_ratio * (minimap_h - 4.0f);
            ImU32 col = b.has_error ? IM_COL32(239, 68, 68, 230)
                      : (b.mostly_zeroed ? lt_pick<ImU32>(IM_COL32(72, 104, 138, 180), IM_COL32(96, 108, 126, 235))
                      : (b.max_latency_ms > 20.0 ? IM_COL32(168, 85, 247, 220)
                      : (b.max_latency_ms > 5.0  ? IM_COL32(250, 204, 21, 210)
                                                 : IM_COL32(34, 197, 94, 185))));
            dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, mm_max.y - 1.0f), col);
        }
    }

    // Subtle cyan viewport indicator showing which slice of the full disk is visible in Live Timing Map!
    if (is_live && (is_running || sum.total_cmds > 0) && sum.stream_window_end_lba > sum.stream_window_start_lba) {
        double ws0 = std::clamp(100.0 * static_cast<double>(sum.stream_window_start_lba) / disk_total, 0.0, 100.0);
        double ws1 = std::clamp(100.0 * static_cast<double>(sum.stream_window_end_lba)   / disk_total, 0.0, 100.0);
        float wx0 = mm_pos.x + static_cast<float>(ws0 / 100.0) * mm_w;
        float wx1 = mm_pos.x + static_cast<float>(ws1 / 100.0) * mm_w;
        if (wx1 - wx0 < 3.0f) wx1 = std::min(mm_max.x, wx0 + 3.0f);
        dl->AddRectFilled(ImVec2(wx0, mm_pos.y + 1.0f), ImVec2(wx1, mm_max.y - 1.0f), lt_bg(IM_COL32(56, 189, 248, 42)), 2.0f);
        dl->AddRect(ImVec2(wx0, mm_pos.y + 1.0f), ImVec2(wx1, mm_max.y - 1.0f), lt_bd(IM_COL32(56, 189, 248, 150)), 2.0f, 0, 1.0f);
    }

    const double disk_cur_pct = (is_running || sum.total_cmds > 0)
        ? std::clamp(100.0 * static_cast<double>(sum.current_lba) / disk_total, 0.0, 100.0)
        : 0.0;

    double rt_s0 = 0.0, rt_s1 = 100.0;
    if (sum.is_partial_retest) {
        rt_s0 = std::clamp(100.0 * static_cast<double>(sum.range_start_lba) / disk_total, 0.0, 100.0);
        rt_s1 = std::clamp(100.0 * static_cast<double>(sum.range_end_lba)   / disk_total, 0.0, 100.0);
        float rx0 = mm_pos.x + static_cast<float>(rt_s0 / 100.0) * mm_w;
        float rx1 = mm_pos.x + static_cast<float>(rt_s1 / 100.0) * mm_w;
        if (rx1 - rx0 < 3.0f) rx1 = std::min(mm_max.x, rx0 + 3.0f);

        // Dim/mute all surrounding non-selected disk areas so it is unmistakable they are excluded
        if (rx0 > mm_pos.x + 0.5f) {
            dl->AddRectFilled(mm_pos, ImVec2(rx0, mm_max.y), lt_bg(IM_COL32(10, 13, 19, 205)), 4.0f, ImDrawFlags_RoundCornersLeft);
        }
        if (rx1 < mm_max.x - 0.5f) {
            dl->AddRectFilled(ImVec2(rx1, mm_pos.y), mm_max, lt_bg(IM_COL32(10, 13, 19, 205)), 4.0f, ImDrawFlags_RoundCornersRight);
        }

        // Highlight active retest region
        dl->AddRectFilled(ImVec2(rx0, mm_pos.y), ImVec2(rx1, mm_max.y), lt_bg(IM_COL32(250, 204, 21, 34)), 2.0f);
        dl->AddRect(ImVec2(rx0, mm_pos.y), ImVec2(rx1, mm_max.y), lt_bd(IM_COL32(250, 204, 21, 245)), 2.0f, 0, 1.5f);

        if (is_running || sum.total_cmds > 0) {
            float cur_px = std::clamp(mm_pos.x + static_cast<float>(disk_cur_pct / 100.0) * mm_w, rx0, rx1);
            dl->AddLine(ImVec2(cur_px, mm_pos.y), ImVec2(cur_px, mm_max.y), lt_pick<ImU32>(IM_COL32(255, 255, 255, 235), IM_COL32(14, 19, 28, 240)), 1.6f);
        }
    } else {
        if (is_running || sum.total_cmds > 0) {
            float cur_px = mm_pos.x + static_cast<float>(disk_cur_pct / 100.0) * mm_w;
            dl->AddLine(ImVec2(cur_px, mm_pos.y), ImVec2(cur_px, mm_max.y), lt_pick<ImU32>(IM_COL32(255, 255, 255, 220), IM_COL32(14, 19, 28, 235)), 1.5f);
        }
    }

    if (sel.active) {
        double s0 = std::min(sel.start_pct, sel.end_pct);
        double s1 = std::max(sel.start_pct, sel.end_pct);
        if (s1 - s0 < 0.05) { s0 = std::max(0.0, s0 - 1.0); s1 = std::min(100.0, s1 + 1.0); }
        bool same_as_active_retest = sum.is_partial_retest && !sel.dragging_any &&
                                     (std::abs(s0 - rt_s0) < 0.35 && std::abs(s1 - rt_s1) < 0.35);
        if (!same_as_active_retest) {
            float sx0 = mm_pos.x + static_cast<float>(s0 / 100.0) * mm_w;
            float sx1 = mm_pos.x + static_cast<float>(s1 / 100.0) * mm_w;
            if (sx1 - sx0 < 3.0f) sx1 = std::min(mm_max.x, sx0 + 3.0f);
            dl->AddRectFilled(ImVec2(sx0, mm_pos.y), ImVec2(sx1, mm_max.y), lt_bg(IM_COL32(250, 204, 21, 75)), 2.0f);
            dl->AddRect(ImVec2(sx0, mm_pos.y), ImVec2(sx1, mm_max.y), lt_bd(IM_COL32(250, 204, 21, 240)), 2.0f, 0, 1.2f);
        }
    }

    dl->AddRect(mm_pos, mm_max, lt_bd(IM_COL32(46, 59, 79, 255)), 4.0f);

    bool minimap_has_data = (is_running || sum.total_cmds > 0);
    if (!minimap_has_data) {
        for (const auto& b : bins0) {
            if (b.populated) { minimap_has_data = true; break; }
        }
    }
    if (!minimap_has_data) {
        const char* mm_hint = (mm_w < 270.0f)
            ? "Minimapa (arraste p/ selecionar)"
            : "Minimapa Global (0-100%) — arraste p/ testar trecho";
        ImVec2 hsz = ImGui::CalcTextSize(mm_hint);
        float hx = mm_pos.x + std::max(6.0f, (mm_w - hsz.x) * 0.5f);
        float hy = mm_pos.y + (minimap_h - hsz.y) * 0.5f;
        dl->AddText(ImVec2(hx, hy), lt_fg(IM_COL32(180, 198, 218, 165)), mm_hint);
    }

    ImGui::InvisibleButton("##GlobalMinimapHit", ImVec2(mm_w, minimap_h));
    if (ImGui::IsItemHovered()) {
        sel.keep_this_frame = true;
        if (!st.dragging_minimap) {
            ImGui::SetTooltip("%s", sum.is_partial_retest
                ? "Minimapa Global (0-100%) — Reteste ativo na faixa destacada.\nArraste em qualquer ponto para selecionar outro trecho."
                : "Minimapa Global (0-100%) — Arraste para selecionar um trecho e clique em \"Testar seleção\".");
        }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            double pct = std::clamp((ImGui::GetIO().MousePos.x - mm_pos.x) / mm_w * 100.0, 0.0, 100.0);
            st.dragging_minimap = true;
            sel.active    = true;
            sel.start_pct = pct;
            sel.end_pct   = pct;
        }
    }
    if (st.dragging_minimap) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            double pct = std::clamp((ImGui::GetIO().MousePos.x - mm_pos.x) / mm_w * 100.0, 0.0, 100.0);
            sel.end_pct = pct;
        } else {
            st.dragging_minimap = false;
        }
    }
    if (st.dragging_minimap) sel.dragging_any = true;

    // Unified "Testar seleção" button (works for selections made in Timing Map, Minimap, OR General Chart!)
    ImGui::SameLine(0, 6);
    bool can_retest = sel.active && !is_running && (sum.disk_total_lbas > 1);
    uint64_t sl = 0, el = 0;
    if (sel.active) pct_to_lba_range(sum, sel.start_pct, sel.end_pct, sl, el);

    ImGui::BeginDisabled(!can_retest);
    ImGui::PushStyleColor(ImGuiCol_Button, lt_bg(ImVec4(0.14f, 0.48f, 0.32f, 1.0f)));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, lt_bg(ImVec4(0.18f, 0.58f, 0.40f, 1.0f)));
    if (ImGui::Button("Testar seleção##MM", ImVec2(retest_ctrl_w, minimap_h))) {
        req.triggered = true; req.start_lba = sl; req.end_lba = el;
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        sel.keep_this_frame = true;
        ImGui::SetTooltip("Executa uma passada de leitura na faixa selecionada (pelos blocos, Minimapa ou gráfico Geral).\nClique novamente após terminar para repetir o teste.");
    }
    ImGui::PopStyleColor(2);
    ImGui::EndDisabled();

    ImGui::EndChild();
    return req;
}

} // namespace md::ui
