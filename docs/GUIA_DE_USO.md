# Guia de Uso — MonkeyDisk v2.0.0

Este guia explica passo a passo como utilizar o **MonkeyDisk** na bancada e como interpretar cada gráfico, indicador e alerta exibido pela ferramenta.

---

## 1. Visão Geral da Interface

A tela do MonkeyDisk é dividida em **4 áreas principais**:

1. **Barra Superior:** seleção do disco, modo de teste, tamanho de bloco, fila (`QD`), botões de controle (`Play` / `Pause` / `Stop`), alternador de tema (**Claro ☼ / Escuro ☾**), **Configurações** e travas de segurança (**Escudo** e **Cadeado**).
2. **Painel Lateral Esquerdo:** telemetria ao vivo (**Temperatura**, **Saúde**, **Spare**, **Uso**, **Ligado**, **Gravado/Lido**), alertas **S.M.A.R.T.** e **Informações do disco** (expansível).
3. **Gráfico de Performance (superior direito):** acompanha velocidade, latência, jitter, ruído do SO e áreas TRIM em tempo real ou no disco inteiro (`0% → 100%`).
4. **Timing Map + Minimapa (inferior direito):** mapa visual de alta densidade (`80 × 22` = `1.760` blocos) classificados por tempo de resposta, com minimapa global e seleção interativa para reteste localizado.

---

## 2. Barra Superior e Controles

### Linha 1 — Seleção de Disco, Tema e Segurança
- **Seletor de Disco:** lista todos os discos físicos detectados com badges coloridos:
  - **Mídia:** `SSD` (azul) ou `HD` (âmbar — aviso de que a ferramenta é otimizada para SSDs).
  - **Interface:** `NVMe` (ciano), `SATA` (verde), `USB` (âmbar).
  - **Proteção:** `SO` (disco do Windows), `WinPE` (RAMDisk `X:`), `App/USB` (pendrive onde o MonkeyDisk está rodando).
- **Atualizar (ícone circular):** reescaneia discos conectados (*hot-plug*) sem precisar fechar o programa.
- **Configurações (engrenagem):** abre o menu de ajustes (*Ajustar parâmetros de teste*), permitindo personalizar os limiares de latência do Timing Map e a detecção de blocos zerados/TRIM.
- **Alternador de Tema (`☼` / `☾`):** alterna instantaneamente entre **Modo Claro** (ideal para telas escuras, reflexivas ou ângulo desfavorável) e **Modo Escuro** (padrão).
- **Escudo (Modo Seguro):**
  - **Verde:** Modo Seguro **ativo** (apenas testes não destrutivos).
  - **Vermelho:** Modo Bancada **aberto** neste SSD (escrita destrutiva liberada). Clique no escudo para travar de volta no Modo Seguro.
- **Cadeado (Liberar Modo Bancada):**
  - **Bloqueado (cinza):** disco protegido permanentemente (`SO`, `WinPE` ou `App/USB`) ou teste em execução.
  - **Disponível (chave âmbar):** clique para abrir o modal de desbloqueio destrutivo com confirmação por código aleatório.
  - **Aberto (vermelho):** Modo Bancada liberado no disco atual.

### Linha 2 — Parâmetros e Transporte
- **Modo de Teste:** escolhe o tipo de análise (ver seção 3).
- **Bloco (`4 KB` a `1 MB`):** tamanho de cada operação de leitura/escrita.
  - **`128 KB` (padrão):** ótimo equilíbrio para varredura sequencial e detecção de engasgos.
  - **`4 KB` / `64 KB`:** mais sensível para stress de FTL e leitura aleatória.
  - **`256 KB` – `1 MB`:** favorece vazão máxima sequencial em SSDs NVMe rápidos.
- **QD (`QD 1` a `QD 16`):** profundidade da fila de comandos (*Queue Depth*).
  - **`QD 1` (padrão):** melhor para isolar latência pura e engasgos reais de leitura.
  - **`QD 4` – `QD 16`:** testa paralelismo interno do controlador (especialmente útil em NVMe).
- **Play / Pause / Stop:** inicia, pausa/retoma e interrompe o teste atual.

---

## 3. Modos de Teste

### Modo Seguro (Não Destrutivos — Dados Preservados)
Disponíveis sempre que o programa é aberto:

