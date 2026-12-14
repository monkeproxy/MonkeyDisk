# MonkeyDisk v2.0.0

**Ferramenta portátil (executável único, sem instalação) de diagnóstico de bancada especializada em SSDs SATA e NVMe para Windows 10/11 e ambientes WinPE x64.**

Desenvolvida do zero em **C++20 + Dear ImGui + ImPlot + DirectX 11 (com fallback WARP)** para reunir, em uma única interface rápida e objetiva, os principais recursos de análise de desempenho, latência, telemetria e integridade de SSDs.

> ⬇️ **Baixar pronto para usar (Windows 10/11 e WinPE x64 — sem instalar e sem compilar):**
> - 👉 **[Baixar `MonkeyDisk.exe` (Download direto em 1 clique)](https://github.com/monkeproxy/MonkeyDisk/releases/latest/download/MonkeyDisk.exe)**
> - 📦 **[Ver página da versão mais recente (`.exe`, `.zip` com manual e novidades)](https://github.com/monkeproxy/MonkeyDisk/releases/latest)**
>
> *(Não clique em "Code → Download ZIP" se você só quer usar o programa — aquele botão baixa apenas o código-fonte.)*
>
> 📖 **Documentação completa:** consulte o [Guia de Uso (`docs/GUIA_DE_USO.md`)](docs/GUIA_DE_USO.md) para aprender a operar todos os modos de teste e interpretar cada gráfico, cor e alerta.

---

## Principais Recursos

- **100% Portátil (Executável Único):** `MonkeyDisk.exe` roda direto de um pendrive (inclusive em ambientes WinPE x64 sem WebView2 e sem driver de GPU dedicado, via fallback DX11 WARP) e não grava arquivos `.ini` ou de configuração no PC analisado.
- **Modo Claro e Modo Escuro (`☼` / `☾`):** alternância em tempo real pela barra superior. O Modo Claro oferece alto contraste para telas escuras, reflexivas ou em ângulo desfavorável, preservando integralmente as cores funcionais de diagnóstico.
- **Detecção Automática de Interface:** identifica **NVMe**, **SATA**, **NVMe via USB** e **SATA via USB** (com aviso de banda limitada pela ponte USB) e ajusta os limiares de latência automaticamente.
- **Performance Chart Unificado (`Tempo Real` ↔ `Geral`):** curva de velocidade em tempo real com escalas de osciloscópio (`1.5s/div` a `6s/div`), camadas clicáveis de **Latência**, **Jitter** e **Ruído SO**, detecção de áreas **TRIM** e visão **Geral (`0% → 100%`)**.
- **Timing Map de Alta Densidade (`80 × 22` = 1.760 blocos) + Minimapa Global:** modos **Tempo Real** (fluxo contínuo 1:1) e **Geral (`0% → 100%`)**, 7 faixas coloridas de latência/erro/TRIM e seleção interativa para **Testar seleção** em regiões problemáticas.
- **Telemetria Viva & S.M.A.R.T. Completo:** leitura nativa de **NVMe Health Log** e **ATA/SAT S.M.A.R.T.** (temperatura com detector de sensor térmico real, saúde, spare, uso, TBW e alertas rápidos como `Cabo/CRC` e `Quedas`).
- **Modo Seguro & Modo Bancada:** inicia sempre em **Modo Seguro (Somente Leitura)** com **bloqueio permanente** no disco do Windows (`C:`), WinPE (`X:`) e pendrive do próprio aplicativo. Testes destrutivos (*Ciclo Completo: Escrita → Integridade → TRIM* e *Transição Cache SLC → NAND Nativa*) exigem desbloqueio explícito com código aleatório.

---

## Como Executar

1. Baixe o executável `MonkeyDisk.exe` (ou o pacote `.zip`) na página de **Releases**.
2. Execute `MonkeyDisk.exe` (o aplicativo solicita elevação como **Administrador** automaticamente via manifesto UAC).

---

## Como Compilar

O repositório já inclui as dependências necessárias em `third_party/` (Dear ImGui e ImPlot, com suas respectivas licenças MIT).

### Cross-Compile no Linux → Windows x64 (MinGW-w64)

```bash
cmake -B build -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc \
  -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++ \
  -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres
cmake --build build -j
```

### Windows nativo (MSVC + CMake)

```powershell
cmake -B build
cmake --build build --config Release
```

---

## Estrutura do Projeto

```text
├── assets/                   # Manifesto UAC/DPI, ícone e resource.rc
├── docs/                     # Documentação detalhada (Guia de Uso)
├── third_party/              # Dear ImGui e ImPlot (fontes essenciais + licenças MIT)
└── src/
    ├── main.cpp              # Janela Win32 + DX11 (HW -> WARP) + orquestrador
    ├── core/
    │   ├── types.h           # Tipos compartilhados, enums e limiares
    │   ├── device/           # Enumeração de discos, SATA/NVMe/USB e proteções SO/WinPE
    │   ├── telemetry/        # NVMe Health Log nativo + ATA/SAT S.M.A.R.T. + detector térmico
    │   ├── safety/           # Trava Modo Seguro, código aleatório, limpeza/formatação e TRIM
    │   ├── metrics/          # Ring buffers 25Hz, Timing Map, Jitter e queda SLC->NAND
    │   └── io_engine/        # Motor Overlapped QD1..16 com VirtualAlloc e QPC (µs)
    │       └── modes/        # Modos plugáveis (SeqRead, RandFTL, SafeMixed, FullBench, SLC)
    └── ui/
        ├── theme.h           # Temas Claro/Escuro e paleta de latência
        ├── top_bar/          # Barra superior de operações, seletor de disco e controles de segurança
        ├── sidebar/          # Ficha viva do SSD (telemetria, S.M.A.R.T. e informações do disco)
        ├── perf_chart/       # Gráfico de performance unificado (Tempo Real / Geral)
        ├── timing_map/       # Grade de alta densidade + minimapa + filtro TRIM + tooltips
        └── modals/           # Modais de desbloqueio destrutivo, S.M.A.R.T. completo e configurações
```

---

## Licença

Distribuído sob a licença **GNU General Public License v3.0 (GPL-3.0)** — consulte o arquivo [LICENSE](LICENSE) para detalhes.

As bibliotecas de terceiros incluídas em `third_party/` (**Dear ImGui** e **ImPlot**) permanecem sob suas respectivas licenças **MIT**.
