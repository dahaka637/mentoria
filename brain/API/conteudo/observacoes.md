# Observações do agente

A Evolução termina com o seu **relatório**: o último lote de observações, cada uma uma caixa, na ordem do arquivo. Escreva um relatório completo por análise. O esqueleto de partida, nesta ordem: `situacao` (a situação atual em um parágrafo, com os números que importam), `atencao` (os pontos críticos, em lista: a matéria em negrito e o porquê), `avanco` (a evolução e os pontos positivos), `recomendacao` (o planejamento e os próximos passos), `conclusao` (a conclusão em duas ou três frases) e, se precisar, `outro`.

O porquê das escolhas está no método: [04 — Acompanhar](../../metodologias/04-acompanhar.md) (as análises, o relatório, replanejar) e, para o plano de etapas, [01 — Edital e etapas](../../metodologias/01-edital-e-etapas.md) §4.

O desenho é seu: cada observação pode trazer `titulo`, `icone` (um nome de [`icones.txt`](../icones.txt)), `cor` (`verde`, `azul`, `violeta`, `ambar`, `laranja`, `ciano`, `vermelho`, `neutro`) e `largura` (`inteira`, `metade`, `terco`, `dois-tercos`). Use isso para o relatório dizer melhor o que os dados dizem, não para enfeitar:

