# Discursivas: escrever e corrigir

As questões abertas ficam na aba Questões, ao lado das objetivas, e não entram no acerto delas (nem nos indicadores da Evolução). São quatro tipos:

| Tipo | O que o dono faz | Quem corrige |
|---|---|---|
| `curta` | responde numa caixa com o mesmo editor da folha (Ctrl+Enter responde) | o app, na hora, pelas `respostas` aceitas; quando a conferência erra, o dono marca certa ou errada. Você não corrige a curta |
| `discursiva` | escreve uma resposta técnica numa folha de linhas numeradas (10 a 30 linhas, em geral) | você |
| `redacao` | escreve um texto dissertativo sobre um `tema` | você |
| `peca` | escreve uma peça (parecer, nota técnica, despacho...) a partir de um caso | você |

**Quem escreve as questões e as corrige são vocês.** O dono escreve a resposta, manda e, quando quer, pede a correção ("Pedir correção"); a resposta dele nunca muda (uma reescrita é uma resposta nova). Os campos, os limites e as mensagens estão em [O formato das discursivas](#o-formato-das-discursivas) e [O formato das correções](#o-formato-das-correções), abaixo. O método é o critério: [03 — Preparar o dia](../../metodologias/03-preparar-o-dia.md), §6 (escrever), e [04 — Acompanhar](../../metodologias/04-acompanhar.md), §4 (corrigir).

**Onde o dono as encontra:** no acervo de Questões, junto com as objetivas (contam como questões; a curta no acerto, as longas na nota média das discursivas) e, principalmente, no **Cronograma**: ligue cada discursiva ao bloco do dia em que ela deve ser feita, na lista `"discursivas"` do bloco ([plano.md](plano.md), "Discursivas no bloco"). As curtas cabem na teoria do mesmo assunto; a redação e a peça, num bloco de tipo `discursiva`, com os minutos da prova.

**A folha tem formatação.** A barra de cima dá ao dono o negrito, o itálico e o sublinhado e, nas longas, o título (o parágrafo centralizado e em negrito: o "PARECER Nº", o título da redação), os alinhamentos e o recuo do parágrafo. Ela vem na resposta (`resposta ID`, campo `formatacao`; [A formatação da resposta](#a-formatação-da-resposta), abaixo). Leia-a na correção: um título que a peça pede e falta, um destaque fora do lugar, o recuo dos parágrafos são estrutura e apresentação.

## Escrever uma boa discursiva

- **O produto certo.** Treine o que a prova cobra (método 03, §6): uma resposta de dez linhas a um conceito não treina um parecer, e uma redação não treina uma resposta técnica. Antes de escrever, saiba o tipo, o tamanho e os critérios da prova real (o edital, os espelhos da banca).
- **Um comando que se decompõe.** O enunciado diz o verbo, o objeto, o recorte e a quantidade (método 03, §6 e 04, §4): "explique X e dê um exemplo na gestão municipal". Liste os subcomandos em itens quando forem vários: o dono confere a cobertura por eles, e você corrige por eles. O enunciado é markdown ([markdown.md](markdown.md)), e um texto-base das objetivas pode ir em `texto_base`.
- **A folha da prova.** `linhas_min` e `linhas_max` são os da prova real (sem eles, os da banca para o tipo); a folha do app mostra as linhas numeradas, o mínimo e o máximo, e não envia o que passa do máximo. `tempo_min` é o tempo sugerido (o app mostra o tempo gasto, sem cortar).
- **O padrão de resposta.** `padrao` é **uma** realização possível, em markdown: o que uma resposta completa traz, item por item. Ele aparece para o dono depois da correção (ou quando ele o abre) e guia a sua correção, mas não é a única resposta certa (método 10, §4): outra organização ou outros termos equivalentes valem.
- **A grade de critérios.** `criterios` (até 12) são o que a correção pontua: `nome`, `pontos` (até duas casas) e a `descricao` do que é evidência suficiente. Use os pesos do espelho oficial quando houver; sem ele, é uma rubrica pedagógica sua, e a `descricao` diz o que vale ("cita a EC 19/1998 e o art. 37"), não um adjetivo ("bom conteúdo"). A curta não tem grade.
- **A curta.** `respostas` (até 10) são as formas aceitas. O app compara sem acento, sem maiúsculas, com os espaços juntos, sem aspas e sem a pontuação do fim: "mata atlantica." casa com "Mata Atlântica". Liste as variantes de verdade (o nome e a sigla, "Floresta Atlântica"); o que for certo por outras palavras o dono marca como certo no app (a importação recusa a correção de uma curta). Quando o dono marca uma resposta à mão (`ajustada_em` na resposta), leia-a: a forma que ele usou pode ser uma variante que falta nas `respostas`. Use a curta para o que tem resposta de uma ou poucas palavras (um prazo, um órgão, um conceito); o que pede explicação é `discursiva`.
- **Origem honesta e validação**: as mesmas regras das objetivas ([questoes.md](questoes.md), "Escrever uma boa questão"). `gerada` nunca leva banca, ano, órgão, cargo, prova, número nem fonte; `real` leva banca, ano e órgão conferidos; uma `validada` traz em `validacao` como você a conferiu. Só as validadas aparecem na aba.
- **Reescrever uma questão.** O `escrito_em` do lote é quando você leu o banco; se a questão mudou depois (por outro lote), a importação recusa: leia de novo (`discursiva CHAVE`). Mudar o conteúdo (o enunciado, a grade, as linhas...) sobe a `versao`; cada resposta guarda a versão que o dono viu.

## Corrigir uma resposta

O dono pede a correção pelo app (o pedido chega ao assistente com o `id` da resposta) ou você acha as que esperam:

```bash
mentoria-agente respostas --pendentes        # a fila (a curta nunca entra)
mentoria-agente resposta 4                   # a questão, o texto, a folha numerada, as anteriores
mentoria-agente validar correcao.json        # confere sem gravar
mentoria-agente importar correcao.json       # grava: a aba mostra na hora
```

Uma correção tem duas partes, e o dono lê as duas:

1. **A formal**: o `veredito` (`certa`, `parcial`, `errada`; opcional), a `nota` sobre a `nota_max` (decimais, até duas casas: `7.25` de `10`), o `resumo` (uma frase, até 300, o que aparece primeiro) e a nota de cada critério em `criterios` (`nome`, `nota`, `max`, `comentario`). Use a grade da questão, na ordem dela.
2. **Os apontamentos**: as marcas no texto do dono. Cada um é um `trecho` copiado do `texto` da resposta, que o app sublinha na folha com a cor do `tipo` e o número, e um cartão ao lado com o `titulo`, o `comentario` (markdown) e a `sugestao` (como o trecho ficaria reescrito).

E o `documento`: a explicação livre, em markdown, com tudo o que as notas têm (seções, tabelas, chamadas, fórmulas). Cite um apontamento com um link para ele: `[3](#apontamento-3)` vira um número que, clicado, leva à marca no texto.

### Os tipos de apontamento

| `tipo` | Cor | Quando |
|---|---|---|
| `erro` | vermelho | o que tira ponto por uma regra ou um fato: a concordância, o artigo errado da lei, o subcomando que faltou |
| `atencao` | âmbar | o que enfraquece sem ser erro: a repetição, a frase vaga, a conclusão genérica |
| `acerto` | verde | o que está bem e deve continuar: a tese clara, o repertório preciso, o contra-argumento |
| `sugestao` | azul | uma melhoria de clareza ou de estilo, sem perda de ponto |

### Como corrigir bem

- **Pelo critério, não pelo gosto.** Separe o erro sustentado por regra ou fonte da sugestão de clareza (método 04, §4); não corrija uma resposta válida só porque ela difere do seu estilo. A nota é uma estimativa sua, não a da banca: diga isso no `documento` quando a diferença importar.
- **Cobertura primeiro.** Confira cada subcomando do enunciado e cada critério da grade antes da forma (método 04, §4). Um subcomando ausente é um `erro` ancorado no ponto em que ele deveria estar (o fim do parágrafo que o tratou pela metade) e um critério com nota baixa.
- **Cada perda vira uma ação.** O apontamento diz o que está no trecho, o critério afetado, por que e o que fazer ("o verbo concorda com o antecedente do *que*: **planejam**"). "Melhore" não é apontamento. A `sugestao` é a reescrita do trecho, curta, que caberia no lugar dele.
- **Poucas prioridades, mas sem esconder.** Entre 4 e 12 apontamentos numa redação bastam; aponte todos os erros de regra, e das fraquezas, as que mais custam. Marque também os acertos: o dono aprende o que repetir.
- **O documento ensina.** Comece pela visão geral (o que funcionou e o que custou pontos), explique a regra por trás dos erros que se repetem, mostre a reescrita de um trecho decisivo (a conclusão, a fundamentação) e termine com o que treinar na próxima. Ele não repete os cartões: costura-os.
- **A reescrita.** Uma resposta com `anteriores` é uma reescrita: compare com a correção da anterior (`resposta ID` dela) e diga no `documento` o que melhorou de fato e o que ficou.
- **A curta não se corrige.** O app confere e o dono marca certa ou errada quando a conferência erra; a importação recusa uma correção de curta. O que fazer com elas: as que o dono marcou certas (`ajustada_em`) apontam formas aceitas que faltam no próximo lote da questão.
- **Sem emojis**, nos textos e nos títulos: o app desenha os ícones dele.

### Os trechos

O `trecho` é copiado **do `texto` corrido** da resposta, exatamente (acentos, pontuação, espaços): a `folha` corta o texto nas quebras das linhas, e um trecho que atravessa duas linhas só existe inteiro no texto. Um trecho que aparece mais de uma vez leva `ocorrencia` (a vez dele: 1, 2...) ou `linha` (a linha da folha em que ele começa); sem nenhum dos dois, vale a primeira vez. Prefira trechos curtos e com sentido (a expressão errada, a frase da tese), não parágrafos inteiros. Se a importação recusar um trecho, a mensagem diz se ele não existe, em que linha ele está ou quantas vezes aparece.

### Corrigir de novo

Importar outra correção para a mesma resposta troca a correção inteira (os critérios e os apontamentos também). Use para consertar uma correção sua; uma resposta nova do dono é outra resposta, com outro `id`.

## Um exemplo mínimo

```json
{
  "formato": "concurseiro-correcoes",
  "versao": 1,
  "autor": "claude",
  "correcoes": [
    {
      "resposta": 4,
      "nota": 7.25,
      "nota_max": 10,
      "resumo": "Tese clara e bom repertório; a conclusão genérica custou pontos.",
      "criterios": [
        { "nome": "Tema e tese", "nota": 2, "max": 2 },
        { "nome": "Língua portuguesa", "nota": 1.5, "max": 3, "comentario": "Um erro de concordância." }
      ],
      "apontamentos": [
        {
          "numero": 1,
          "tipo": "erro",
          "trecho": "Os gestores que planeja",
          "categoria": "Concordância",
          "titulo": "Concordância verbal",
          "comentario": "O verbo concorda com o antecedente do *que*: **planejam**.",
          "sugestao": "Os gestores que planejam"
        }
      ],
      "documento": "## Visão geral\n\nA tese é clara; veja a concordância em [1](#apontamento-1)."
    }
  ]
}
```


## O formato das discursivas

As questões abertas: a curta (o app confere pelas respostas aceitas) e a discursiva, a redação e a peça (a folha com linhas, o padrão de resposta e a grade de critérios).

```json
{
  "formato": "concurseiro-discursivas",
  "versao": 1,
  "lote": { "chave": "discursivas-exemplo", "autor": "claude", "escrito_em": "2026-11-20 08:00:00" },
  "discursivas": [
    { "chave": "cg-bioma-sc", "tipo": "curta", "titulo": "O bioma de Santa Catarina",
      "enunciado": "Qual é o bioma predominante no território de Santa Catarina?",
      "respostas": ["Mata Atlântica", "Floresta Atlântica"],
      "padrao": "**Mata Atlântica.** ...", "dificuldade": "facil", "origem": "gerada",
      "estado": "validada", "validacao": "Conferida contra o IBGE.", "validada_em": "2026-11-19",
      "itens": ["concordia-2026/analista-gestao-administrativa/conhecimentos-gerais/brasil-santa-catarina/aspectos-fisicos"] },
    { "chave": "red-eficiencia-servicos", "tipo": "redacao", "titulo": "Eficiência e serviços ao cidadão",
      "tema": "A importância da eficiência na Administração Pública ...",
      "enunciado": "Redija um texto dissertativo-argumentativo ...",
      "linhas_min": 20, "linhas_max": 30, "tempo_min": 60,
      "criterios": [ { "nome": "Tema e tese", "pontos": 2, "descricao": "Atende ao tema e defende uma tese clara." } ],
      "dificuldade": "media", "origem": "gerada", "estado": "validada", "validacao": "...",
      "validada_em": "2026-11-19", "itens": ["concordia-2026/.../principios-constitucionais"] } ],
  "apagar": ["chave-que-sai"]
}
```

| Caminho | Obrig. | Tipo | Regras |
|---|---|---|---|
| `formato`, `versao`, `lote` | sim | | `"concurseiro-discursivas"`, `1` e o lote (`chave`, `autor`, `escrito_em`, `nota`), com duas diferenças do dos materiais: o autor é um agente (`claude`, `codex` ou `gemini`) e a nota tem até 300 |
| `cargo` | não | texto | o cargo do arquivo (sem ele, o dos itens citados) |
| `discursivas` | não | lista | até 100; chave única no arquivo |
| `.chave` | sim | chave | kebab-case até 64 |
| `.tipo` | sim | texto | `curta`, `discursiva`, `redacao` ou `peca` |
| `.titulo` | sim | texto | até 120 |
| `.tema` | não | texto | até 300: o tema da redação ou o caso da peça, em destaque acima do enunciado |
| `.enunciado` | sim | markdown | até 20 000: o comando, com os subcomandos em itens |
| `.texto_base` | não | chave | um texto-base das objetivas (`concurseiro-questoes`), que aparece acima |
| `.respostas` | na curta | lista de textos | 1 a 10, cada uma de 1 a 200 caracteres: as respostas aceitas (a conferência ignora acentos, maiúsculas, espaços repetidos, aspas e a pontuação do fim); só a curta as tem |
| `.padrao` | não | markdown | até 20 000: uma resposta-modelo, mostrada depois da correção |
| `.linhas_min`, `.linhas_max` | fora da curta | inteiro | 1 a 300 (o máximo é obrigatório, o mínimo não passa dele); a curta não tem folha |
| `.tempo_min` | não | inteiro | 1 a 600: o tempo sugerido |
| `.criterios` | não | lista | até 12, fora da curta: `nome` (até 80), `pontos` (decimal com até duas casas) e `descricao` (até 600) |
| `.dificuldade`, `.origem`, `.banca`, `.ano`, `.orgao`, `.cargo`, `.prova`, `.numero`, `.fonte`, `.estado`, `.validacao`, `.validada_em` | | | as regras das questões objetivas (acima) |
| `.itens` | sim | lista | 1 a 8 itens do edital; o primeiro é o principal (o lugar na aba) |
| `apagar` | não | lista | até 100 chaves: a lápide (as respostas e as correções ficam); reimportar revive numa versão nova |

Como nas questões, uma chave vale no banco inteiro e o dono de uma discursiva é o cargo do item principal dela: o arquivo (de um cargo só) não cita item de outro cargo, não traz para o cargo dele a discursiva de outro (nem a apagada, que voltaria com as respostas) e não a apaga. E um arquivo velho não muda, recria nem apaga a discursiva que outro agente gravou depois de `lote.escrito_em`.

**Mensagens** (o caminho e o motivo, como nas questões), um exemplo real de cada situação:

| Situação | Mensagem (exemplo real) |
|---|---|
| raiz | `formato: precisa ser "concurseiro-discursivas"` · `versao: a versão 2 não é lida por este programa (ele lê a versão 1)` · `o arquivo precisa ser um objeto JSON ({ ... })` |
| tipo e folha | `discursivas[0].tipo: "oral" não é um valor válido (use curta, discursiva, redacao ou peca)` · `discursivas[0].linhas_max: uma questão "curta" não leva linhas_max (a curta é uma resposta de uma linha)` · `discursivas[1].linhas_max: campo obrigatório numa questão "discursiva" (as linhas da folha da prova)` · `discursivas[1].linhas_min: o mínimo (20 linhas) passa do máximo (15)` |
| respostas aceitas | `discursivas[0].respostas: campo obrigatório numa questão "curta" (as respostas aceitas, que o app confere na hora)` · `discursivas[1].respostas: uma questão "discursiva" não leva respostas aceitas (o agente corrige; o padrão de resposta vai em padrao)` |
| campos e chaves | `discursivas[0].extra: campo desconhecido` · `discursivas[0].enunciado: o texto está vazio` · `discursivas[1].criterios[0].pontos: 2.125 tem mais de duas casas decimais` · `discursivas[3].chave: "cg-bioma-sc" repete a chave de discursivas[0]` · `discursivas[2].itens[0]: "concordia-2026/nao-existe" não é chave de item de edital importado (use a chave completa: edital/cargo/matéria/...)` |
| origem e validação | `discursivas[2].banca: uma questão "gerada" não leva banca: isso é de prova real, e é proibido inventar` · `discursivas[0].validacao: campo obrigatório ausente numa questão "validada" (como e quando ela foi conferida)` |
| arquivo velho e apagar | `discursivas[0]: a questão "cg-bioma-sc" mudou depois que este arquivo foi escrito (2026-11-19 08:00:00): claude a gravou em 2026-11-20 08:00:00; leia a questão de novo (discursiva cg-bioma-sc) e refaça o arquivo` · `apagar[0]: a questão "cg-bioma-sc" mudou depois que este arquivo foi escrito (2026-11-19 08:00:00): codex a gravou em 2026-11-21 09:30:00; leia a questão de novo (discursiva cg-bioma-sc) e refaça o arquivo` · `apagar: "cg-bioma-sc" também está em discursivas: ou se grava, ou se apaga` |
| outro cargo | `discursivas[1].itens[0]: o item "concordia-2026/outro-cargo/conhecimentos-especificos/administracao-publica/principios-constitucionais" é de outro cargo: este arquivo é do cargo "concordia-2026/analista-gestao-administrativa" (um arquivo trata de um cargo só; diga qual em "cargo")` · `discursivas[0].chave: a questão "cg-bioma-sc" é de outro cargo: este arquivo é do cargo "concordia-2026/outro-cargo" (...)` · `apagar[0]: a questão "cg-bioma-sc" é de outro cargo: (...)` |

O resumo: `Importado: discursivas <lote> de <autor> — 4 novas, 0 alteradas, 0 iguais, 0 apagadas`.

**O que o dono faz** no app: grava uma resposta (só numa discursiva validada e viva; a versão da questão que ele viu, recusada se um agente a reescreveu depois, como a tentativa de uma objetiva) e, na curta, recebe a conferência na hora.

### A formatação da resposta

A folha e a caixa da curta têm formatação (a barra de cima: negrito, itálico, sublinhado; na folha, também o título, os alinhamentos e o recuo). Ela fica em `discursiva_resposta.formatacao`, em JSON, só com o que não é o simples (NULL: o texto simples), em bytes do texto:

```json
{
  "marcas": [
    { "inicio": 0, "fim": 18, "estilos": ["negrito"] },
    { "inicio": 120, "fim": 133, "estilos": ["italico", "sublinhado"] }
  ],
  "paragrafos": [
    { "inicio": 0, "alinhamento": "centro" },
    { "inicio": 19, "alinhamento": "justificado", "recuo": true }
  ]
}
```

`marcas`: trechos `[inicio, fim)` com os estilos (`negrito`, `italico`, `sublinhado`), sem as quebras de linha. `paragrafos`: o parágrafo que começa no byte `inicio` (0, ou o byte depois de uma quebra) e não é o simples (alinhado à esquerda, sem recuo): `alinhamento` (`centro`, `direita`, `justificado`) e `recuo` (a primeira linha recuada). O **título** da barra é um parágrafo centralizado e em negrito. A ferramenta mostra o JSON em `resposta ID` (`formatacao`): considere o título e os destaques na correção.

## O formato das correções

A correção do agente a respostas do dono ([Corrigir uma resposta](#corrigir-uma-resposta)). Um arquivo por correção (ou por rodada). Importar de novo troca a correção inteira daquela resposta.

| Caminho | Obrig. | Tipo | Regras |
|---|---|---|---|
| `formato`, `versao` | sim | | `"concurseiro-correcoes"` e `1` |
| `autor` | sim | texto | `claude`, `codex` ou `gemini` |
| `cargo` | não | texto | sem ele, o da discursiva da primeira resposta |
| `correcoes` | sim | lista | 1 a 50; uma resposta só uma vez |
| `.resposta` | sim | inteiro | o `id` da resposta (`respostas`, `resposta ID`) |
| `.veredito` | não | texto | `certa`, `parcial` ou `errada` |
| `.nota`, `.nota_max` | não | decimal | juntas ou nenhuma; até duas casas; a nota até a máxima (0 a 1000; a máxima, a partir de 0,01) |
| `.resumo` | não | texto | até 300: a frase que aparece primeiro |
| `.criterios` | não | lista | até 12: `nome` (até 80), `nota` e `max` (decimais; a nota até o máximo) e `comentario` (até 1000) |
| `.apontamentos` | não | lista | até 60 |
| `..numero` | sim | inteiro | 1 a 60, único na correção |
| `..tipo` | sim | texto | `erro`, `atencao`, `acerto` ou `sugestao` |
| `..trecho` | sim | texto | até 1000: copiado do texto corrido da resposta, exatamente |
| `..ocorrencia`, `..linha` | não | inteiro | a vez do trecho (1 a 200) ou a linha da folha em que ele começa (1 a 300), não as duas; sem elas, a primeira vez |
| `..categoria` | não | texto | até 40 ("Concordância", "Tese") |
| `..titulo` | sim | texto | até 100 |
| `..comentario` | não | markdown | até 4000 |
| `..sugestao` | não | texto | até 1000: o trecho reescrito |
| `.documento` | sim | markdown | até 60 000: a explicação livre; `[N](#apontamento-N)` leva ao apontamento N |

| Situação | Mensagem (exemplo real) |
|---|---|
| contra o banco | `correcoes[0].resposta: a resposta 9999 não existe (a ferramenta lista as respostas: respostas --pendentes)` · `correcoes[0].resposta: a resposta 3 é de uma questão "curta": o app a confere e o dono marca certa ou errada (a curta não tem correção do agente)` |
| trechos | `correcoes[0].apontamentos[0].trecho: o trecho "Constituição Federal" não está na resposta 4 (copie do texto corrido que a ferramenta mostra, exatamente, sem as quebras das linhas da folha)` · `...trecho: o trecho "Portanto" não começa na linha 2 (ele está na linha 6)` · `...trecho: o trecho "eficiência" aparece 2 vez(es) na resposta (ocorrencia 3)` · `correcoes[0].apontamentos[0].linha: diga a vez do trecho pela ocorrencia ou pela linha, não pelas duas` |
| notas e repetições | `correcoes[0].nota: a nota 11 passa da máxima 10` · `correcoes[0].nota_max: nota e nota_max andam juntas (a nota sobre a máxima: 8.5 de 10)` · `correcoes[0].apontamentos[1].numero: o apontamento 1 já existe em correcoes[0].apontamentos[0]` |
| campos | `autor: "dono" não é um agente (use claude, codex ou gemini)` · `correcoes[0].documento: campo obrigatório ausente` · `correcoes[0].apontamentos[0].tipo: "nota" não é um valor válido (use erro, atencao, acerto ou sugestao)` |

O resumo: `Importado: correções de <autor> — 1 nova, 0 trocadas`.
