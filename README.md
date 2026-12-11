# MonkeyDisk v2.0 (preview) — Diagnóstico Avançado para SSDs SATA e NVMe

Ferramenta portátil (executável único, sem instalação) inspirada na abordagem visual do PC-3000 Disk Analyzer e reconstruída do zero em **C++20 + Dear ImGui + ImPlot + DirectX 11 (com fallback WARP)** para diagnóstico moderno de **SSDs SATA e NVMe** no **Windows 10/11** e no **Sergei Strelec Win10PE x64**.

---

## Principais Recursos da v2.0

- **Modo Claro / Modo Escuro (novo na v2.0):** botão pílula **☼ / ☾** na barra superior (à esquerda do escudo) alterna o tema em tempo real. O Modo Claro foi desenhado para telas escuras, reflexivas ou em ângulo ruim: fundo branco, cards cinza-claros com bordas escuras, textos em tons escuros de alto contraste e as cores funcionais (latência, TRIM, alertas, temperatura, saúde) preservadas.
- **100% Portátil (Executável Único):** `MonkeyDisk.exe` roda direto do pendrive (inclusive Sergei Strelec Win10PE x64 sem WebView2 e sem driver de GPU dedicado, via fallback DX11 WARP) e não grava arquivos de configuração no PC do cliente.
- **Barra Superior de Comando (800×600 mínimo) & Notificações Flutuantes:** fundo destacado, título **MonkeyDisk** em destaque com versão discreta, seletor de disco na largura ideal, botões discretos de **Atualizar** (*Hot-plug*) e **Configurações** (hospedando **Limiares** com botões **Padrão**, **Salvar** condicional e **Fechar**), botões pílula fixos de **Modo Seguro (Escudo)** e **Liberar Modo Bancada (Cadeado Aberto)**, controles de bloco (`4 KB`–`1 MB`) e fila (`QD 1`–`16`), além de notificações flutuantes no canto inferior direito com auto-fechamento e botão de dispensa rápida.
- **Detecção Automática de Interface:** identifica **NVMe**, **SATA**, **NVMe via USB** e **SATA via USB** (com aviso de banda limitada pela ponte USB), ajustando automaticamente os limiares do mapa.
- **Performance Chart Unificado (`Tempo Real` ↔ `Geral`):**
  1. **Tempo Real:** curva principal de velocidade com barra transversal estilo Windows 11, auto-zoom dinâmico pela janela visível, 5 escalas de osciloscópio por quadrante (`1.5s/div` até `6s/div` = `15s..60s`), escala de latência `100ms`/`Auto`, **botões pílula clicáveis** para **Latência**, **Jitter** e **Ruído SO**, faixa discreta azul-ardósia para áreas **TRIM**, além da **barra de pílulas coloridas** (Status, Progresso + Tempo ativo, Velocidade Média real + Pico, Latência Mediana + Máxima).
  2. **Geral (`0% → 100%`):** visão completa do disco com barra de velocidade ao vivo.
- **Timing Map de Alta Densidade (`80 × 22` = 1.760 blocos) + Minimapa Global no rodapé:**
  - **Modo `Tempo Real` (padrão — igual ao PC-3000 DiskAnalyzer):** cada bloquinho representa **1:1 o bloco de leitura (`128 KB` / 256 setores por padrão)**, com cursor vivo acompanhando cada deslizamento automático de meia tela (sem scrollbar e com uso fixo de apenas 8 KB para histórico acumulado).
  - **Modo `Geral` (`0% → 100%`):** alternável com 1 clique no cabeçalho sem parar o teste, exibindo o disco inteiro em `1.760` blocos de alta resolução.
  - Cabeçalho com título **`TIMING MAP`**, alternador **`Tempo Real` ↔ `Geral`** e **7 pílulas coloridas** (`< 0,5 ms` até `>= 20 ms`, `Err` e `TRIM`).
  - **Minimapa Global (`0–100%`) + botão único `Testar seleção`** integrados na base do Timing Map, com indicador ciano mostrando a janela ativa do fluxo em tempo real e escurecimento das áreas fora da seleção durante retestes.
- **Telemetria Viva & Verificação de Sensor Térmico Real:** lê **NVMe Health Log nativo** e **ATA/SAT S.M.A.R.T.** em tempo real (temperatura, horas de uso, TBW, saúde, erros) e monitora variação sob carga para indicar se o sensor térmico é real ou possivelmente fixo/simulado.
- **Modo Seguro & Proteção contra Acidentes:**
  - Inicia sempre em **Modo Seguro (Somente Leitura)**.
  - **Bloqueio permanente** no disco do Windows em execução (`C:`), RAMDisk do WinPE (`X:`) e no próprio pendrive onde `MonkeyDisk.exe` está rodando (protegendo o pendrive do Strelec).
  - **Testes Destrutivos de Bancada** (*Ciclo Completo: Escrita Não-Compressível → Leitura Integridade → TRIM* e *Transição Cache SLC → NAND Nativa*) exigem desbloqueio com **código aleatório** exibindo Modelo + Serial + Capacidade + Partições, com limpeza/formatação interna opcional e retorno automático ao Modo Seguro ao trocar de disco.

---

## Como Executar

1. Extraia o `.zip` (ou copie apenas `MonkeyDisk.exe` para o seu pendrive de ferramentas / Sergei Strelec).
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
        ├── theme.h           # Tema escuro técnico e paleta de latência
        ├── top_bar/          # Barra superior de operações e badges de segurança
        ├── sidebar/          # Ficha viva do SSD e painel expansível futuro
        ├── perf_chart/       # 3 modos de gráfico + minimapa + seleção de reteste
        ├── timing_map/       # Grade de alta performance + filtro TRIM + tooltips
        └── modals/           # Modal de desbloqueio destrutivo, S.M.A.R.T. e limiares
```

## Como Recompilar (Cross-Compile Linux → Windows x64 via MinGW-w64)

```bash
cmake -B build -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc \
  -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++ \
  -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres
cmake --build build -j
```
