#include "ui/modals/modals.h"
#include "ui/theme.h"
#include "imgui.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

namespace md::ui {

namespace {

void open_external_url(const std::string& utf8_url) {
    if (utf8_url.empty()) return;
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8_url.data(),
                                     static_cast<int>(utf8_url.size()), nullptr, 0);
    if (needed <= 0) return;
    std::wstring wurl(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8_url.data(),
                        static_cast<int>(utf8_url.size()), wurl.data(), needed);
    ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

enum class SmartSeverity : uint8_t {
    Ok = 0,
    Warning,
    Critical
};

struct AttrEval {
    SmartSeverity sev = SmartSeverity::Ok;
    const char*   scope = "Geral"; // "NVMe", "SATA", "Geral"
    const char*   tooltip = "";
};

AttrEval evaluate_smart_attribute(const SmartAttribute& a, bool is_nvme) {
    AttrEval ev;
    if (is_nvme) {
        ev.scope = "NVMe";
        switch (a.id) {
            case 0x01:
                ev.sev = (a.raw_value != 0) ? SmartSeverity::Critical : SmartSeverity::Ok;
                ev.tooltip = "[NVMe] Flags de Aviso Crítico do firmware (superaquecimento, reserva esgotada, modo somente leitura ou degradação).\nQualquer valor diferente de 0 é crítico.";
                break;
            case 0x02:
                ev.sev = (a.raw_value >= 70) ? SmartSeverity::Critical : (a.raw_value >= 55 ? SmartSeverity::Warning : SmartSeverity::Ok);
                ev.tooltip = "[NVMe] Temperatura composta atual do SSD (°C).\nAbaixo de 55 °C: ideal | 55–69 °C: morno | >= 70 °C: risco de thermal throttling.";
                break;
            case 0x03:
                ev.sev = (a.raw_value <= 10) ? SmartSeverity::Critical : (a.raw_value <= 20 ? SmartSeverity::Warning : SmartSeverity::Ok);
                ev.tooltip = "[NVMe] Porcentagem de blocos reserva (Spare) ainda disponíveis para substituir blocos defeituosos.\nAbaixo de 20% merece atenção; <= 10% é crítico.";
                break;
            case 0x04:
                ev.tooltip = "[NVMe] Limiar mínimo de blocos reserva definido pelo fabricante antes de disparar aviso crítico.";
                break;
            case 0x05:
                ev.sev = (a.raw_value >= 80) ? SmartSeverity::Critical : (a.raw_value >= 40 ? SmartSeverity::Warning : SmartSeverity::Ok);
                ev.tooltip = "[NVMe] Porcentagem da vida útil nominal já consumida (0% = novo, 100% = limite nominal atingido).";
                break;
            case 0x06:
                ev.tooltip = "[NVMe] Total de unidades de dados lidas pelo host (cada unidade = 512 KB).";
                break;
            case 0x07:
                ev.tooltip = "[NVMe] Total de unidades de dados gravadas pelo host (cada unidade = 512 KB).";
                break;
            case 0x08:
                ev.tooltip = "[NVMe] Quantidade total de comandos de leitura enviados pelo sistema operacional.";
                break;
            case 0x09:
                ev.tooltip = "[NVMe] Quantidade total de comandos de gravação enviados pelo sistema operacional.";
                break;
            case 0x0A:
                ev.tooltip = "[NVMe] Tempo acumulado (em minutos) em que a controladora esteve ocupada processando I/O.";
                break;
            case 0x0B:
                ev.tooltip = "[NVMe] Número total de vezes que o SSD foi energizado (ciclos de energia).";
                break;
            case 0x0C:
                ev.sev = (a.raw_value >= 300ULL * 24ULL) ? SmartSeverity::Warning : SmartSeverity::Ok;
                ev.tooltip = "[NVMe] Total de horas em que o SSD permaneceu ligado. Acima de 300 dias (7.200 h) serve como fator de atenção.";
                break;
            case 0x0D:
                ev.sev = (a.raw_value >= 50) ? SmartSeverity::Warning : SmartSeverity::Ok;
                ev.tooltip = "[NVMe] Desligamentos inesperados (queda de energia, tela azul ou botão segurado).\nValores altos aumentam o risco de corrupção da tabela FTL.";
                break;
            case 0x0E:
                ev.sev = (a.raw_value > 0) ? SmartSeverity::Critical : SmartSeverity::Ok;
                ev.tooltip = "[NVMe] Erros de mídia e integridade de dados (blocos corrompidos ou falha na NAND).\nQualquer valor acima de 0 é sinal grave de defeito físico.";
                break;
            case 0x0F:
                ev.sev = (a.raw_value >= 20) ? SmartSeverity::Warning : SmartSeverity::Ok;
                ev.tooltip = "[NVMe] Quantidade de entradas gravadas no log interno de erros do controlador NVMe.";
                break;
            default:
                ev.tooltip = "[NVMe] Contador interno do Health Log NVMe.";
                break;
        }
        return ev;
    }

    // SATA / ATA SMART attributes
    ev.scope = "SATA";
    switch (a.id) {
        case 0x01:
            ev.sev = (a.raw_value > 0) ? SmartSeverity::Warning : SmartSeverity::Ok;
            ev.tooltip = "[SATA] Taxa/contagem de erros brutos de leitura na superfície/NAND.";
            break;
        case 0x05:
            ev.sev = (a.raw_value > 0) ? SmartSeverity::Critical : SmartSeverity::Ok;
            ev.tooltip = "[SATA] Setores realocados: blocos que falharam e foram substituídos por blocos reserva.\nQualquer valor > 0 indica desgaste físico real.";
            break;
        case 0x09:
            ev.sev = ((a.raw_value & 0xFFFFFFFFULL) >= 300ULL * 24ULL) ? SmartSeverity::Warning : SmartSeverity::Ok;
            ev.tooltip = "[SATA] Horas de uso acumulado (Power-On Hours). Acima de 300 dias (7.200 h) é fator de atenção.";
            break;
        case 0x0C:
            ev.tooltip = "[SATA] Número de vezes que o SSD foi ligado/energizado.";
            break;
        case 0xA0:
        case 0xBB:
        case 0xC5:
        case 0xC6:
            ev.sev = (a.raw_value > 0) ? SmartSeverity::Critical : SmartSeverity::Ok;
            ev.tooltip = "[SATA] Setores pendentes ou erros incorrigíveis de leitura (ECC não conseguiu recuperar).\nQualquer valor > 0 é crítico e indica falha na NAND.";
            break;
        case 0xA1:
        case 0xAA:
        case 0xE8:
            ev.sev = (a.current <= 10) ? SmartSeverity::Critical : (a.current <= 20 ? SmartSeverity::Warning : SmartSeverity::Ok);
            ev.tooltip = "[SATA] Blocos reserva (Spare) disponíveis para remapeamento de bad blocks.";
            break;
        case 0xA3:
            ev.tooltip = "[SATA] Blocos inválidos já marcados de fábrica (normal ser diferente de zero em SSDs novos).";
            break;
        case 0xA4:
        case 0xA5:
        case 0xA6:
        case 0xA7:
            ev.tooltip = "[SATA] Contadores de ciclos de apagamento (Erase Count) da memória NAND TLC/QLC.";
            break;
        case 0xA9:
        case 0xE7:
        case 0xE9: {
            int pct = (a.id == 0xA9 && a.raw_value > 0 && a.raw_value <= 100) ? static_cast<int>(a.raw_value) : static_cast<int>(a.current);
            ev.sev = (pct <= 20) ? SmartSeverity::Critical : (pct <= 60 ? SmartSeverity::Warning : SmartSeverity::Ok);
            ev.tooltip = "[SATA] Vida útil restante estimada da NAND (100% = novo, 0% = fim da vida nominal).";
            break;
        }
        case 0xAB:
        case 0xAC:
        case 0xB5:
        case 0xB6:
            ev.sev = (a.raw_value > 0) ? SmartSeverity::Critical : SmartSeverity::Ok;
            ev.tooltip = "[SATA] Falha de gravação (Program Fail) ou apagamento (Erase Fail) na NAND.\nQualquer valor > 0 indica célula NAND degradada.";
            break;
        case 0xAE:
        case 0xC0:
            ev.sev = ((a.raw_value & 0xFFFFFFFFULL) >= 50) ? SmartSeverity::Warning : SmartSeverity::Ok;
            ev.tooltip = "[SATA] Desligamentos inesperados / quedas de energia sem encerramento limpo.\nValores altos aumentam o risco de corrupção da tabela FTL.";
            break;
        case 0xB7:
            ev.sev = (a.raw_value > 0) ? SmartSeverity::Warning : SmartSeverity::Ok;
            ev.tooltip = "[SATA] Queda de velocidade de link SATA (ex.: caiu de 6 Gbps para 3 Gbps) por ruído no cabo ou porta.";
            break;
        case 0xBC:
            ev.sev = (a.raw_value > 0) ? SmartSeverity::Warning : SmartSeverity::Ok;
            ev.tooltip = "[SATA] Timeout de comandos: o SSD demorou demais para responder e o sistema cancelou a operação.\nComum em SSDs travando ou com cabo/alimentação instável.";
            break;
        case 0xBE:
        case 0xC2: {
            int tc = static_cast<int>(a.raw_value & 0xFF);
            ev.sev = (tc >= 70) ? SmartSeverity::Critical : (tc >= 55 ? SmartSeverity::Warning : SmartSeverity::Ok);
            ev.tooltip = "[SATA] Temperatura atual do SSD (°C). Abaixo de 55 °C: ideal | 55–69 °C: morno | >= 70 °C: quente.";
            break;
        }
        case 0xC4:
            ev.sev = (a.raw_value > 0) ? SmartSeverity::Warning : SmartSeverity::Ok;
            ev.tooltip = "[SATA] Eventos de realocação de blocos defeituosos (mesmo quando bem-sucedidos, indicam degradação).";
            break;
        case 0xC7:
            ev.sev = (a.raw_value > 0) ? SmartSeverity::Warning : SmartSeverity::Ok;
            ev.tooltip = "[SATA] Erros de comunicação UltraDMA CRC: quase sempre causados por cabo SATA frouxo/defeituoso ou conector oxidado.\nTroque o cabo SATA e observe se o número para de subir.";
            break;
        case 0xCA:
            ev.sev = (a.raw_value >= 80) ? SmartSeverity::Critical : (a.raw_value >= 40 ? SmartSeverity::Warning : SmartSeverity::Ok);
            ev.tooltip = "[SATA] Porcentagem da vida útil nominal já consumida.";
            break;
        case 0xF1:
            ev.tooltip = "[SATA] Total de dados gravados pelo host (em setores ou unidades de 32 MiB/GB dependendo da controladora).";
            break;
        case 0xF2:
            ev.tooltip = "[SATA] Total de dados lidos pelo host.";
            break;
        default:
            if (a.critical) ev.sev = SmartSeverity::Critical;
            ev.tooltip = "[SATA] Atributo específico do fabricante da controladora.";
            break;
    }
    return ev;
}

struct DiagItem {
    SmartSeverity sev;
    const char*   scope; // "SATA", "NVMe", "Geral"
    std::string   title;
    std::string   detail;
};

} // namespace

ModalActions render_modals(ModalsState& st,
                           const DiskInfo* disk,
                           const TelemetrySnapshot& tel,
                           const MetricsSnapshot& metrics,
                           SafetyGuard& safety,
                           LatencyThresholds& thresholds,
                           TestConfig& config,
                           UpdateChecker& updater,
                           const char* renderer_name,
                           bool test_running,
                           ImFont* big_font) {
    ModalActions act;

    // =========================================================================
    // 1. DESTRUCTIVE BENCH MODE UNLOCK / FORMAT MODAL (Random Confirmation Code)
    // =========================================================================
    if (st.open_unlock_req) {
        st.open_unlock_req = false;
        st.generated_code = SafetyGuard::generate_confirmation_code();
        std::memset(st.user_code_buf, 0, sizeof(st.user_code_buf));
        st.wipe_partitions = (disk && disk->has_partitions);
        st.unlock_feedback.clear();
        st.unlock_feedback_err = false;
        ImGui::OpenPopup("Liberar Modo Bancada (Destrutivo)");
    }

    ImGui::SetNextWindowSize(ImVec2(540.0f, 0.0f), ImGuiCond_Always);
    if (ImGui::BeginPopupModal("Liberar Modo Bancada (Destrutivo)", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (!disk) {
            ImGui::TextDisabled("Nenhum disco selecionado.");
            if (ImGui::Button("Fechar")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        } else if (disk->is_permanently_protected()) {
            ImGui::TextColored(ThemeColors::accent_red, "BLOQUEIO PERMANENTE ATIVO");
            ImGui::TextWrapped("Este disco contém o Windows em execução, o WinPE (X:) ou o próprio pendrive do MonkeyDisk e NÃO pode ser formatado nem receber testes destrutivos.");
            ImGui::Spacing();
            if (ImGui::Button("Fechar", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        } else {
            ImGui::TextColored(ThemeColors::accent_red, "ATENÇÃO: OPERAÇÃO DESTRUTIVA — TODOS OS DADOS SERÃO APAGADOS!");
            ImGui::Separator();

            // Prominent Disk Identity Verification Box
            ImGui::PushStyleColor(ImGuiCol_ChildBg, lt_bg(ImVec4(0.18f, 0.09f, 0.09f, 1.0f)));
            ImGui::PushStyleColor(ImGuiCol_Border, ThemeColors::accent_red);
            ImGui::BeginChild("##DiskVerifyBox", ImVec2(-1, 108.0f), true);
            ImGui::Text("Disco alvo: PhysicalDrive%d (%s)", disk->disk_number, interface_kind_label(disk->interface_kind));
            ImGui::TextColored(ThemeColors::accent_amber, "Modelo: %s", disk->model.c_str());
            ImGui::Text("Número de Série: %s", disk->serial.empty() ? "N/D" : disk->serial.c_str());
            ImGui::Text("Capacidade: %s  |  Partições/Letras: %s",
                        format_bytes(disk->total_bytes).c_str(),
                        disk->volumes_summary().c_str());
            ImGui::EndChild();
            ImGui::PopStyleColor(2);

            ImGui::Spacing();
            if (disk->has_partitions) {
                ImGui::Checkbox("Limpar todas as partições / Formatar disco antes de liberar testes agressivos", &st.wipe_partitions);
                ImGui::TextDisabled("Recomendado: desmonta volumes e limpa MBR/GPT para permitir acesso de escrita bruto.");
            } else {
                ImGui::TextColored(ThemeColors::accent_green, "Este SSD já está sem partições (RAW / limpo).");
                ImGui::Checkbox("Zerar início/fim do disco (limpeza rápida MBR/GPT) antes de liberar", &st.wipe_partitions);
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Text("Para confirmar, digite o código aleatório abaixo:");
            ImGui::Spacing();

            if (big_font) ImGui::PushFont(big_font);
            ImGui::TextColored(ThemeColors::accent_amber, "   %s", st.generated_code.c_str());
            if (big_font) ImGui::PopFont();
            ImGui::SameLine(0, 20);
            if (ImGui::SmallButton("Gerar outro código")) {
                st.generated_code = SafetyGuard::generate_confirmation_code();
                std::memset(st.user_code_buf, 0, sizeof(st.user_code_buf));
            }

            ImGui::Spacing();
            ImGui::SetNextItemWidth(220.0f);
            ImGui::InputText("##ConfirmCodeInput", st.user_code_buf, sizeof(st.user_code_buf),
                             ImGuiInputTextFlags_CharsUppercase);
            ImGui::SameLine();
            bool code_matches = SafetyGuard::verify_code(st.user_code_buf, st.generated_code);
            if (code_matches) {
                ImGui::TextColored(ThemeColors::accent_green, "Código confere!");
            } else if (st.user_code_buf[0] != '\0') {
                ImGui::TextColored(ThemeColors::accent_red, "Código não confere");
            }

            if (!st.unlock_feedback.empty()) {
                ImGui::Spacing();
                ImGui::TextColored(st.unlock_feedback_err ? ThemeColors::accent_red : ThemeColors::accent_green,
                                   "%s", st.unlock_feedback.c_str());
            }

            ImGui::Spacing();
            ImGui::Separator();

            ImGui::BeginDisabled(!code_matches);
            ImGui::PushStyleColor(ImGuiCol_Button, lt_bg(ImVec4(0.72f, 0.16f, 0.16f, 1.0f)));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, lt_bg(ImVec4(0.86f, 0.22f, 0.22f, 1.0f)));
            const char* btn_txt = st.wipe_partitions
                ? "Limpar Disco e Liberar Modo Bancada"
                : "Liberar Modo Bancada neste SSD";
            if (ImGui::Button(btn_txt)) {
                std::string msg;
                if (safety.authorize_destructive(*disk, st.user_code_buf, st.generated_code, st.wipe_partitions, msg)) {
                    if (st.wipe_partitions) act.unlocked_and_wiped = true;
                    else act.unlocked_only = true;
                    ImGui::CloseCurrentPopup();
                } else {
                    st.unlock_feedback = msg;
                    st.unlock_feedback_err = true;
                }
            }
            ImGui::PopStyleColor(2);
            ImGui::EndDisabled();

            ImGui::SameLine();
            if (ImGui::Button("Cancelar", ImVec2(110, 0))) {
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
    }

    // =========================================================================
    // 2. S.M.A.R.T. / NVMe HEALTH & DRIVE ID INSPECTOR MODAL
    // =========================================================================
    if (st.open_smart_req) {
        st.open_smart_req = false;
        ImGui::OpenPopup("S.M.A.R.T. / Drive ID / Log");
    }

    ImGui::SetNextWindowSize(ImVec2(780.0f, 540.0f), ImGuiCond_FirstUseEver);
    if (ImGui::BeginPopupModal("S.M.A.R.T. / Drive ID / Log", nullptr)) {
        if (ImGui::BeginTabBar("##SmartModalTabs")) {
            // --- TAB 1: RESUMO DE DIAGNÓSTICO (First tab, auto-translated with [NVMe]/[SATA]/[Geral] tags) ---
            if (ImGui::BeginTabItem("Resumo")) {
                ImGui::TextDisabled("Protocolo: %s", tel.source_protocol.empty() ? "N/D" : tel.source_protocol.c_str());
                ImGui::Separator();
                ImGui::Spacing();

                std::vector<DiagItem> items;
                if (!tel.available) {
                    items.push_back({
                        SmartSeverity::Warning, "Geral",
                        "Telemetria S.M.A.R.T. indisponível",
                        "Este disco ou adaptador USB não retornou dados S.M.A.R.T. Execute como Administrador ou conecte direto na porta SATA/NVMe."
                    });
                } else {
                    auto find_raw = [&](uint8_t id) -> uint64_t {
                        for (const auto& a : tel.attributes) {
                            if (a.id == id) return a.raw_value;
                        }
                        return 0;
                    };

                    if (tel.is_nvme_native) {
                        // NVMe-specific checks
                        if (tel.nvme_critical_warning != 0) {
                            char buf[96];
                            snprintf(buf, sizeof(buf), "Aviso Crítico do Firmware NVMe (flags 0x%02X)", tel.nvme_critical_warning);
                            items.push_back({
                                SmartSeverity::Critical, "NVMe", buf,
                                "O controlador NVMe disparou um aviso crítico (reserva esgotada, superaquecimento, modo somente leitura ou falha interna). Faça backup imediatamente."
                            });
                        }
                        if (tel.media_errors > 0) {
                            items.push_back({
                                SmartSeverity::Critical, "NVMe",
                                "Erros de Mídia e Integridade: " + std::to_string(tel.media_errors),
                                "Blocos corrompidos ou falhas físicas na NAND detectados pelo controlador NVMe. SSD não confiável para uso em produção."
                            });
                        }
                        if (tel.unsafe_shutdowns >= 50) {
                            items.push_back({
                                SmartSeverity::Warning, "NVMe",
                                "Desligamentos inesperados elevados: " + std::to_string(tel.unsafe_shutdowns),
                                "Alto número de cortes abruptos de energia (queda de luz, travamento ou desligamento forçado). Fique atento a engasgos de FTL."
                            });
                        }
                    } else {
                        // SATA-specific checks
                        uint64_t realloc_cnt = find_raw(0x05);
                        uint64_t pend_cnt    = find_raw(0xC5) + find_raw(0xC6) + find_raw(0xBB) + find_raw(0xA0);
                        uint64_t nand_fail   = find_raw(0xAB) + find_raw(0xAC) + find_raw(0xB5) + find_raw(0xB6);
                        uint64_t crc_cnt     = find_raw(0xC7);
                        uint64_t downshift   = find_raw(0xB7);
                        uint64_t timeouts    = find_raw(0xBC);

                        if (realloc_cnt > 0 || pend_cnt > 0) {
                            items.push_back({
                                SmartSeverity::Critical, "SATA",
                                "Setores defeituosos / incorrigíveis (" + std::to_string(realloc_cnt + pend_cnt) + ")",
                                "Há setores realocados (0x05) ou erros incorrigíveis (0xC5/0xC6/0xBB). Indica degradação física da memória NAND."
                            });
                        }
                        if (nand_fail > 0) {
                            items.push_back({
                                SmartSeverity::Critical, "SATA",
                                "Falhas de gravação/apagamento na NAND (" + std::to_string(nand_fail) + ")",
                                "A controladora falhou ao gravar ou apagar blocos na NAND (0xAB/0xAC/0xB5/0xB6). Forte indício de fim de vida físico."
                            });
                        }
                        if (crc_cnt > 0) {
                            items.push_back({
                                SmartSeverity::Warning, "SATA",
                                "Erros de comunicação no cabo SATA / CRC (" + std::to_string(crc_cnt) + ")",
                                "Atributo 0xC7 > 0 quase sempre indica cabo SATA frouxo/danificado ou porta oxidada, e não defeito na NAND. Troque o cabo e veja se para de subir."
                            });
                        }
                        if (downshift > 0) {
                            items.push_back({
                                SmartSeverity::Warning, "SATA",
                                "Queda de velocidade do link SATA (" + std::to_string(downshift) + ")",
                                "Atributo 0xB7 indica que a conexão caiu de SATA III para SATA II/I por ruído elétrico no cabo ou conector."
                            });
                        }
                        if (timeouts > 0) {
                            items.push_back({
                                SmartSeverity::Warning, "SATA",
                                "Timeouts de comando registrados (" + std::to_string(timeouts) + ")",
                                "Atributo 0xBC indica travamentos em que o SSD demorou demais para responder ao Windows (pode causar telas azuis ou congelamentos)."
                            });
                        }
                        if (tel.unsafe_shutdowns >= 50) {
                            items.push_back({
                                SmartSeverity::Warning, "SATA",
                                "Desligamentos inesperados elevados (" + std::to_string(tel.unsafe_shutdowns) + ")",
                                "Atributo 0xC0/0xAE alto: cortes frequentes de energia aumentam o risco de corrupção da tabela FTL e engasgos."
                            });
                        }
                    }

                    // General health & temperature alerts (without duplicating Spare / >300d already on sidebar)
                    if (tel.has_health_percent && tel.health_percent <= 20) {
                        items.push_back({
                            SmartSeverity::Critical, "Geral",
                            "Vida útil crítica da NAND (" + std::to_string(tel.health_percent) + "%)",
                            "O SSD atingiu ou está muito próximo do limite nominal de ciclos de gravação. Recomenda-se substituição preventiva."
                        });
                    } else if (tel.has_health_percent && tel.health_percent <= 60) {
                        items.push_back({
                            SmartSeverity::Warning, "Geral",
                            "Desgaste moderado da NAND (Saúde: " + std::to_string(tel.health_percent) + "%)",
                            "A memória NAND já consumiu parte relevante da vida útil nominal. Monitore evolução de latência e erros."
                        });
                    }

                    if (tel.has_temperature && tel.temperature_c >= 70) {
                        items.push_back({
                            SmartSeverity::Critical, "Geral",
                            "Temperatura elevada (" + std::to_string(tel.temperature_c) + " °C)",
                            "Acima de 70 °C o SSD pode entrar em thermal throttling (quedas bruscas de velocidade). Verifique refrigeração/dissipador."
                        });
                    } else if (tel.temp_status == TempSensorStatus::PossiblyFixed) {
                        items.push_back({
                            SmartSeverity::Warning, "Geral",
                            "Sensor térmico possivelmente fixo/simulado",
                            "A temperatura não variou mesmo sob carga. Comum em SSDs de entrada sem sensor térmico físico real."
                        });
                    }

                    if (items.empty()) {
                        items.push_back({
                            SmartSeverity::Ok, tel.is_nvme_native ? "NVMe" : "SATA",
                            "Nenhum erro crítico ou alerta registrado no S.M.A.R.T.",
                            "Todos os contadores críticos de mídia, comunicação e integridade estão limpos. Combine sempre com a análise dos gráficos de velocidade e latência."
                        });
                    }
                }

                ImGui::BeginChild("##SmartSummaryScroll", ImVec2(0, -40.0f), false);
                for (const auto& it : items) {
                    ImVec4 bg, bd, fg;
                    const char* sev_txt = "OK";
                    if (it.sev == SmartSeverity::Critical) {
                        sev_txt = "CRÍTICO";
                        bg = lt_bg(ImVec4(0.28f, 0.09f, 0.10f, 1.0f));
                        bd = lt_bd(ImVec4(0.92f, 0.28f, 0.30f, 0.90f));
                        fg = lt_fg(ImVec4(1.00f, 0.68f, 0.68f, 1.0f));
                    } else if (it.sev == SmartSeverity::Warning) {
                        sev_txt = "ALERTA";
                        bg = lt_bg(ImVec4(0.26f, 0.18f, 0.06f, 1.0f));
                        bd = lt_bd(ImVec4(0.92f, 0.62f, 0.14f, 0.88f));
                        fg = lt_fg(ImVec4(1.00f, 0.85f, 0.45f, 1.0f));
                    } else {
                        sev_txt = "OK";
                        bg = lt_bg(ImVec4(0.08f, 0.24f, 0.16f, 1.0f));
                        bd = lt_bd(ImVec4(0.18f, 0.72f, 0.40f, 0.88f));
                        fg = lt_fg(ImVec4(0.50f, 0.96f, 0.68f, 1.0f));
                    }

                    ImGui::PushStyleColor(ImGuiCol_ChildBg, bg);
                    ImGui::PushStyleColor(ImGuiCol_Border,  bd);
                    ImGui::BeginChild(it.title.c_str(), ImVec2(-1.0f, 62.0f), true, ImGuiWindowFlags_NoScrollbar);
                    ImGui::TextColored(fg, "[%s]", sev_txt);
                    ImGui::SameLine(0, 6);
                    ImVec4 sc_col = (std::strcmp(it.scope, "NVMe") == 0) ? ThemeColors::accent_cyan
                                  : (std::strcmp(it.scope, "SATA") == 0) ? ThemeColors::accent_green : ThemeColors::text_muted;
                    ImGui::TextColored(sc_col, "[%s]", it.scope);
                    ImGui::SameLine(0, 6);
                    ImGui::TextUnformatted(it.title.c_str());
                    ImGui::PushStyleColor(ImGuiCol_Text, ThemeColors::text_muted);
                    ImGui::TextWrapped("%s", it.detail.c_str());
                    ImGui::PopStyleColor();
                    ImGui::EndChild();
                    ImGui::PopStyleColor(2);
                    ImGui::Dummy(ImVec2(0, 3.0f));
                }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }

            // --- TAB 2: ATRIBUTOS S.M.A.R.T. / NVMe (Color-coded rows + Status + Tooltips + Filter) ---
            if (ImGui::BeginTabItem("Atributos S.M.A.R.T. / NVMe")) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("Protocolo: %s  |  Passe o mouse em qualquer linha para ver a explicação.", tel.source_protocol.c_str());
                ImGui::SameLine();
                const char* filt_lbl = st.smart_only_alerts ? "Filtro: Apenas Alertas" : "Filtro: Todos";
                float fw = ImGui::CalcTextSize(filt_lbl).x + 18.0f;
                float rem = ImGui::GetContentRegionAvail().x;
                if (rem > fw) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - fw));
                if (st.smart_only_alerts) {
                    ImGui::PushStyleColor(ImGuiCol_Button, lt_bg(ImVec4(0.42f, 0.25f, 0.06f, 1.0f)));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, lt_bg(ImVec4(0.55f, 0.34f, 0.08f, 1.0f)));
                }
                if (ImGui::Button(filt_lbl, ImVec2(fw, 0.0f))) {
                    st.smart_only_alerts = !st.smart_only_alerts;
                }
                if (st.smart_only_alerts) ImGui::PopStyleColor(2);

                ImGui::Spacing();
                if (tel.attributes.empty()) {
                    ImGui::TextColored(ThemeColors::accent_amber, "Nenhum atributo S.M.A.R.T./NVMe retornado por este dispositivo.");
                } else {
                    ImGuiTableFlags tf = ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable;
                    if (ImGui::BeginTable("##SmartTable", 6, tf, ImVec2(0, -40.0f))) {
                        ImGui::TableSetupScrollFreeze(0, 1);
                        ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 44.0f);
                        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 62.0f);
                        ImGui::TableSetupColumn("Atributo", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Atual", ImGuiTableColumnFlags_WidthFixed, 48.0f);
                        ImGui::TableSetupColumn("Pior", ImGuiTableColumnFlags_WidthFixed, 48.0f);
                        ImGui::TableSetupColumn("Valor Bruto (RAW)", ImGuiTableColumnFlags_WidthFixed, 162.0f);
                        ImGui::TableHeadersRow();

                        int shown = 0;
                        for (const auto& a : tel.attributes) {
                            AttrEval ev = evaluate_smart_attribute(a, tel.is_nvme_native);
                            if (st.smart_only_alerts && ev.sev == SmartSeverity::Ok) continue;
                            shown++;

                            ImGui::TableNextRow();
                            ImU32 row_bg = (ev.sev == SmartSeverity::Critical) ? lt_bg(IM_COL32(138, 30, 34, 115))
                                         : (ev.sev == SmartSeverity::Warning)  ? lt_bg(IM_COL32(118, 84, 18, 95))
                                                                               : lt_bg(IM_COL32(22, 66, 42, 68));
                            ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, row_bg);

                            ImGui::TableNextColumn();
                            char id_buf[16];
                            snprintf(id_buf, sizeof(id_buf), "0x%02X", a.id);
                            ImGui::Selectable(id_buf, false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap);
                            if (ImGui::IsItemHovered() && ev.tooltip && ev.tooltip[0]) {
                                ImGui::SetTooltip("%s", ev.tooltip);
                            }

                            ImGui::TableNextColumn();
                            if (ev.sev == SmartSeverity::Critical) {
                                ImGui::TextColored(ThemeColors::accent_red, "Ruim");
                            } else if (ev.sev == SmartSeverity::Warning) {
                                ImGui::TextColored(ThemeColors::accent_amber, "Alerta");
                            } else {
                                ImGui::TextColored(ThemeColors::accent_green, "OK");
                            }

                            ImGui::TableNextColumn(); ImGui::Text("%s", a.name.c_str());
                            ImGui::TableNextColumn(); ImGui::Text("%u", a.current);
                            ImGui::TableNextColumn(); ImGui::Text("%u", a.worst);
                            ImGui::TableNextColumn();
                            ImGui::Text("%llu (0x%llX)",
                                        static_cast<unsigned long long>(a.raw_value),
                                        static_cast<unsigned long long>(a.raw_value));
                        }
                        if (shown == 0 && st.smart_only_alerts) {
                            ImGui::TableNextRow();
                            ImGui::TableNextColumn();
                            ImGui::TableNextColumn();
                            ImGui::TableNextColumn();
                            ImGui::TextColored(ThemeColors::accent_green, "Nenhum atributo em alerta ou crítico.");
                        }
                        ImGui::EndTable();
                    }
                }
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("Identificação (Drive ID)")) {
                if (disk) {
                    ImGui::Text("Dispositivo: %s", disk->device_path.c_str());
                    ImGui::Text("Modelo: %s", disk->model.c_str());
                    ImGui::Text("Serial: %s", disk->serial.c_str());
                    ImGui::Text("Firmware: %s", disk->firmware.c_str());
                    ImGui::Text("Especificação: %s", disk->native_spec_summary().c_str());
                    ImGui::Text("Interface: %s", disk->active_interface_summary().c_str());
                    ImGui::Text("Capacidade: %s (%llu LBAs de %u bytes)",
                                format_bytes(disk->total_bytes).c_str(),
                                static_cast<unsigned long long>(disk->total_lbas), disk->sector_size);
                }
                if (!tel.identify_summary.empty()) {
                    ImGui::Spacing();
                    ImGui::Separator();
                    ImGui::TextColored(ThemeColors::accent_cyan, "Dados NVMe Identify Controller:");
                    ImGui::TextUnformatted(tel.identify_summary.c_str());
                }
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("Log de Eventos")) {
                ImGui::BeginChild("##EventLogScroll", ImVec2(0, -40.0f), true);
                if (metrics.event_log.empty()) {
                    ImGui::TextDisabled("Nenhum evento registrado nesta sessão.");
                } else {
                    for (const auto& line : metrics.event_log) {
                        ImGui::TextUnformatted(line.c_str());
                    }
                }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }

            ImGui::EndTabBar();
        }

        if (ImGui::Button("Fechar", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // =========================================================================
    // 3. SETTINGS MODAL (No close 'X' button; hosts Test Parameters & About sub-modals)
    // =========================================================================
    if (st.open_settings_req) {
        st.open_settings_req = false;
        ImGui::OpenPopup("Configurações");
    }

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(400.0f, 0.0f), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowTitleAlign, ImVec2(0.5f, 0.5f));
    bool settings_open = ImGui::BeginPopupModal("Configurações", nullptr,
                                                ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleVar();
    if (settings_open) {
        const float close_w = 110.0f;
        const ImGuiIO& io       = ImGui::GetIO();
        const ImGuiStyle& style = ImGui::GetStyle();
        ImFont* title_font = (io.Fonts && io.Fonts->Fonts.Size >= 2 && io.Fonts->Fonts[1])
                                 ? io.Fonts->Fonts[1] : ImGui::GetFont();
        ImFont* desc_font  = (io.Fonts && io.Fonts->Fonts.Size >= 3 && io.Fonts->Fonts[2])
                                 ? io.Fonts->Fonts[2] : ImGui::GetFont();
        ImFont* brand_font = (io.Fonts && io.Fonts->Fonts.Size >= 5 && io.Fonts->Fonts[4])
                                 ? io.Fonts->Fonts[4] : title_font;

        auto render_settings_card = [&](const char* id,
                                        const char* card_title,
                                        const char* card_desc,
                                        const char* badge_text) -> bool {
            const float title_sz = title_font->FontSize;
            const float desc_sz  = desc_font->FontSize;

            const float card_w = ImGui::GetContentRegionAvail().x;
            const float pad_x  = 12.0f;
            const float pad_y  = 9.0f;
            const float gap_y  = 4.0f;
            const float text_w = std::max(40.0f, card_w - pad_x * 2.0f);

            const bool has_badge = (badge_text != nullptr && badge_text[0] != '\0');
            float badge_pad_x = 7.0f;
            float badge_pad_y = 2.0f;
            ImVec2 badge_txt_px(0.0f, 0.0f);
            float badge_w = 0.0f;
            float badge_h = 0.0f;
            float title_max_w = text_w;
            if (has_badge) {
                badge_txt_px = desc_font->CalcTextSizeA(desc_sz, FLT_MAX, 0.0f, badge_text);
                badge_w = std::ceil(badge_txt_px.x + badge_pad_x * 2.0f);
                badge_h = std::ceil(badge_txt_px.y + badge_pad_y * 2.0f);
                title_max_w = std::max(40.0f, text_w - badge_w - 8.0f);
            }

            const ImVec2 title_px = title_font->CalcTextSizeA(title_sz, FLT_MAX, title_max_w, card_title);
            const ImVec2 desc_px  = desc_font->CalcTextSizeA(desc_sz, FLT_MAX, text_w, card_desc);
            const float header_h  = std::max(title_px.y, badge_h);
            const float card_h    = std::ceil(pad_y + header_h + gap_y + desc_px.y + pad_y);

            const ImVec2 p0    = ImGui::GetCursorScreenPos();
            const bool clicked = ImGui::InvisibleButton(id, ImVec2(card_w, card_h));
            const bool hovered = ImGui::IsItemHovered();
            const bool held    = ImGui::IsItemActive();
            if (hovered) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }

            const ImVec2 p1(p0.x + card_w, p0.y + card_h);
            const ImU32 bg_col = ImGui::GetColorU32(
                held ? ImGuiCol_ButtonActive : (hovered ? ImGuiCol_ButtonHovered : ImGuiCol_Button));
            const ImU32 border_col = ImGui::GetColorU32(ImGuiCol_Border);

            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p0, p1, bg_col, style.FrameRounding);
            if (style.FrameBorderSize > 0.0f) {
                dl->AddRect(p0, p1, border_col, style.FrameRounding, 0, style.FrameBorderSize);
            }
            dl->AddText(title_font, title_sz,
                        ImVec2(p0.x + pad_x, p0.y + pad_y),
                        ImGui::GetColorU32(ThemeColors::text_primary),
                        card_title, nullptr, title_max_w);
            if (has_badge) {
                const float bx0 = p1.x - pad_x - badge_w;
                const float by0 = p0.y + pad_y + std::max(0.0f, (title_sz - badge_h) * 0.5f);
                const ImVec2 bp0(bx0, by0);
                const ImVec2 bp1(bx0 + badge_w, by0 + badge_h);
                const ImU32 badge_bg = lt_pick(IM_COL32(72, 48, 16, 235), IM_COL32(254, 243, 199, 255));
                const ImU32 badge_bd = lt_pick(IM_COL32(245, 158, 11, 200), IM_COL32(217, 119, 6, 210));
                dl->AddRectFilled(bp0, bp1, badge_bg, 4.0f);
                dl->AddRect(bp0, bp1, badge_bd, 4.0f, 0, 1.0f);
                dl->AddText(desc_font, desc_sz,
                            ImVec2(bp0.x + badge_pad_x, bp0.y + badge_pad_y),
                            ImGui::GetColorU32(ThemeColors::accent_amber),
                            badge_text);
            }
            dl->AddText(desc_font, desc_sz,
                        ImVec2(p0.x + pad_x, p0.y + pad_y + header_h + gap_y),
                        ImGui::GetColorU32(ThemeColors::text_muted),
                        card_desc, nullptr, text_w);
            return clicked;
        };

        const UpdateInfo upd_card = updater.snapshot();
        std::string about_badge;
        if (upd_card.status == UpdateStatus::UpdateAvailable) {
            about_badge = !upd_card.latest_version.empty()
                              ? (upd_card.latest_version + " disponível")
                              : std::string("Nova versão");
        }

        ImGui::Spacing();
        if (render_settings_card(
                "##OpenTestParamsCard",
                "Ajustar parâmetros de teste",
                "Ajuste os limiares de latência do Timing Map (ms), perfis SATA/NVMe, filtro TRIM, limite do teste de Cache SLC e opções do arquivo temporário.",
                nullptr)) {
            // Snapshot live settings into draft buffer
            st.draft_thresholds        = thresholds;
            st.draft_detect_trim_zeros = config.detect_trim_zeros;
            st.draft_trim_after_bench  = config.trim_after_bench;
            st.draft_slc_test_limit_gb = config.slc_test_limit_gb;
            st.draft_safe_temp_volume  = config.safe_temp_volume;
            if (st.draft_safe_temp_volume.empty() && disk && !disk->volumes.empty()) {
                st.draft_safe_temp_volume = disk->volumes[0].letter;
            }
            st.draft_safe_temp_size_mb = config.safe_temp_size_mb;
            st.thresholds_default_used = false;
            ImGui::OpenPopup("Limiares de Latência e Opções");
        }

        ImGui::Spacing();
        if (render_settings_card(
                "##OpenAboutCard",
                "Sobre o MonkeyDisk",
                "Versão instalada, verificação de atualizações, licença e links oficiais do projeto.",
                about_badge.empty() ? nullptr : about_badge.c_str())) {
            ImGui::OpenPopup("Sobre o MonkeyDisk");
        }
        ImGui::Spacing();

        // Nested Thresholds & Options modal (opened directly from Settings)
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(480.0f, 0.0f), ImGuiCond_Always);
        if (ImGui::BeginPopupModal("Limiares de Latência e Opções", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextColored(ThemeColors::accent_cyan, "Limiares do Timing Map (em milissegundos)");
            ImGui::Separator();

            float opt  = static_cast<float>(st.draft_thresholds.optimal_ms);
            float good = static_cast<float>(st.draft_thresholds.good_ms);
            float mild = static_cast<float>(st.draft_thresholds.mild_ms);
            float mod  = static_cast<float>(st.draft_thresholds.moderate_ms);

            if (ImGui::SliderFloat("Verde Escuro — Ótimo (< ms)", &opt, 0.1f, 5.0f, "%.2f ms")) st.draft_thresholds.optimal_ms = opt;
            if (ImGui::SliderFloat("Verde Claro — Bom (< ms)", &good, 0.2f, 10.0f, "%.2f ms")) st.draft_thresholds.good_ms = good;
            if (ImGui::SliderFloat("Amarelo — Atraso Leve (< ms)", &mild, 0.5f, 20.0f, "%.1f ms")) st.draft_thresholds.mild_ms = mild;
            if (ImGui::SliderFloat("Laranja/Roxo — Lentidão (>= ms)", &mod, 2.0f, 100.0f, "%.1f ms")) st.draft_thresholds.moderate_ms = mod;

            // Keep ascending order
            if (st.draft_thresholds.good_ms < st.draft_thresholds.optimal_ms) st.draft_thresholds.good_ms = st.draft_thresholds.optimal_ms;
            if (st.draft_thresholds.mild_ms < st.draft_thresholds.good_ms) st.draft_thresholds.mild_ms = st.draft_thresholds.good_ms;
            if (st.draft_thresholds.moderate_ms < st.draft_thresholds.mild_ms) st.draft_thresholds.moderate_ms = st.draft_thresholds.mild_ms;

            ImGui::Spacing();
            if (ImGui::SmallButton("Perfil NVMe (0.5 / 2 / 5 / 20 ms)")) {
                st.draft_thresholds = LatencyThresholds::for_interface(InterfaceKind::NVMe);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("Perfil SATA (1 / 3 / 8 / 20 ms)")) {
                st.draft_thresholds = LatencyThresholds::for_interface(InterfaceKind::SATA);
            }

            ImGui::Spacing();
            ImGui::TextColored(ThemeColors::accent_cyan, "Opções dos Modos de Teste");
            ImGui::Separator();

            ImGui::Checkbox("Detectar blocos zerados / possível TRIM durante leitura", &st.draft_detect_trim_zeros);
            ImGui::Checkbox("Enviar TRIM automático ao finalizar testes destrutivos", &st.draft_trim_after_bench);

            float slc_gb = static_cast<float>(st.draft_slc_test_limit_gb);
            if (ImGui::SliderFloat("Limite Teste SLC->NAND (GB, 0=Tudo)", &slc_gb, 0.0f, 256.0f, "%.0f GB")) {
                st.draft_slc_test_limit_gb = slc_gb;
            }

            if (disk && !disk->volumes.empty()) {
                ImGui::Spacing();
                ImGui::Text("Partição p/ Teste Misto Seguro (Arquivo Temp):");
                if (st.draft_safe_temp_volume.empty()) st.draft_safe_temp_volume = disk->volumes[0].letter;
                if (ImGui::BeginCombo("##SafeTempVol", st.draft_safe_temp_volume.c_str())) {
                    for (const auto& v : disk->volumes) {
                        std::string vl = v.letter + " (" + format_bytes(v.free_bytes) + " livres)";
                        if (ImGui::Selectable(vl.c_str(), st.draft_safe_temp_volume == v.letter)) {
                            st.draft_safe_temp_volume = v.letter;
                        }
                    }
                    ImGui::EndCombo();
                }
                int tmp_mb = static_cast<int>(st.draft_safe_temp_size_mb);
                if (ImGui::SliderInt("Tamanho do arquivo temporário (MB)", &tmp_mb, 128, 2048)) {
                    st.draft_safe_temp_size_mb = static_cast<uint32_t>(tmp_mb);
                }
            }

            // Detect whether draft differs from current live settings (or "Padrão" was pressed)
            auto near_eq = [](double a, double b) { return std::abs(a - b) < 1e-3; };
            std::string cur_vol = config.safe_temp_volume;
            if (cur_vol.empty() && disk && !disk->volumes.empty()) cur_vol = disk->volumes[0].letter;
            bool modified =
                !near_eq(st.draft_thresholds.optimal_ms,  thresholds.optimal_ms)  ||
                !near_eq(st.draft_thresholds.good_ms,     thresholds.good_ms)     ||
                !near_eq(st.draft_thresholds.mild_ms,     thresholds.mild_ms)     ||
                !near_eq(st.draft_thresholds.moderate_ms, thresholds.moderate_ms) ||
                st.draft_detect_trim_zeros != config.detect_trim_zeros            ||
                st.draft_trim_after_bench  != config.trim_after_bench             ||
                !near_eq(st.draft_slc_test_limit_gb, config.slc_test_limit_gb)    ||
                st.draft_safe_temp_volume  != cur_vol                             ||
                st.draft_safe_temp_size_mb != config.safe_temp_size_mb;

            bool can_save = modified || st.thresholds_default_used;

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // Footer buttons: [Salvar] [Padrão] on the left, [Fechar] alone on the right
            const float btn_w = 105.0f;

            ImGui::BeginDisabled(!can_save);
            if (can_save) {
                ImGui::PushStyleColor(ImGuiCol_Button,        lt_bg(ImVec4(0.11f, 0.56f, 0.30f, 1.0f)));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, lt_bg(ImVec4(0.15f, 0.68f, 0.37f, 1.0f)));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive,  lt_bg(ImVec4(0.09f, 0.48f, 0.25f, 1.0f)));
            }
            if (ImGui::Button("Salvar", ImVec2(btn_w, 0.0f))) {
                thresholds               = st.draft_thresholds;
                config.detect_trim_zeros = st.draft_detect_trim_zeros;
                config.trim_after_bench  = st.draft_trim_after_bench;
                config.slc_test_limit_gb = st.draft_slc_test_limit_gb;
                config.safe_temp_volume  = st.draft_safe_temp_volume;
                config.safe_temp_size_mb = st.draft_safe_temp_size_mb;
                st.thresholds_default_used = false;
                act.thresholds_saved     = true;
            }
            if (can_save) {
                ImGui::PopStyleColor(3);
            }
            ImGui::EndDisabled();

            ImGui::SameLine(0, 8.0f);
            if (ImGui::Button("Padrão", ImVec2(btn_w, 0.0f))) {
                InterfaceKind ik = disk ? disk->interface_kind : InterfaceKind::NVMe;
                st.draft_thresholds        = LatencyThresholds::for_interface(ik);
                st.draft_detect_trim_zeros = true;
                st.draft_trim_after_bench  = true;
                st.draft_slc_test_limit_gb = 64.0;
                st.draft_safe_temp_volume  = (disk && !disk->volumes.empty()) ? disk->volumes[0].letter : "";
                st.draft_safe_temp_size_mb = 512;
                st.thresholds_default_used = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Restaura os limiares padrão da interface atual e as opções padrão de teste.");
            }

            ImGui::SameLine();
            float rem_x = ImGui::GetContentRegionAvail().x;
            if (rem_x > btn_w) {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem_x - btn_w));
            }
            if (ImGui::Button("Fechar", ImVec2(btn_w, 0.0f))) {
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }

