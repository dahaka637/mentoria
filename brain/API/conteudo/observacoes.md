# Observações do agente

A Evolução termina com o seu **relatório**: o último lote de observações, cada uma uma caixa, na ordem do arquivo. Escreva um relatório completo por análise. O esqueleto de partida, nesta ordem: `situacao` (a situação atual em um parágrafo, com os números que importam), `atencao` (os pontos críticos, em lista: a matéria em negrito e o porquê), `avanco` (a evolução e os pontos positivos), `recomendacao` (o planejamento e os próximos passos), `conclusao` (a conclusão em duas ou três frases) e, se precisar, `outro`.

O porquê das escolhas está no método: [11 — Desempenho e boletins](../../metodologias/11-desempenho-e-boletins.md) e [12 — Replanejamento e reta final](../../metodologias/12-replanejamento-e-reta-final.md).

O desenho é seu: cada observação pode trazer `titulo`, `icone` (um nome de [`icones.txt`](../icones.txt)), `cor` (`verde`, `azul`, `violeta`, `ambar`, `laranja`, `ciano`, `vermelho`, `neutro`) e `largura` (`inteira`, `metade`, `terco`, `dois-tercos`). Use isso para o relatório dizer melhor o que os dados dizem, não para enfeitar:

- **Lado a lado** o que se compara: os pontos críticos e os positivos em duas metades; três números de uma semana em três terços.
- **Uma seção nova** quando o assunto pede (um "Raio-x por matéria", um "Ritmo das revisões"), com o ícone e a cor que combinam com ele; o `tipo` continua dizendo a classe (`outro`, se nenhuma serve).
- **A cor diz o sentido**: vermelho para risco, verde para avanço, âmbar para atenção, azul e ciano para informação, violeta para o plano, neutro para a situação. Uma cor por ideia: um relatório de arco-íris não ajuda a ler.
- **O texto** tem até 8000 caracteres e o dialeto inteiro das notas ([markdown.md](markdown.md)): tabelas para comparar matérias, chamadas (`> [!importante]`, `> [!atencao]`) para a meta da semana, recolhíveis para o detalhe, e o bloco `grafico` para uma série que vale ver.
- Observações seguidas de largura inteira e mesma seção (o mesmo título, ícone e cor) ficam numa caixa só; para caixas separadas, mude o título. Diga também em que **etapa** da preparação o dono está (`"etapa"` na raiz do arquivo: `edital`, `planejamento`, `teoria`, `revisao`, `simulados` ou `reta-final`): a trilha do topo da Evolução mostra a do relatório mais recente. Antes de escrever, leia os números (as consultas de desempenho acima e `v_bateria`, `v_simulado_sessao`, `v_acerto_semana`, `v_ponto_critico`). O formato é `concurseiro-observacoes` ([O formato](#o-formato), abaixo); as observações do mesmo lote são um relatório. Regras de escrita (método [11](../../metodologias/11-desempenho-e-boletins.md), §2 e §5): **cada frase com número e de onde veio** ("8 de 21 certas em concordância verbal, nas primeiras tentativas"), com a amostra no `base`; nada de elogio solto, de probabilidade de aprovação nem de diagnóstico categórico; fale em evidência e incerteza. Uma recomendação que o plano já cumpriu leva `acao` ("Baterias de 20 questões em qua e sex") e `dia` (o dia no Cronograma). Observação é registro: para dizer outra coisa no dia seguinte, use outra chave.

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
| `observacoes` | sim | lista | 1 a 30; chave única no arquivo |
| `.chave` | sim | chave | kebab-case até 64, única no banco |
| `.tipo` | sim | texto | a classe da observação (as consultas a usam), que dá o título, o ícone e a cor da caixa quando os campos abaixo faltam: `situacao` (Situação atual, caixa neutra), `atencao` (Pontos críticos identificados, vermelho), `avanco` (Evolução e pontos positivos, verde), `recomendacao` (Planejamento e próximos passos, violeta), `conclusao` (Conclusão do agente, verde) ou `outro` (Outras observações, âmbar) |
| `.titulo` | não | texto | até 120: o título da seção que a caixa abre (sem ele, o do tipo) |
| `.icone` | não | texto | o nome de um ícone do índice ([../icones.txt](../icones.txt), os sólidos: a-z, 0-9 e hífen, até 64); um nome fora do índice fica o ícone do tipo |
| `.cor` | não | texto | `verde`, `azul`, `violeta`, `ambar`, `laranja`, `ciano`, `vermelho` ou `neutro` (o véu do tema, sem tom): os tons do tema, no claro e no escuro (sem ela, a do tipo) |
| `.largura` | não | texto | `inteira` (o padrão), `metade`, `terco` ou `dois-tercos`: as caixas seguidas que cabem numa linha (a soma até 1) ficam lado a lado, da altura da maior; abaixo de 280 dp cada, uma embaixo da outra |
| `.data` | sim | data | o dia da análise; não depois da importação |
| `.texto` | sim | markdown | até 8000, o dialeto inteiro das notas ([markdown.md](markdown.md): listas, tabelas, chamadas, recolhíveis, gráficos, fórmulas); **cada frase com número e de onde veio**: sem elogio solto |
| `.base` | sim | texto | até 200: o que foi analisado ("412 questões, 5 simulados e 70 blocos"), com amostra |
| `.acao`, `.dia` | não | texto até 160, data | o que o plano já fez a respeito e o dia dele no Cronograma (não antes de `data`) |

A Evolução mostra o relatório mais recente (as observações do último lote) **na ordem do arquivo**, uma caixa por observação; as caixas inteiras seguidas da mesma seção (o mesmo título, ícone e cor) viram uma caixa só, com o título uma vez. Mensagens: as de sempre (`observacoes[0].tipo: "elogio" não é um valor válido (use situacao, atencao, avanco, recomendacao, conclusao, outro)`, `etapa: "prova" não é um valor válido (use edital, planejamento, teoria, revisao, simulados, reta-final)`, `observacoes[0].data: "2026-11-21" vem depois da importação (2026-11-20): a observação é sobre o que já aconteceu`, `observacoes[1].dia: "2026-11-18" vem antes da data da observação (2026-11-19)`, `observacoes[0].cor: "rosa" não é um valor válido (use verde, azul, violeta, ambar, laranja, ciano, vermelho, neutro)`, `observacoes[0].icone: "Seta Para Cima" não é um nome de ícone (use o nome do índice: a-z, 0-9 e hífen, até 64 caracteres)`) e a do registro: `observacoes[0].chave: a observação "obs-amostra-lp" já existe com outro conteúdo; observação é registro do que o agente disse naquele dia: use outra chave para dizer outra coisa`.