1. **Leitura Sequencial (Filtro TRIM):** varre o SSD do início ao fim medindo velocidade e latência por bloco, identificando automaticamente áreas zeradas/TRIM (`0x00`/`0xFF`) para não confundir espaço vazio com desempenho real da NAND.
2. **Leitura Aleatória / FTL:** realiza leituras pequenas e espaçadas em áreas com dados reais, estressando a tabela de tradução (FTL) e expondo falhas de firmware/controlador sem gravar nada no disco.
3. **Teste Misto Seguro (Arquivo Temp.):** executa leitura e escrita controladas exclusivamente dentro de um arquivo temporário no espaço livre de uma partição montada, removendo o arquivo ao final sem tocar nos dados do cliente.
4. **Testar Seleção:** executa uma passada focada apenas na faixa de LBA selecionada pelo usuário no Timing Map, no Minimapa ou no Gráfico Geral.

### Modo Bancada (Destrutivos — Apagam Todos os Dados)
Exigem desbloqueio pelo botão de **Cadeado** com digitação de código aleatório:

5. **Ciclo Completo (Escrita → Integridade → TRIM):** grava padrão não compressível por todo o disco, lê tudo de volta validando integridade byte a byte (detecta SSDs falsificados/reprogramados ou blocos corrompidos) e envia TRIM ao final.
6. **Transição Cache SLC → NAND Nativa:** gravação contínua desenhada para esgotar o cache SLC dinâmico e revelar a velocidade real da memória NAND nativa (e possíveis quedas severas de escrita ou superaquecimento).

---

## 4. Gráfico de Performance

No cabeçalho do painel **PERFORMANCE**, você pode alternar com 1 clique entre:

- **`Tempo Real` (padrão):** janela deslizante estilo osciloscópio com auto-zoom dinâmico.
  - **`Time: 1.5s/div` até `6s/div`:** ajusta a escala horizontal (10 divisões = `15s` a `60s` visíveis).
  - **`Lat: 100ms` / `Auto`:** fixa o eixo de latência em `100 ms` ou ajusta automaticamente ao pico atual.
  - **Camadas clicáveis:**
    - **`Lat.` (roxo):** sobrepõe a curva de latência máxima por fatia.
    - **`Jitter` (vermelho):** mostra a variação/instabilidade da latência.
    - **`SO` (âmbar):** sinaliza momentos de interferência externa do sistema operacional (evita falsos positivos no SSD).
  - **Faixas `TRIM`:** barras discretas na base indicando trechos de leitura sobre blocos zerados/TRIM.
- **`Geral (0-100%)`:** mostra a curva consolidada ao longo de toda a capacidade do SSD (`0%` ao `100%`), sobrepondo até 3 passadas de reteste.

**Pílulas de status:** exibem o estado do teste (*Pronto*, *Iniciado*, *Pausado*, *Interrompido*, *Concluído*, *Erro*), progresso + tempo decorrido, velocidade média real + pico e latência mediana + máxima.

---

## 5. Timing Map e Minimapa

O **Timing Map** exibe `1.760` blocos (`80 × 22`) coloridos de acordo com o tempo de resposta de cada operação:

| Cor | Classificação | Padrão NVMe | Padrão SATA / USB | Significado prático |
| --- | --- | --- | --- | --- |
| Verde escuro | **Ótimo** | `< 0,5 ms` | `< 1,0 ms` | Resposta imediata, NAND saudável |
| Verde limão | **Bom** | `< 2,0 ms` | `< 3,0 ms` | Normal sob carga ou acesso real |
| Amarelo | **Atraso leve** | `< 5,0 ms` | `< 8,0 ms` | Pequeno atraso (atenção se frequente) |
| Laranja | **Atraso moderado** | `< 20 ms` | `< 20 ms` | Retentativas de leitura / desgaste |
| Roxo | **Lentidão severa** | `>= 20 ms` | `>= 20 ms` | Degradação séria, risco de travamentos |
| Vermelho | **Erro / Bad Block** | Erro de I/O | Erro de I/O | Setor ilegível ou falha de integridade |
| Cinza-ardósia (hachurado) | **Zerado / TRIM** | — | — | Área vazia/desmapeada pelo controlador |

> Os limiares são ajustados automaticamente conforme a interface detectada (NVMe vs. SATA/USB) e podem ser personalizados em **Configurações → Ajustar parâmetros de teste**.