- **Lado a lado** o que se compara: os pontos críticos e os positivos em duas metades; três números de uma semana em três terços.
- **Uma seção nova** quando o assunto pede (um "Raio-x por matéria", um "Ritmo das revisões"), com o ícone e a cor que combinam com ele; o `tipo` continua dizendo a classe (`outro`, se nenhuma serve).
- **A cor diz o sentido**: vermelho para risco, verde para avanço, âmbar para atenção, azul e ciano para informação, violeta para o plano, neutro para a situação. Uma cor por ideia: um relatório de arco-íris não ajuda a ler.
- **O texto** tem até 8000 caracteres e o dialeto inteiro das notas ([markdown.md](markdown.md)): tabelas para comparar matérias, chamadas (`> [!importante]`, `> [!atencao]`) para a meta da semana, recolhíveis para o detalhe, e o bloco `grafico` para uma série que vale ver.
- Observações seguidas de largura inteira e mesma seção (o mesmo título, ícone e cor) ficam numa caixa só; para caixas separadas, mude o título. Diga também em que **etapa** da preparação o dono está (`"etapa"` na raiz do arquivo: `teoria`, `revisao`, `simulados` ou `reta-final`; `edital` e `planejamento` valem para o tempo antes do estudo): a trilha do topo da Evolução mostra a do relatório mais recente. O **plano de etapas** (`"etapas"`, as etapas com as datas: [O plano de etapas](#o-plano-de-etapas), abaixo) vai num relatório da análise do edital e de novo quando as datas mudarem. Antes de escrever, leia os números (as consultas de desempenho acima e `v_bateria`, `v_simulado_sessao`, `v_acerto_semana`, `v_ponto_critico`). O formato é `concurseiro-observacoes` ([O formato](#o-formato), abaixo); as observações do mesmo lote são um relatório. Regras de escrita (método [04](../../metodologias/04-acompanhar.md), §2 e §7): **cada frase com número e de onde veio** ("8 de 21 certas em concordância verbal, nas primeiras tentativas"), com a amostra no `base`; nada de elogio solto, de probabilidade de aprovação nem de diagnóstico categórico; fale em evidência e incerteza. Uma recomendação que o plano já cumpriu leva `acao` ("Baterias de 20 questões em qua e sex") e `dia` (o dia no Cronograma). Observação é registro: para dizer outra coisa no dia seguinte, use outra chave.

**Conferível com a própria página** (sobre o relatório de exemplo): o dono lê o relatório embaixo dos gráficos, e um número que não bate com eles tira a confiança no resto.

- Os percentuais do texto saem das mesmas contas da página: a completude dos cinco números do topo (`v_item`), o radar do estudo teórico, as barras do progresso por disciplina. Se o seu recorte é outro ("acerto das 4 últimas semanas"), diga o recorte na frase ou no cabeçalho da tabela.
- "A menor", "a maior", "contínuo", "todas": confira antes. Uma queda no meio não é crescimento contínuo ("subiu de 5,20 para 8,40, com uma queda no quinto").
- Sem projeção de nota ou de data ("a projeção é 8,50 no próximo mês"): a página não mostra o método nem a incerteza dela. Diga o que os dados sustentam e o que falta.
- Uma caixa tingida já é um recipiente: dentro dela, prefira uma linha em negrito ("**Meta da semana:** um simulado completo até sábado") a outra chamada tingida. Negrito só nos números e nas conclusões que decidem algo.
- O relatório é um retrato do dia em que foi escrito (a página mostra "Análise de 19/11/2026 às 04:20"); os números de cima seguem o banco. Refaça o relatório quando a situação mudar, em vez de deixar um antigo contradizer os gráficos.

## O formato

As observações do agente na Evolução: o que ele leu nos números, com a base do que foi analisado. Um arquivo por relatório, em `dados/observacoes/<chave-do-lote>.json`; as observações do mesmo lote são o mesmo relatório. Uma observação é **registro** (o que o agente disse naquele dia): a chave que já existe com outro conteúdo é recusada; igual, passa.

```json
{
  "formato": "concurseiro-observacoes",
  "versao": 1,
  "etapa": "teoria",
  "lote": { "chave": "observacoes-2026-11-23", "autor": "claude", "escrito_em": "2026-11-23 06:10:00" },
  "observacoes": [
    { "chave": "obs-2026-11-23-concordancia", "tipo": "atencao", "data": "2026-11-22",
      "texto": "**Concordância verbal:** 8 de 21 certas nas primeiras tentativas (38%).",
      "base": "412 questões, 5 simulados e 70 blocos" },
    { "chave": "obs-2026-11-23-reforco", "tipo": "recomendacao", "data": "2026-11-22",
      "texto": "Uma bateria de 20 questões de concordância na quarta e na sexta.",
      "base": "21 primeiras tentativas em concordância verbal",
      "acao": "Baterias de 20 questões em qua e sex", "dia": "2026-11-25" },
    { "chave": "obs-2026-11-23-raio-x", "tipo": "outro", "data": "2026-11-22",
      "titulo": "Raio-x por matéria", "icone": "table-list", "cor": "azul", "largura": "inteira",
      "texto": "| Matéria | Acerto | Tendência |\n|---|---:|---|\n| Português | 72% | subindo |",
      "base": "412 questões nas primeiras tentativas" } ]
}
```

| Caminho | Obrig. | Tipo | Regras |
|---|---|---|---|
| `formato`, `versao`, `lote` | sim | | `"concurseiro-observacoes"`, `1` e o lote dos outros formatos |
| `etapa` | não | texto | a etapa da preparação em que o dono está: `edital`, `planejamento`, `teoria`, `revisao` (revisão e bateria de questões), `simulados` ou `reta-final` (revisão final); vai com o lote (`observacao_etapa`) e a do relatório mais recente vale (`v_etapa`) |
| `etapas` | não | lista | o plano de etapas: de 1 a 4 objetos, as etapas do estudo na ordem `teoria`, `revisao`, `simulados`, `reta-final` (sem repetir; um prazo curto junta etapas e pula as que não cabem); um relatório com `etapas` troca o plano em vigor (`v_etapa_plano`) |
| `etapas[].etapa` | sim | texto | `teoria`, `revisao`, `simulados` ou `reta-final` |
| `etapas[].inicio`, `etapas[].fim` | sim | data | o primeiro e o último dia da etapa; o fim não vem antes do início, e cada etapa começa depois que a anterior termina (o dia seguinte, sem buraco: a `conferir` acusa o buraco) |
| `observacoes` | sim | lista | 1 a 30; chave única no arquivo |
| `.chave` | sim | chave | kebab-case até 64, única no banco |
| `.tipo` | sim | texto | a classe da observação (as consultas a usam), que dá o título, o ícone e a cor da caixa quando os campos abaixo faltam: `situacao` (Situação atual, caixa neutra), `atencao` (Pontos críticos identificados, vermelho), `avanco` (Evolução e pontos positivos, verde), `recomendacao` (Planejamento e próximos passos, violeta), `conclusao` (Conclusão do agente, verde) ou `outro` (Outras observações, âmbar) |
| `.titulo` | não | texto | até 120: o título da seção que a caixa abre (sem ele, o do tipo) |
| `.icone` | não | texto | o nome de um ícone do índice ([../icones.txt](../icones.txt), os sólidos: a-z, 0-9 e hífen, até 64); um nome fora do índice fica o ícone do tipo |
| `.cor` | não | texto | `verde`, `azul`, `violeta`, `ambar`, `laranja`, `ciano`, `vermelho` ou `neutro` (o véu do tema, sem tom): os tons do tema, no claro e no escuro (sem ela, a do tipo) |
| `.largura` | não | texto | `inteira` (o padrão), `metade`, `terco` ou `dois-tercos`: as caixas seguidas que cabem numa linha (a soma até 1) ficam lado a lado, da altura da maior; abaixo de 280 dp cada, uma embaixo da outra. O texto e as tabelas enchem a caixa, com o texto justificado; numa janela larga, a inteira vale meia linha, e um relatório só de meias vira duas colunas que empilham cada uma no seu ritmo (a caixa vai para a coluna mais baixa, na ordem do arquivo) |
| `.data` | sim | data | o dia da análise; não depois da importação |
| `.texto` | sim | markdown | até 8000, o dialeto inteiro das notas ([markdown.md](markdown.md): listas, tabelas, chamadas, recolhíveis, gráficos, fórmulas); **cada frase com número e de onde veio**: sem elogio solto |
| `.base` | sim | texto | até 200: o que foi analisado ("412 questões, 5 simulados e 70 blocos"), com amostra |
| `.acao`, `.dia` | não | texto até 160, data | o que o plano já fez a respeito e o dia dele no Cronograma (não antes de `data`) |

A Evolução mostra o relatório mais recente (as observações do último lote) **na ordem do arquivo**, uma caixa por observação; as caixas inteiras seguidas da mesma seção (o mesmo título, ícone e cor) viram uma caixa só, com o título uma vez. Mensagens: as de sempre (`observacoes[0].tipo: "elogio" não é um valor válido (use situacao, atencao, avanco, recomendacao, conclusao, outro)`, `etapa: "prova" não é um valor válido (use edital, planejamento, teoria, revisao, simulados, reta-final)`, `observacoes[0].data: "2026-11-21" vem depois da importação (2026-11-20): a observação é sobre o que já aconteceu`, `observacoes[1].dia: "2026-11-18" vem antes da data da observação (2026-11-19)`, `observacoes[0].cor: "rosa" não é um valor válido (use verde, azul, violeta, ambar, laranja, ciano, vermelho, neutro)`, `observacoes[0].icone: "Seta Para Cima" não é um nome de ícone (use o nome do índice: a-z, 0-9 e hífen, até 64 caracteres)`) as do plano de etapas (`etapas[0].fim: "2026-12-01" vem antes do início da etapa (2026-12-03)`, `etapas[1]: "teoria" vem depois de "revisao": as etapas vão nesta ordem, sem repetir: teoria, revisao, simulados, reta-final`, `etapas[1]: a etapa "revisao" começa em 2026-12-10, antes do fim da anterior (2026-12-11): cada etapa começa depois que a outra termina`) e a do registro: `observacoes[0].chave: a observação "obs-amostra-lp" já existe com outro conteúdo; observação é registro do que o agente disse naquele dia: use outra chave para dizer outra coisa`.

### O plano de etapas

A análise do edital grava as etapas do estudo com as datas, do início dos estudos à véspera da prova ([método 01](../../metodologias/01-edital-e-etapas.md) §4), num relatório que também declara a etapa atual e explica o plano ao dono:

```json
{
  "formato": "concurseiro-observacoes",
  "versao": 1,
  "etapa": "teoria",
  "etapas": [
    { "etapa": "teoria", "inicio": "2026-12-03", "fim": "2026-12-11" },
    { "etapa": "revisao", "inicio": "2026-12-12", "fim": "2026-12-15" },
    { "etapa": "reta-final", "inicio": "2026-12-16", "fim": "2026-12-19" } ],
  "lote": { "chave": "observacoes-2026-12-03-plano", "autor": "claude", "escrito_em": "2026-12-03 09:00:00" },
  "observacoes": [
    { "chave": "obs-2026-12-03-plano", "tipo": "recomendacao", "data": "2026-12-03",
      "texto": "**Estudo teórico** de 03/12 a 11/12, **revisão e questões** de 12/12 a 15/12 (com 1 simulado) e **revisão final** de 16/12 a 19/12.",
      "base": "17 dias até a prova, 2 h por dia em 6 dias por semana, 25 questões em 4 matérias" } ]
}
```

A trilha do topo da Evolução mostra estas etapas (as que o plano tem), cada uma com os dias dela; nas ligações ainda não completas, os dias que faltam para a etapa seguinte, com a linha enchendo até ela. A operação `evolucao --secao plano_etapas` devolve o plano como o app o mostra, e a `conferir` acusa o plano que falta (`sem_plano_de_etapas`), o que não cobre a preparação (`plano_de_etapas_incompleto`) e o buraco entre duas etapas (`plano_de_etapas_com_buraco`) ([../operacoes.md](../operacoes.md#conferir)). Quando as datas mudam (a etapa acabou antes ou depois, a prova andou), grave um relatório novo com o plano inteiro ([método 04](../../metodologias/04-acompanhar.md) §6).