        // Nested About modal (opened directly from Settings -> Sobre o MonkeyDisk)
        // Use ImGuiCond_Always so auto-resized child cards stay centered on 800x600 and after status changes
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(480.0f, 0.0f), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowTitleAlign, ImVec2(0.5f, 0.5f));
        bool about_open = ImGui::BeginPopupModal(
            "Sobre o MonkeyDisk", nullptr,
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::PopStyleVar();
        if (about_open) {
            const UpdateInfo upd = updater.snapshot();
            const std::string cur_ver = !upd.current_version.empty()
                                            ? upd.current_version
                                            : SemVer::current().to_vstring();
            const char* renderer_label = (renderer_name && renderer_name[0] != '\0') ? renderer_name : "DX11";

            // -----------------------------------------------------------------
            // Bloco A — Identidade e Ambiente
            // -----------------------------------------------------------------
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ThemeColors::bg_card);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
            if (ImGui::BeginChild("##AboutIdentityCard", ImVec2(0.0f, 0.0f),
                                  ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                                  ImGuiWindowFlags_NoScrollbar)) {
                const ImVec2 row_screen = ImGui::GetCursorScreenPos();
                const float  row_avail_w = ImGui::GetContentRegionAvail().x;
                const float  row_start_y = ImGui::GetCursorPosY();

                ImGui::PushFont(brand_font);
                ImGui::TextColored(ThemeColors::accent_amber, "MonkeyDisk");
                const float brand_h = ImGui::GetTextLineHeight();
                ImGui::PopFont();

                ImGui::SameLine(0.0f, 8.0f);
                ImGui::PushFont(title_font);
                const float ver_h = ImGui::GetTextLineHeight();
                ImGui::SetCursorPosY(row_start_y + std::max(0.0f, (brand_h - ver_h) * 0.65f));
                ImGui::TextColored(ThemeColors::text_primary, "%s", cur_ver.c_str());
                ImGui::PopFont();

                // Right-aligned generation / codename pill
                {
                    char gen_buf[64];
                    std::snprintf(gen_buf, sizeof(gen_buf), "Geração %s", kAppCodename);
                    const float pill_fs = desc_font->FontSize;
                    const ImVec2 txt_px = desc_font->CalcTextSizeA(pill_fs, FLT_MAX, 0.0f, gen_buf);
                    const float pad_x = 8.0f;
                    const float pad_y = 2.5f;
                    const float pill_w = std::ceil(txt_px.x + pad_x * 2.0f);
                    const float pill_h = std::ceil(txt_px.y + pad_y * 2.0f);
                    const ImVec2 pp0(row_screen.x + row_avail_w - pill_w,
                                     row_screen.y + std::max(0.0f, (brand_h - pill_h) * 0.5f));
                    const ImVec2 pp1(pp0.x + pill_w, pp0.y + pill_h);
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    const ImU32 pill_bg = lt_pick(IM_COL32(16, 56, 76, 225), IM_COL32(224, 242, 254, 255));
                    const ImU32 pill_bd = lt_pick(IM_COL32(56, 189, 248, 175), IM_COL32(3, 105, 161, 155));
                    dl->AddRectFilled(pp0, pp1, pill_bg, 4.0f);
                    dl->AddRect(pp0, pp1, pill_bd, 4.0f, 0, 1.0f);
                    dl->AddText(desc_font, pill_fs,
                                ImVec2(pp0.x + pad_x, pp0.y + pad_y),
                                ImGui::GetColorU32(ThemeColors::accent_cyan),
                                gen_buf);
                }

                ImGui::SetCursorPosY(row_start_y + brand_h + 3.0f);
                ImGui::PushFont(desc_font);
                ImGui::PushStyleColor(ImGuiCol_Text, ThemeColors::text_muted);
                ImGui::TextWrapped("Ferramenta portátil de diagnóstico avançado para SSDs SATA e NVMe.");
                ImGui::PopStyleColor();
                ImGui::PopFont();

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(4.0f, 2.5f));
                if (ImGui::BeginTable("##AboutMetaTable", 2, ImGuiTableFlags_None)) {
                    ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 132.0f);
                    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);

                    auto meta_row = [](const char* label, const char* value) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::TextColored(ThemeColors::text_muted, "%s", label);
                        ImGui::TableNextColumn();
                        ImGui::TextWrapped("%s", value);
                    };

                    meta_row("Licença:",            "GNU GPL-3.0 (Código Aberto)");
                    meta_row("Modo:",               "100% Portátil (sem instalação / sem .ini)");
                    meta_row("Renderização ativa:", renderer_label);

                    ImGui::EndTable();
                }
                ImGui::PopStyleVar();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();

            // -----------------------------------------------------------------
            // Bloco B — Atualizações (Verificação Manual)
            // -----------------------------------------------------------------
            ImGui::Spacing();
            ImGui::PushFont(title_font);
            ImGui::TextColored(ThemeColors::accent_cyan, "ATUALIZAÇÕES");
            ImGui::PopFont();

            ImGui::PushStyleColor(ImGuiCol_ChildBg, ThemeColors::bg_card);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
            if (ImGui::BeginChild("##AboutUpdateCard", ImVec2(0.0f, 0.0f),
                                  ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                                  ImGuiWindowFlags_NoScrollbar)) {
                switch (upd.status) {
                    case UpdateStatus::Idle: {
                        ImGui::TextWrapped("Versão instalada: %s", cur_ver.c_str());
                        ImGui::Spacing();
                        if (ImGui::Button("Verificar atualizações", ImVec2(175.0f, 28.0f))) {
                            updater.start_check();
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        break;
                    }
                    case UpdateStatus::Checking: {
                        const int phase = static_cast<int>(ImGui::GetTime() * 2.5) % 3;
                        const char* dots = (phase == 0) ? "." : (phase == 1 ? ".." : "...");
                        ImGui::PushStyleColor(ImGuiCol_Text, ThemeColors::accent_cyan);
                        ImGui::TextWrapped("Consultando repositório oficial no GitHub%s", dots);
                        ImGui::PopStyleColor();
                        ImGui::Spacing();
                        ImGui::BeginDisabled(true);
                        ImGui::Button("Verificando...", ImVec2(175.0f, 28.0f));
                        ImGui::EndDisabled();
                        break;
                    }
                    case UpdateStatus::UpToDate: {
                        ImGui::PushStyleColor(ImGuiCol_Text, ThemeColors::accent_green);
                        ImGui::TextWrapped("Você já está usando a versão mais recente (%s).", cur_ver.c_str());
                        ImGui::PopStyleColor();
                        ImGui::Spacing();
                        if (ImGui::Button("Verificar novamente", ImVec2(175.0f, 28.0f))) {
                            updater.start_check();
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        break;
                    }
                    case UpdateStatus::UpdateAvailable: {
                        const std::string latest_lbl = !upd.latest_version.empty()
                                                           ? upd.latest_version
                                                           : std::string("nova versão");
                        ImGui::PushStyleColor(ImGuiCol_Text, ThemeColors::accent_amber);
                        ImGui::TextWrapped("Nova versão disponível: %s", latest_lbl.c_str());
                        ImGui::PopStyleColor();
                        ImGui::Spacing();

                        ImGui::PushStyleColor(ImGuiCol_Button,        lt_bg(ImVec4(0.11f, 0.56f, 0.30f, 1.0f)));
                        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, lt_bg(ImVec4(0.15f, 0.68f, 0.37f, 1.0f)));
                        ImGui::PushStyleColor(ImGuiCol_ButtonActive,  lt_bg(ImVec4(0.09f, 0.48f, 0.25f, 1.0f)));
                        ImGui::PushStyleColor(ImGuiCol_Border,        lt_bd(ImVec4(0.15f, 0.72f, 0.38f, 0.90f)));
                        if (ImGui::Button("Baixar no GitHub", ImVec2(165.0f, 28.0f))) {
                            const std::string target_url = is_trusted_release_url(upd.release_url)
                                                               ? upd.release_url
                                                               : std::string(kLatestReleaseUrl);
                            st.startup_update_prompt_done = true;
                            open_external_url(target_url);
                        }
                        if (ImGui::IsItemHovered()) {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                            ImGui::SetTooltip("Abrir página oficial da Release no navegador padrão.");
                        }
                        ImGui::PopStyleColor(4);

                        ImGui::SameLine(0.0f, 8.0f);
                        if (ImGui::Button("Verificar novamente", ImVec2(165.0f, 28.0f))) {
                            updater.start_check();
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        break;
                    }
                    case UpdateStatus::Error: {
                        const ImVec4 soft_warn = lt_pick(ImVec4(0.86f, 0.72f, 0.44f, 1.0f),
                                                         ImVec4(0.57f, 0.36f, 0.08f, 1.0f));
                        ImGui::PushStyleColor(ImGuiCol_Text, soft_warn);
                        ImGui::TextWrapped("Não foi possível verificar agora (sem internet ou GitHub inacessível).");
                        ImGui::PopStyleColor();
                        ImGui::Spacing();
                        if (ImGui::Button("Tentar novamente", ImVec2(175.0f, 28.0f))) {
                            updater.start_check();
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        break;
                    }
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();

            // -----------------------------------------------------------------
            // Bloco C — Links Oficiais do Projeto
            // -----------------------------------------------------------------
            ImGui::Spacing();
            ImGui::PushFont(title_font);
            ImGui::TextColored(ThemeColors::accent_cyan, "LINKS OFICIAIS DO PROJETO");
            ImGui::PopFont();

            {
                const float gap_x  = 8.0f;
                const float link_w = std::floor((ImGui::GetContentRegionAvail().x - gap_x) * 0.5f);
                const float link_h = 28.0f;

                auto link_btn = [&](const char* label, const char* url) {
                    if (ImGui::Button(label, ImVec2(link_w, link_h))) {
                        open_external_url(url);
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        ImGui::SetTooltip("%s", url);
                    }
                };

                link_btn("Repositório no GitHub",           kRepoUrl);
                ImGui::SameLine(0.0f, gap_x);
                link_btn("Releases / Downloads",            kReleasesUrl);

                link_btn("Relatar Problema (Issues)",       kIssuesUrl);
                ImGui::SameLine(0.0f, gap_x);
                link_btn("Instagram (@pedroinfonotebooks)", kInstagramUrl);
            }

            // -----------------------------------------------------------------
            // Rodapé
            // -----------------------------------------------------------------
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            float rem_x = ImGui::GetContentRegionAvail().x;
            if (rem_x > close_w) {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem_x - close_w));
            }
            if (ImGui::Button("Fechar", ImVec2(close_w, 0.0f))) {
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        float avail_x = ImGui::GetContentRegionAvail().x;
        if (avail_x > close_w) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail_x - close_w));
        }
        if (ImGui::Button("Fechar", ImVec2(close_w, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // =========================================================================
    // 4. STARTUP UPDATE AVAILABLE MODAL (Non-intrusive, shown once per session)
    // =========================================================================
    {
        const UpdateInfo upd = updater.snapshot();
        if (!st.startup_update_prompt_done) {
            if (upd.status == UpdateStatus::UpdateAvailable && upd.from_startup) {
                const bool other_modal_active =
                    ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) ||
                    st.open_unlock_req || st.open_smart_req || st.open_settings_req;
                if (!test_running && !other_modal_active) {
                    st.startup_update_prompt_done = true;
                    ImGui::OpenPopup("Atualização disponível");
                }
            } else if (upd.status == UpdateStatus::UpToDate || upd.status == UpdateStatus::Error) {
                // Startup check finished without an available update -> never trigger startup modal later
                st.startup_update_prompt_done = true;
            }
        }

        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(455.0f, 0.0f), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowTitleAlign, ImVec2(0.5f, 0.5f));
        bool update_open = ImGui::BeginPopupModal(
            "Atualização disponível", nullptr,
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::PopStyleVar();
        if (update_open) {
            const ImGuiIO& io = ImGui::GetIO();
            ImFont* title_font = (io.Fonts && io.Fonts->Fonts.Size >= 2 && io.Fonts->Fonts[1])
                                     ? io.Fonts->Fonts[1] : ImGui::GetFont();
            ImFont* desc_font  = (io.Fonts && io.Fonts->Fonts.Size >= 3 && io.Fonts->Fonts[2])
                                     ? io.Fonts->Fonts[2] : ImGui::GetFont();
            ImFont* brand_font = (io.Fonts && io.Fonts->Fonts.Size >= 5 && io.Fonts->Fonts[4])
                                     ? io.Fonts->Fonts[4] : title_font;

            const std::string cur_ver = !upd.current_version.empty()
                                            ? upd.current_version
                                            : SemVer::current().to_vstring();
            const std::string new_ver = !upd.latest_version.empty()
                                            ? upd.latest_version
                                            : std::string("nova versão");

            ImGui::Spacing();

            // Version transition highlight card: vX.Y.Z  →  vA.B.C
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ThemeColors::bg_card);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
            if (ImGui::BeginChild("##StartupUpdateVersionCard", ImVec2(0.0f, 0.0f),
                                  ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                                  ImGuiWindowFlags_NoScrollbar)) {
                const char* arrow = "   \xE2\x86\x92   "; // "   →   "
                const ImVec2 cur_px   = title_font->CalcTextSizeA(title_font->FontSize, FLT_MAX, 0.0f, cur_ver.c_str());
                const ImVec2 arrow_px = title_font->CalcTextSizeA(title_font->FontSize, FLT_MAX, 0.0f, arrow);
                const ImVec2 new_px   = brand_font->CalcTextSizeA(brand_font->FontSize, FLT_MAX, 0.0f, new_ver.c_str());
                const float total_w   = cur_px.x + arrow_px.x + new_px.x;
                const float avail_w   = ImGui::GetContentRegionAvail().x;
                const float start_x   = ImGui::GetCursorPosX() + std::max(0.0f, (avail_w - total_w) * 0.5f);
                const float start_y   = ImGui::GetCursorPosY();
                const float row_h     = std::max(cur_px.y, new_px.y);

                ImGui::SetCursorPos(ImVec2(start_x, start_y + std::max(0.0f, (row_h - cur_px.y) * 0.60f)));
                ImGui::PushFont(title_font);
                ImGui::TextColored(ThemeColors::text_muted, "%s", cur_ver.c_str());
                ImGui::SameLine(0.0f, 0.0f);
                ImGui::SetCursorPosY(start_y + std::max(0.0f, (row_h - arrow_px.y) * 0.60f));
                ImGui::TextColored(ThemeColors::accent_cyan, "%s", arrow);
                ImGui::PopFont();

                ImGui::SameLine(0.0f, 0.0f);
                ImGui::SetCursorPosY(start_y + std::max(0.0f, (row_h - new_px.y) * 0.50f));
                ImGui::PushFont(brand_font);
                ImGui::TextColored(ThemeColors::accent_green, "%s", new_ver.c_str());
                ImGui::PopFont();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();

            ImGui::Spacing();
            ImGui::TextWrapped("Uma nova versão oficial do MonkeyDisk está disponível no GitHub. Deseja abrir a página de download agora?");

            ImGui::Spacing();
            ImGui::PushFont(desc_font);
            ImGui::PushStyleColor(ImGuiCol_Text, ThemeColors::text_muted);
            ImGui::TextWrapped("O pacote oficial (.zip) inclui o executável atualizado, guia de uso e notas completas da versão.");
            ImGui::PopStyleColor();
            ImGui::PopFont();

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // Footer buttons: [Atualizar] (primary emerald) on the left, [Continuar] (neutral) on the right
            const float update_btn_w   = 130.0f;
            const float continue_btn_w = 115.0f;
            const float btn_h          = 28.0f;

            ImGui::PushStyleColor(ImGuiCol_Button,        lt_bg(ImVec4(0.11f, 0.56f, 0.30f, 1.0f)));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, lt_bg(ImVec4(0.15f, 0.68f, 0.37f, 1.0f)));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive,  lt_bg(ImVec4(0.09f, 0.48f, 0.25f, 1.0f)));
            ImGui::PushStyleColor(ImGuiCol_Border,        lt_bd(ImVec4(0.15f, 0.72f, 0.38f, 0.90f)));
            if (ImGui::Button("Atualizar", ImVec2(update_btn_w, btn_h))) {
                const std::string target_url = is_trusted_release_url(upd.release_url)
                                                   ? upd.release_url
                                                   : std::string(kLatestReleaseUrl);
                open_external_url(target_url);
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::SetTooltip("Abrir página oficial da Release no navegador padrão.");
            }
            ImGui::PopStyleColor(4);

            ImGui::SameLine();
            float rem_x = ImGui::GetContentRegionAvail().x;
            if (rem_x > continue_btn_w) {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem_x - continue_btn_w));
            }
            if (ImGui::Button("Continuar", ImVec2(continue_btn_w, btn_h))) {
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }

            ImGui::EndPopup();
        }
    }

    return act;
}

} // namespace md::ui