### Modos do Timing Map e Reteste de Seleção
- **`Tempo Real` (padrão):** cada bloquinho representa `1:1` o bloco de leitura atual (`128 KB` por padrão), deslizando meia tela automaticamente conforme o teste avança.
- **`Geral`:** mapeia os `1.760` blocos proporcionalmente de `0%` a `100%` do SSD inteiro.
- **Passar o mouse sobre qualquer bloco** exibe um tooltip com LBA inicial/final, porcentagem no disco, velocidade, latência e contagem de erros.
- **Como retestar uma faixa específica:** clique e arraste sobre a região desejada (no **Timing Map**, no **Minimapa** ou no **Gráfico Geral**) e clique em **`Testar seleção`** no canto inferior direito.

---

## 6. Painel Lateral — Telemetria, S.M.A.R.T. e Informações do Disco

- **Temperatura:** exibe temperatura atual e pico observado na sessão, com barra de zonas térmicas (normal `< 55 °C`, atenção `55–69 °C`, crítico `>= 70 °C`). O selo **`Real`** / **`Fixo?`** monitora se o sensor realmente varia sob carga ou aparenta estar congelado/simulado.
- **Saúde / Spare:** exibe a vida útil restante reportada pelo firmware e o percentual de blocos sobressalentes (*Available Spare*).
- **Uso / Ligado:** horas totais de funcionamento (com equivalência em dias) e contagem de ciclos de energia.
- **Gravado / Lido:** volume total gravado (`TBW` estimado com barra de progresso) e total lido.
- **Card S.M.A.R.T.:**
  - **`Ver S.M.A.R.T. Completo...`:** abre a tabela completa de atributos NVMe Health Log ou ATA/SAT S.M.A.R.T., com resumo por severidade e filtro *Apenas Alertas*.
  - **Pílulas de alerta rápido** (ex.: `Cabo/CRC`, `Quedas`, `Bad Blocks`): aparecem automaticamente quando há eventos relevantes — clique para abrir o S.M.A.R.T. já filtrado.
  - **`Pausar SMART no teste`:** suspende consultas S.M.A.R.T. durante o benchmark para evitar qualquer interferência em controladores mais sensíveis.
- **Informações do disco (clique no título para expandir):** exibe modelo, número de série, versão de firmware, protocolo, aviso de ponte USB (se aplicável), barra de uso de espaço e lista de partições.

---

## 7. Modo Seguro, Proteções Permanentes e Modo Bancada

O MonkeyDisk inicia **sempre em Modo Seguro** para impedir perda acidental de dados:

- **Bloqueio permanente:** o disco que hospeda o Windows em execução (`C:`), o RAMDisk do WinPE (`X:`) e o pendrive de onde o `MonkeyDisk.exe` foi aberto **nunca** podem ser desbloqueados para testes destrutivos.
- **Desbloqueio do Modo Bancada:** ao clicar no **Cadeado** em um SSD elegível, o programa exibe Modelo, Serial, Capacidade e Partições existentes e exige a digitação de um **código aleatório** de confirmação. Opcionalmente, permite limpar/formatar o disco internamente.
- **Retorno automático:** ao trocar de disco no seletor superior (ou clicar no **Escudo** vermelho), o programa retorna imediatamente ao **Modo Seguro**.

---

## 8. Dicas Práticas de Diagnóstico em Bancada

- **SSD saudável:** curva de velocidade estável, Timing Map predominantemente verde escuro/limão, latência mediana baixa e temperatura estável abaixo de `60 °C`.
- **Lentidão localizada (faixas amarelas/laranjas/roxas):** comum em células NAND degradadas ou com retenção de carga fraca (*read disturb*). Use **Testar seleção** nessa região para confirmar se o comportamento se repete.
- **Queda brusca de velocidade acompanhada de alta temperatura (`>= 70 °C`):** indica *thermal throttling* — verifique fluxo de ar, dissipador M.2 ou thermal pad.
- **Alertas de `Cabo/CRC` em SSD SATA:** quase sempre apontam para cabo SATA defeituoso, conector frouxo ou porta SATA instável — troque o cabo/porta antes de condenar o SSD.
- **Velocidade travada perto de `~400 MB/s` ou `~35 MB/s` via USB:** verifique o badge **USB** na barra lateral (ponte USB 3.0 ou USB 2.0 limitando a banda real do SSD).
- **Alto percentual de blocos `TRIM`:** significa apenas espaço vazio/desmapeado. Para avaliar a saúde real das células em um SSD vazio (em bancada, sem dados do cliente), use o **Ciclo Completo** no Modo Bancada.
