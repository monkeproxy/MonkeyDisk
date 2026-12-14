# MonkeyDisk v2.0 — Diagnóstico Avançado para SSDs SATA e NVMe

Ferramenta portátil (executável único, sem instalação) desenvolvida do zero em **C++20 + Dear ImGui + ImPlot + DirectX 11 (com fallback WARP)** para reunir, em uma única interface, os principais recursos de diagnóstico de bancada voltados especificamente para **SSDs SATA e NVMe** no **Windows 10/11** e em ambientes **WinPE x64**.

---

## Principais Recursos da v2.0

- **Modo Claro / Modo Escuro:** botão pílula **☼ / ☾** na barra superior (à esquerda do escudo) alterna o tema em tempo real. O Modo Claro foi projetado para boa visibilidade em telas escuras, reflexivas ou em ângulo desfavorável, combinando fundo claro (`#EEF2F6`), cards brancos (`#FFFFFF`) com bordas suaves (`#CBD5E1`), textos de alto contraste e preservação integral das cores funcionais (latência, TRIM, alertas, temperatura e saúde).
- **100% Portátil (Executável Único):** `MonkeyDisk.exe` roda direto de um pendrive (inclusive em ambientes WinPE x64 sem WebView2 e sem driver de GPU dedicado, via fallback DX11 WARP) e não grava arquivos de configuração no PC analisado.
- **Barra Superior de Comando (800×600 mínimo) & Notificações Flutuantes:** título **MonkeyDisk** com versão discreta, seletor de disco com badges de mídia/interface/proteção, botões de **Atualizar** (*Hot-plug*) e **Configurações** (com ajuste de parâmetros de teste, botões **Salvar**, **Padrão** e **Fechar**), alternador de tema (**☼ / ☾**), botões pílula fixos de **Modo Seguro (Escudo)** e **Liberar Modo Bancada (Cadeado)**, controles de bloco (`4 KB`–`1 MB`) e fila (`QD 1`–`16`), além de notificações flutuantes no canto inferior direito com auto-fechamento e dispensa rápida.
- **Detecção Automática de Interface:** identifica **NVMe**, **SATA**, **NVMe via USB** e **SATA via USB** (com aviso de banda limitada pela ponte USB), ajustando automaticamente os limiares do mapa.
- **Performance Chart Unificado (`Tempo Real` ↔ `Geral`):**
  1. **Tempo Real:** curva principal de velocidade com linha rastreadora horizontal, auto-zoom dinâmico pela janela visível, 5 escalas de osciloscópio por quadrante (`1.5s/div` até `6s/div` = `15s..60s`), escala de latência `100ms`/`Auto`, **botões pílula clicáveis** para **Latência**, **Jitter** e **Ruído SO**, faixa discreta azul-ardósia para áreas **TRIM**, além da **barra de pílulas coloridas** (Status, Progresso + Tempo ativo, Velocidade Média real + Pico, Latência Mediana + Máxima).
  2. **Geral (`0% → 100%`):** visão completa do disco com barra de velocidade ao vivo.
- **Timing Map de Alta Densidade (`80 × 22` = 1.760 blocos) + Minimapa Global no rodapé:**
  - **Modo `Tempo Real` (padrão):** cada bloquinho representa **1:1 o bloco de leitura (`128 KB` / 256 setores por padrão)**, com cursor vivo acompanhando cada deslizamento automático de meia tela (sem scrollbar e com uso fixo de memória para histórico acumulado).
  - **Modo `Geral` (`0% → 100%`):** alternável com 1 clique no cabeçalho sem parar o teste, exibindo o disco inteiro em `1.760` blocos de alta resolução.
  - Cabeçalho com título **`TIMING MAP`**, alternador **`Tempo Real` ↔ `Geral`** e **7 pílulas coloridas** (`< 0,5 ms` até `>= 20 ms`, `Err` e `TRIM`).
  - **Minimapa Global (`0–100%`) + botão único `Testar seleção`** integrados na base do Timing Map, com indicador da janela ativa do fluxo em tempo real e destaque da faixa selecionada durante retestes.
- **Telemetria Viva & Verificação de Sensor Térmico Real:** lê **NVMe Health Log nativo** e **ATA/SAT S.M.A.R.T.** em tempo real (temperatura, horas de uso, TBW, saúde, erros) e monitora variação sob carga para indicar se o sensor térmico é real ou possivelmente fixo/simulado.
- **Modo Seguro & Proteção contra Acidentes:**
  - Inicia sempre em **Modo Seguro (Somente Leitura)**.
  - **Bloqueio permanente** no disco do Windows em execução (`C:`), RAMDisk do WinPE (`X:`) e no próprio pendrive onde `MonkeyDisk.exe` está rodando.
  - **Testes Destrutivos de Bancada** (*Ciclo Completo: Escrita Não-Compressível → Leitura Integridade → TRIM* e *Transição Cache SLC → NAND Nativa*) exigem desbloqueio com **código aleatório** exibindo Modelo + Serial + Capacidade + Partições, com limpeza/formatação interna opcional e retorno automático ao Modo Seguro ao trocar de disco.

---

## Como Executar

1. Extraia o `.zip` (ou copie apenas `MonkeyDisk.exe` para o seu pendrive de ferramentas / WinPE).
2. Execute `MonkeyDisk.exe` (o aplicativo já solicita elevação como **Administrador** automaticamente via manifesto UAC).

---

## Arquitetura Modular do Projeto

```text
├── assets/                   # Manifesto UAC/DPI, ícone e resource.rc
├── third_party/              # Dear ImGui e ImPlot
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

## Como Recompilar (Cross-Compile Linux → Windows x64 via MinGW-w64)

```bash
cmake -B build -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc \
  -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++ \
  -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres
cmake --build build -j
```
