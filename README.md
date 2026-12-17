<div align="center">

<img src="docs/images/logo.png" alt="Logo MonkeyDisk" width="112" />

# MonkeyDisk

**Diagnóstico portátil avançado para SSDs SATA e NVMe em Windows 10/11 e ambientes WinPE x64.**

[![Versão](https://img.shields.io/github/v/release/monkeproxy/MonkeyDisk?label=vers%C3%A3o&color=0369A1&style=flat-square)](https://github.com/monkeproxy/MonkeyDisk/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/monkeproxy/MonkeyDisk/total?label=downloads&color=15803D&style=flat-square)](https://github.com/monkeproxy/MonkeyDisk/releases)
[![Plataforma](https://img.shields.io/badge/plataforma-Windows%2010%2F11%20%7C%20WinPE%20x64-0F172A?style=flat-square)](#download)
[![Linguagem](https://img.shields.io/badge/C%2B%2B-20%20%7C%20DirectX%2011-B45309?style=flat-square)](#desenvolvedores)
[![Licença](https://img.shields.io/badge/licen%C3%A7a-GPL--3.0-475569?style=flat-square)](LICENSE)

<br />

[![Baixar MonkeyDisk](https://img.shields.io/badge/%E2%AC%87%EF%B8%8F_Baixar_MonkeyDisk_Pronto_para_Usar_(ZIP)-15803D?style=for-the-badge)](https://github.com/monkeproxy/MonkeyDisk/releases/latest)

<br />

[Download](#download) • [Interface](#interface) • [Principais Funções](#funcoes) • [Modos de Teste](#modos) • [Guia Completo](docs/GUIA_DE_USO.md) • [Compilar](#desenvolvedores)

</div>

---

<a id="interface"></a>
## 🖥️ Interface (Modo Escuro & Modo Claro)

Alterne entre **Modo Escuro** e **Modo Claro** em tempo real pelo botão **`☼` / `☾`** na barra superior — projetado para manter leitura nítida até em telas escuras, reflexivas ou em ângulos desfavoráveis na bancada, sem alterar as cores funcionais de diagnóstico.

<table>
  <tr>
    <td align="center" width="50%">
      <a href="docs/images/screenshot_dark.png">
        <img src="docs/images/screenshot_dark.png" alt="MonkeyDisk em Modo Escuro" />
      </a>
      <br />
      <sub><strong>🌙 Modo Escuro (Padrão)</strong></sub>
    </td>
    <td align="center" width="50%">
      <a href="docs/images/screenshot_light.png">
        <img src="docs/images/screenshot_light.png" alt="MonkeyDisk em Modo Claro" />
      </a>
      <br />
      <sub><strong>☀️ Modo Claro (Alto Contraste)</strong></sub>
    </td>
  </tr>
</table>

---

## 💡 Por que usar o MonkeyDisk?

O **MonkeyDisk** foi desenvolvido em **C++20 + Dear ImGui + ImPlot + DirectX 11** para reunir, em um único executável portátil, tudo o que técnicos precisam para diagnosticar SSDs com rapidez e segurança:

| Diferencial | Na prática |
| :--- | :--- |
| **📦 100% Portátil** | Executável único sem instalação e sem gravar arquivos `.ini` no PC do cliente. |
| **⚡ Roda em WinPE x64** | Usa DirectX 11 com fallback automático para software (**WARP**), funcionando mesmo sem driver de vídeo dedicado. |
| **🛡️ Seguro por Padrão** | Sempre inicia em **Modo Seguro (Somente Leitura)** com bloqueio permanente em `C:` (SO), `X:` (WinPE) e no pendrive do próprio app. |
| **🎯 Especializado em SSDs** | Limiares sub-milissegundo, filtro automático de áreas **TRIM**, detecção de **Ruído do SO** e verificação de sensor térmico real. |

---

<a id="funcoes"></a>
## 🚀 Principais Funções

- **📊 Gráfico de Performance Unificado (`Tempo Real` ↔ `Geral`):**
  - Curva de velocidade em tempo real com linha rastreadora horizontal, auto-zoom dinâmico e visualização temporal em 5 escalas (baseada em visualização de osciloscópio) (`1.5s/div` até `6s/div`).
  - Camadas clicáveis independentes para **Latência** e **Ruído do SO** (para identificar interferência externa do Windows e evitar falsos positivos), além de faixas indicando áreas **TRIM**.
  - Visão **Geral (`0% → 100%`)** consolidada ao longo de toda a capacidade do SSD com sobreposição de até 3 passadas de reteste.

- **🟩 Timing Map de Alta Densidade (`80 × 22` = 1.760 blocos) + Minimapa Global:**
  - **Modo `Tempo Real`:** fluxo contínuo `1:1` por bloco lido (`128 KB` por padrão), com deslizamento automático de meia tela e uso fixo de memória.
  - **Modo `Geral`:** mapeamento proporcional de `0%` a `100%` do disco inteiro em 1 clique, sem precisar parar o teste.
  - Classificação em **7 faixas visuais** (`Ótimo`, `Bom`, `Atraso leve`, `Atraso moderado`, `Lentidão severa`, `Erro / Bad Block` e `TRIM`), tooltips completos por bloco e seleção interativa (**`Testar seleção`**) para retestar regiões problemáticas.

- **🌡️ Telemetria Viva, Uso Estimado & S.M.A.R.T. Completo:**
  - Leitura nativa de **NVMe Health Log** e **ATA/SAT S.M.A.R.T.** em tempo real: temperatura (atual e pico), saúde, *Available Spare*, total gravado/lido (`TBW`) e card unificado **`USO | LIGADO`** com **estimativa adaptativa de tempo real de uso (`Uso estimado`)** baseada no perfil inferido por horas/ciclo (`Power-On Hours` ÷ `Power Cycle Count`).
  - **Detector de Sensor Térmico (`Real` / `Fixo?`):** monitora variação térmica sob carga para sinalizar sensores congelados ou simulados.
  - **Alertas rápidos clicáveis** (como `Cabo/CRC`, `Quedas`, `Bad Blocks`), tabela S.M.A.R.T. completa com filtro *Apenas Alertas* e opção **`Pausar SMART no teste`** para controladores sensíveis.

- **🔍 Interpretação de Hardware, Especificação Nativa & Interface em Operação:**
  - Separa claramente a **Especificação nativa do SSD** (capacidade máxima suportada em PCIe `Gen 1`–`Gen 6` com pistas/banda teórica ou `SATA I/II/III` via `IDENTIFY DEVICE`) da **Interface atualmente em operação** (link PCIe negociado no slot, tunelamento **USB4 / Thunderbolt**, taxa SATA negociada ou velocidade real da porta USB: `USB 1.1`, `2.0`, `3.2 Gen 1` 5 Gbps, `Gen 2` 10 Gbps e `Gen 2x2` 20 Gbps).
  - Exibe **pílula rápida de geração PCIe (`Gen 1`–`Gen 6`)** ao lado de `NVMe` no card de informações, destaca automaticamente links rebaixados ou gargalos de porta/adaptador em âmbar, diferencia **SSDs** de **HDs mecânicos** e ajusta automaticamente os limiares do Timing Map.

- **⚙️ Personalização & Hot-Plug:**
  - Atualização da lista de discos sem fechar o programa, ajuste de **Bloco** (`4 KB` a `1 MB`), fila **QD** (`QD 1` a `QD 16`) e personalização dos parâmetros/limiares de teste no menu **Configurações**.

- **🔄 Sobre o MonkeyDisk & Atualizações (Automática e Manual):**
  - Seção dedicada **Sobre o MonkeyDisk** dentro de **Configurações** reunindo versão instalada, geração (*Little Punch*), licença **GPL-3.0**, backend DirectX 11 ativo (`DX11 HW` / `WARP`), links oficiais do projeto e **verificação manual de atualizações** sob demanda.
  - **Verificação automática ao iniciar:** consulta silenciosamente em segundo plano a última Release estável no GitHub (carregando `winhttp.dll` dinamicamente para preservar as 9 DLLs nativas e funcionar sem avisos offline ou em WinPE x64), exibindo um modal não intrusivo (**Atualizar** / **Continuar**) e badge discreto no card **Sobre** quando houver versão mais recente.

---

<a id="modos"></a>
## 🧪 Modos de Teste

| Modo de Teste | Categoria | Destrutivo? | Quando usar |
| :--- | :--- | :---: | :--- |
| **Leitura Sequencial (Filtro TRIM)** | 🛡️ Modo Seguro | Não | Triagem rápida do SSD inteiro medindo velocidade, latência e isolando áreas vazias/TRIM. |
| **Leitura Aleatória / FTL** | 🛡️ Modo Seguro | Não | Estressar a tabela de tradução (FTL) e expor travamentos/engasgos sem gravar nada no disco. |
| **Teste Misto Seguro (Arquivo Temp.)** | 🛡️ Modo Seguro | Não | Avaliar leitura e escrita simultâneas apenas no espaço livre (remove o arquivo temporário ao final). |
| **Testar Seleção** | 🛡️ Modo Seguro | Não | Retestar repetidamente uma faixa específica marcada no Timing Map, Minimapa ou Gráfico Geral. |
| **Ciclo Completo (Escrita → Integridade → TRIM)** | 🔥 Modo Bancada | **Sim** | Validar integridade byte a byte (detecta SSDs falsificados/corrompidos) e limpar com TRIM. |
| **Transição Cache SLC → NAND Nativa** | 🔥 Modo Bancada | **Sim** | Gravação contínua para esgotar o cache SLC e expor a velocidade real da NAND nativa e *thermal throttling*. |

> [!WARNING]
> Os testes do **Modo Bancada** apagam **todos os dados** do SSD selecionado. Por segurança, exigem desbloqueio explícito pelo botão de **Cadeado** com conferência de Modelo/Serial/Partições e digitação de um código aleatório — e são **permanentemente bloqueados** em discos do Windows (`C:`), WinPE (`X:`) e no pendrive do próprio aplicativo.

---

<a id="download"></a>
## ⬇️ Download e Como Usar

1. Acesse a [**página da versão mais recente (Releases)**](https://github.com/monkeproxy/MonkeyDisk/releases/latest) e baixe o arquivo **`MonkeyDisk_v2.2.0.zip`**.
2. Extraia o pacote (ou copie apenas `MonkeyDisk.exe` para o seu pendrive de ferramentas / WinPE).
3. Dê um duplo clique em **`MonkeyDisk.exe`** e aceite a permissão de **Administrador**.

> [!TIP]
> **Novo por aqui?**
> - Se você só quer **usar o programa**, baixe sempre pela página de [**Releases**](https://github.com/monkeproxy/MonkeyDisk/releases/latest) — **não** use o botão verde `Code → Download ZIP` (ele baixa apenas o código-fonte).
> - Leia o [**Guia de Uso Completo (`docs/GUIA_DE_USO.md`)**](docs/GUIA_DE_USO.md) para entender todos os gráficos, tabela de cores/limiares, alertas S.M.A.R.T. e dicas práticas de bancada.

> [!NOTE]
> A elevação como **Administrador** é obrigatória no Windows para leitura direta de setores (I/O em baixo nível), comandos NVMe Health Log e atributos ATA/SAT S.M.A.R.T. O programa **não** instala serviços nem cria arquivos de configuração na máquina analisada.

---

<a id="desenvolvedores"></a>
## 🛠️ Para Desenvolvedores

O repositório já inclui as dependências essenciais em `third_party/` (**Dear ImGui** e **ImPlot**, com suas licenças MIT originais) — basta clonar e compilar.

<details>
<summary><strong>⚙️ Como compilar do zero (Linux Cross-Compile &amp; Windows MSVC)</strong></summary>

### Cross-Compile no Linux → Windows x64 (MinGW-w64)

```bash
git clone https://github.com/monkeproxy/MonkeyDisk.git
cd MonkeyDisk

cmake -B build -G Ninja -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc \
  -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++ \
  -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres
cmake --build build -j
```

*(O executável resultante vincula-se estaticamente às bibliotecas do compilador e depende apenas das 9 DLLs nativas do Windows: `ADVAPI32`, `D3DCOMPILER_47`, `GDI32`, `KERNEL32`, `SHELL32`, `USER32`, `d3d11`, `dwmapi` e `msvcrt`.)*

### Windows Nativo (MSVC + CMake)

```powershell
git clone https://github.com/monkeproxy/MonkeyDisk.git
cd MonkeyDisk

cmake -B build
cmake --build build --config Release
```

</details>

<details>
<summary><strong>🗂️ Arquitetura Modular do Projeto</strong></summary>

```text
├── .github/workflows/        # Automação de build e empacotamento de Releases (GitHub Actions)
├── assets/                   # Manifesto UAC/DPI, ícone (monkeydisk.ico) e resource.rc
├── docs/                     # Guia de Uso completo e capturas de tela
├── third_party/              # Dear ImGui (Win32 + DX11) e ImPlot + licenças MIT
└── src/
    ├── main.cpp              # Janela Win32 + DX11 (HW -> WARP) + orquestrador principal
    ├── core/
    │   ├── types.h           # Tipos compartilhados, limiares NVMe/SATA, formatação de link e estimativa de uso real
    │   ├── device/           # Enumeração de discos, sondagem user-mode PCIe/USB4/USB/SATA e proteções SO/WinPE
    │   ├── telemetry/        # NVMe Health Log nativo + ATA/SAT S.M.A.R.T. + detector térmico
    │   ├── safety/           # Trava Modo Seguro, código aleatório, limpeza/formatação e TRIM
    │   ├── metrics/          # Ring buffers 25Hz, Timing Map, latência e queda SLC -> NAND
    │   ├── updater/          # Verificação assíncrona de Releases no GitHub (winhttp.dll dinâmico + SemVer)
    │   └── io_engine/        # Motor Overlapped QD1..16 com VirtualAlloc e QPC (µs)
    │       └── modes/        # Modos plugáveis (SeqRead, RandFTL, SafeMixed, FullBench, SLC)
    └── ui/
        ├── theme.h           # Temas Claro/Escuro e paleta de latência
        ├── top_bar/          # Barra superior, seletor de disco, tema e travas de segurança
        ├── sidebar/          # Painel lateral de telemetria, S.M.A.R.T. e informações do disco
        ├── perf_chart/       # Gráfico de performance unificado (Tempo Real / Geral)
        ├── timing_map/       # Grade 80x22 + minimapa global + filtro TRIM + tooltips
        └── modals/           # Modais de desbloqueio destrutivo, S.M.A.R.T., configurações, Sobre e atualizações
```

</details>

---

## 🐒 Versões & Codinomes

Cada grande versão do **MonkeyDisk** carrega o codinome de um macaco que marcou a história:

- **`v2.0.0` — Little Punch:** *dedicada à memória do pequeno Punch, cuja história de resiliência e afeto emocionou o mundo.*

---

## 🤝 Apoie o Projeto, Créditos & Licença

- **Autor & Contato:** gostou do MonkeyDisk? Acompanhe o projeto e novidades no Instagram:  
  [![Instagram](https://img.shields.io/badge/Instagram-@pedroinfonotebooks-E4405F?style=flat-square&logo=instagram&logoColor=white)](https://instagram.com/pedroinfonotebooks)
- **Bibliotecas Open-Source:** construído sobre [**Dear ImGui**](https://github.com/ocornut/imgui) e [**ImPlot**](https://github.com/epezent/implot) (ambas sob licença **MIT**).
- **Licença:** distribuído sob a [**GNU General Public License v3.0 (GPL-3.0)**](LICENSE) — uso livre inclusive em bancadas e assistências técnicas, garantindo que melhorias redistribuídas permaneçam open-source.
