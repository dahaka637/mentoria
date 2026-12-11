# O markdown das notas

O dialeto em que você escreve as notas de revisão, os enunciados e as explicações das questões, as discursivas, as observações da Evolução e as notas do plano: o que o app entende, como escrever e o que **não** existe. O formato do arquivo de notas e as mensagens da importação estão em [notas.md](notas.md#o-formato); como escrever uma boa nota, em [notas.md](notas.md).

Em uma linha: **CommonMark 0.31.2 + GitHub (GFM) + algumas extensões no estilo do MarkText e do Obsidian**, sem HTML arbitrário. Se você escreve Markdown do GitHub, quase tudo já funciona; as extensões estão marcadas com **(dialeto)**.

## O que existe

| Recurso | Como escrever | Origem |
|---|---|---|
| Títulos | `# Título` a `###### Título`; ou sublinhado com `===`/`---` | CommonMark |
| Parágrafos e quebras | linha em branco separa parágrafos; quebra forçada: `\` ou dois espaços no fim da linha, ou `<br>` | CommonMark |
| Ênfase, negrito | `*itálico*`, `_itálico_`, `**negrito**`, `__negrito__`, `***os dois***` | CommonMark |
| Tachado | `~~riscado~~` | GFM |
| Destaque | `==marca-texto==` | **dialeto** |
| Marcações | `[texto]{.erro}` (a cor do texto), `[texto]{.marca .certo}` (o marca-texto colorido), `[STF]{.etiqueta .info}` (a etiqueta) | **dialeto** (pandoc) |
| Sobrescrito, subscrito | `x^2^`, `H~2~O` | **dialeto** |
| Código | `` `inline` ``; bloco com ```` ``` ```` (ou `~~~`) e a linguagem: ```` ```python ```` | CommonMark |
| Matemática | `$x^2$`, `$$\sum x$$`, bloco `$$ … $$` ou ```` ```math ```` | **dialeto** |
| Links | `[texto](https://…)`, `[texto][ref]` + `[ref]: https://…`, `<https://…>`, `www.site.com`, `https://…`, `a@b.com` | CommonMark + GFM |
| Imagens | `![descrição](figura.png)`, com tamanho e alinhamento: `{largura=60% alinhar=centro}` | CommonMark + **dialeto** |
| Listas | `-`, `*`, `+` ou `1.`, `1)`; aninhadas pela indentação | CommonMark |
| Tarefas | `- [ ] a fazer`, `- [x] feito` | GFM |
| Citações | `> texto` | CommonMark |
| Chamadas | `> [!dica] Título` (tipos abaixo); recolhíveis com `+`/`-` | **dialeto** (GitHub/Obsidian) |
| Tabelas | `\| a \| b \|` com a linha `\|---\|:-:\|` | GFM |
| Notas de rodapé | `texto[^1]` e, em qualquer lugar, `[^1]: a nota` | GFM |
| Linha horizontal | `---`, `***` ou `___` sozinhos na linha | CommonMark |
| Front matter | `---` na primeira linha, YAML, `---` | **dialeto** |
| Gráficos | bloco ```` ```grafico ```` com linhas `chave: valor` (barras, linhas, pizza, rosca, radar) | **dialeto** |
| Desenhos | bloco ```` ```svg ```` com o SVG (esquemas, fluxos, linhas do tempo, mapas) | **dialeto** |
| Cartões | `> [!cartao] Frente` e o verso no corpo; os seguidos formam um baralho | **dialeto** |
| Teste | `> [!teste] Enunciado` com as alternativas numa lista de tarefas (`[x]` a certa) | **dialeto** |
| Lacunas | `{{resposta}}` ou `{{resposta::dica}}` no meio do texto | **dialeto** |
| HTML seguro | `<br>`, `<sub>`, `<sup>`, `<mark>`, `<kbd>`, `<u>`, `<img>`, `<details>`/`<summary>` | **dialeto** |
| Emoji e símbolos | o caractere direto: `✔ ✘ ☐ ➜ ⑩ ├── 💡 📌 1️⃣ 👨‍⚖️ 🇧🇷` (os emoji, coloridos) | Unicode |

## Blocos

**Títulos.** `#` a `######` seguidos de espaço (`#Título` sem espaço é texto). O primeiro título da nota costuma ser o nome dela.

**Listas.** O conteúdo de um item começa depois do marcador e de 1 a 4 espaços; para pôr um parágrafo, código ou sublista dentro do item, indente até essa coluna:

```markdown
1. Primeiro passo.

   Continuação do primeiro passo (3 espaços: a coluna depois de "1. ").

   - subitem
2. Segundo passo.
```

Uma lista é **justa** (itens colados) ou **solta** (linha em branco entre itens, desenhada com mais espaço). Uma lista numerada só interrompe um parágrafo se começa em `1.`; para começar em outro número, deixe uma linha em branco antes.

**Tarefas.** `- [ ] texto` ou `- [x] texto` (também `[X]`), com espaço depois do `]`.

**Código.** Cercas de três ou mais crases (ou `~`), com a linguagem logo depois. Dentro, nada é interpretado. Quatro espaços de indentação também fazem um bloco de código: cuidado ao indentar parágrafos.

**Tabelas.** A segunda linha delimita as colunas e dá o alinhamento (`:--` esquerda, `:-:` centro, `--:` direita). O cabeçalho precisa ter o mesmo número de células da linha delimitadora; as linhas de baixo podem ter menos (o resto fica vazio) ou mais (o excesso some). `|` dentro de uma célula: `\|`. Células só têm conteúdo de uma linha (ênfase, código, links e matemática sim; listas e parágrafos não). Até 128 colunas.

```markdown
| Prazo | Quem | Base legal |
|:------|:----:|-----------:|
| 5 dias | servidor | art. 132 |
```

**Notas de rodapé.** `[^rótulo]` no texto (sem espaços no rótulo) e a definição `[^rótulo]:` em qualquer lugar; as linhas seguintes da definição, indentadas com 4 espaços, continuam nela. São numeradas na ordem em que aparecem e desenhadas no fim; definição sem referência some, e referência sem definição fica como texto.

**Front matter (dialeto).** Só na primeira linha da nota: `---`, o YAML, e `---` (ou `...`). É guardado como está e não aparece na leitura. Como no pandoc, só vale um mapa de `chave: valor` logo abaixo do `---`: cada linha é uma chave (`titulo: Crase`, `tags:`), a continuação de uma (recuada, ou um item `- lp` de lista), um comentário (`#`) ou uma linha em branco, com ao menos uma chave antes do fechamento. Linha em branco logo depois do `---`, texto comum (`Texto`, `chave:sem-espaço`) ou só comentários: não é front matter, e o `---` é uma linha horizontal. Sem a linha de fechamento, também não. Uma chave o app lê: `subtitulo: …` (uma linha, aspas em volta opcionais) vira a linha fina sob o título na leitura da nota.

## Chamadas (dialeto)

Uma citação cuja primeira linha é `[!tipo]` vira uma caixa destacada, no estilo do GitHub e do Obsidian:

```markdown
> [!importante] Prazo de posse
> 30 dias contados da publicação do ato de provimento (art. 13, § 1º).
```

| Tipo | Sinônimos aceitos | Para quê |
|---|---|---|
| `nota` | `note` | observação neutra |
| `dica` | `tip` | macete, atalho de memória |
| `importante` | `important` | o que cai na prova |
| `atencao` | `atenção`, `warning` | pegadinha, exceção |
| `cuidado` | `caution` | erro comum, confusão entre institutos |
| `exemplo` | `example` | caso concreto |
| `pergunta` | `question` | pergunta de recuperação ativa |
| `resposta` | `answer` | a resposta dela |
| `cartao` | `cartão`, `flashcard` | cartão de memória ([Cartões](#cartões)) |
| `teste` | `quiz` | teste com alternativas ([Teste](#teste)) |

- Maiúsculas e acentos não importam (`[!ATENÇÃO]` = `[!atencao]`). Tipo desconhecido não vira chamada: fica uma citação comum, com o `[!…]` à vista.
- O título é o resto da primeira linha (pode ter ênfase, código, matemática); sem título, o app usa o nome do tipo.
- `+` ou `-` logo depois do `]` deixam a chamada **recolhível**: `+` começa aberta, `-` começa fechada. É o jeito de esconder a resposta numa pergunta de revisão:

```markdown
> [!pergunta]- Qual o prazo de prescrição da demissão?
> 5 anos (art. 142, I).
```

- Chamadas podem ficar umas dentro das outras (`> > [!resposta]-`), e o corpo aceita qualquer bloco (listas, tabelas, código).

## Inline

**Ênfase.** As regras do CommonMark: `*` funciona no meio da palavra (`super*cali*fragil`), `_` não (`nome_de_variavel` fica como está). Para um `*` literal: `\*`.

**Destaque, sobrescrito, subscrito (dialeto).**

- `==texto==`: exatamente dois `=` de cada lado; `a == b` (com espaços) fica texto.
- `^texto^` e `~texto~`: **sem espaço dentro** (regra do pandoc). `2^10^`, `H~2~O`, `x^*n*^` funcionam; `~5 km~` fica texto. Para espaço dentro, use `<sup>` / `<sub>`.
- `~~tachado~~` continua tachado; `~~~` fica texto.

**Marcações (dialeto).** Um trecho entre colchetes seguido, sem espaço, das classes entre chaves (o *span* do pandoc) ganha cor, marca-texto ou etiqueta. Os **tons** são os da leitura, que valem nos dois temas: `.info` (o sálvia: o conceito, a informação), `.alerta` (o âmbar: o prazo, a exceção), `.erro` (o vermelho: o vedado, o errado), `.certo` (o verde: o permitido, o certo) e `.suave` (o texto secundário). Sozinho, o tom pinta o texto; com `.marca`, vira o marca-texto daquele tom (sem tom, o amarelo do `==destaque==`); com `.etiqueta`, uma etiqueta pequena, a pílula no tom (sem tom, neutra):

```markdown
A dispensa é [permitida]{.certo} nos casos do art. 75; fora deles, é [vedada]{.erro}.
O recurso cabe em [10 dias]{.marca .alerta}, contados da [ciência]{.marca}.
[STF]{.etiqueta .info} [Cai muito]{.etiqueta .alerta} A súmula 473 permite a anulação...
```

- No máximo um tom, e `.marca` ou `.etiqueta` (não os dois); dentro dos colchetes vale qualquer marcação em linha (ênfase, links, fórmulas), e os spans aninham.
- Uma classe desconhecida (`{.azul}`), repetida ou fora da regra, ou um espaço entre `]` e `{`, deixa tudo como texto, à vista: assim o erro aparece.
- A etiqueta não quebra a linha: textos curtos ("STF", "Súmula 473", "Lei seca", "Pegadinha").
- Use os tons com sentido fixo na nota inteira (o vermelho sempre para o vedado, por exemplo); cor demais vira ruído.

**Links.** `[texto](destino "título opcional")`, por referência (`[texto][ref]`, `[ref][]`, `[ref]` com `[ref]: destino` em algum lugar), `<https://…>`, `<a@b.com>` e, sem marcação, `www.site.com`, `https://…` e e-mails (a pontuação do fim, como o ponto final, fica fora do link). Destino com espaço: `<arquivo com espaço.pdf>`.

**Imagens.** `![descrição](arquivo.png "título")`: a descrição é o texto alternativo e a legenda. As imagens de uma nota vão junto com ela no arquivo de notas ([o formato](notas.md#o-formato)); o app não busca imagens na rede. **(dialeto)** Logo depois da imagem, sem espaço, os atributos entre chaves:

```markdown
![Organograma](organograma.png){largura=60% alinhar=centro}
![Fluxo](fluxo.png){largura=320 altura=180}
```

| Atributo | Valores |
|---|---|
| `largura` | `60%` (da coluna de leitura, 1 a 100), `320` ou `320px` (pontos de tela) |
| `altura` | idem (sem a outra medida, a proporção da imagem é mantida) |
| `alinhar` | `esquerda`, `centro`, `direita` |

Qualquer atributo inválido (nome desconhecido, `150%`, `alinhar=meio`) faz o `{…}` inteiro ficar como texto, à vista: assim o erro aparece.

**Quebras de linha.** Uma quebra simples dentro do parágrafo vira espaço; para quebrar de fato: `\` no fim da linha (preferível: é visível), dois espaços no fim, ou `<br>`.

**Escapes e entidades.** `\` antes de qualquer pontuação ASCII a deixa literal (`\*`, `\_`, `\$`, `\|`, `\#`). Entidades HTML funcionam: `&nbsp;`, `&copy;`, `&#167;` (§), `&#x2192;` (→).

## Matemática (dialeto)

Escrita em LaTeX de matemática; o subconjunto aceito está em [Fórmulas](#fórmulas), abaixo.

| Forma | Uso |
|---|---|
| `$…$` | fórmula no meio do texto |
| `$$…$$` no texto | fórmula em destaque (sozinha num parágrafo, ocupa a linha) |
| bloco `$$` … `$$` (cada `$$` sozinho na linha) | fórmula de várias linhas |
| ```` ```math ```` … ```` ``` ```` | o mesmo, como cerca de código |

O conteúdo é cru, como num code span: `*`, `_` e `\` dentro não são Markdown. As regras do `$` (as do pandoc e do KaTeX) evitam pegar dinheiro por engano:

- o `$` de abertura precisa de um não-espaço logo depois; o de fechamento, de um não-espaço logo antes e **sem dígito logo depois**;
- por isso `R$ 5,00 e R$ 10,00`, `R$5 e R$10` e `de $20 a $30` ficam texto;
- `\$` é um cifrão literal, também dentro da fórmula (`$a\$b$`). Dentro dela a barra escapa o caractere seguinte, então `\\` é uma barra escapada e o `$` depois dela fecha: `$a\\$ e $b$` são duas fórmulas.

```markdown
A área do círculo é $\pi r^2$, e o custo foi de R$ 250,00.

$$
\text{juros} = C \cdot i \cdot t
$$
```

## Gráficos (dialeto)

Um bloco de código com a linguagem `grafico`, em linhas `chave: valor`. Linhas vazias e começadas por `#` são ignoradas; chaves sem acento ou com acento valem igual (`titulo` = `título`).

```grafico
tipo: barras
titulo: R$ 100,00 depois de cada passo
subtitulo: dois aumentos de 10% contra um de 20%
rotulos: Início | +10% | +10% de novo | +20% de uma vez
serie: Preço | 100 | 110 | 121 | 120
prefixo: R$
casas: 2
destaque: 3
nota: Fonte: as contas do exemplo.
```

| Chave | Valor | Obrigatória |
|---|---|---|
| `tipo` | `barras`, `linhas`, `pizza`, `rosca` ou `radar` | sim |
| `rotulos` | as categorias, separadas por `\|` (até 64) | sim |
| `serie` | `nome \| valor \| valor ...`, um valor por rótulo; repita a linha para mais séries (até 8) | sim, uma |
| `titulo`, `subtitulo` | texto acima do gráfico | não |
| `prefixo`, `sufixo` | junto de cada valor: `R$` vai antes com espaço; `%` cola no número; outro sufixo (`h`, `m²`) vai com espaço | não |
| `casas` | casas decimais mostradas, de 0 a 4 (sem ela, as que os valores têm) | não |
| `destaque` | o número do rótulo em destaque (1, 2...): só nas barras de uma série; as outras ficam esmaecidas | não |
| `max` | o topo do eixo (barras, linhas, radar); sem ele, o maior valor | não |
| `nota` | texto pequeno embaixo (a fonte dos dados) | não |

- **Números:** ponto ou vírgula como separador decimal (`62,73` ou `62.73`), sem separador de milhar (`54020,41`, nunca `54.020,41`). Na tela saem no formato brasileiro (`R$ 54.020,41`).
- **Barras** começam sempre no zero (valores negativos descem da régua); com mais de uma série, ficam agrupadas, com a legenda em cima. **Linhas** mostram a variação: com valores positivos e próximos, o eixo começa perto do menor. **Pizza** e **rosca** têm uma série só, sem valores negativos, e a legenda ao lado com o valor e a porcentagem. **Radar** precisa de 3 rótulos ou mais; os eixos começam em cima, no sentido horário.
- Cores: a primeira série no sálvia (a cor da informação), a segunda no âmbar, as outras nas cores das matérias; nunca o verde (que é de progresso). Todo gráfico tem **Ver tabela**, que troca o desenho pelos mesmos números numa tabela.
- Um bloco inválido aparece como código, em vermelho, com o motivo e a linha ("linha 3: 1 valores para 2 rótulos"): o erro fica à vista.

## Desenhos (dialeto)

Um bloco de código com a linguagem `svg` vira um desenho: um esquema, um fluxo, uma linha do tempo, um mapa mental, a estrutura de um instituto, qualquer figura que ajude a lembrar. O SVG é desenhado pelo próprio app (sem rede, script nem arquivo de fora), com as fontes e as cores da leitura:

```svg
<svg viewBox="0 0 520 120" xmlns="http://www.w3.org/2000/svg">
  <title>As fases da licitação (Lei 14.133/2021)</title>
  <defs>
    <marker id="seta" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto">
      <path d="M0 0 L10 5 L0 10 z" fill="var(--suave)"/>
    </marker>
  </defs>
  <style>
    rect { fill: var(--cartao); stroke: var(--borda); }
    text { font-size: 14px; text-anchor: middle; dominant-baseline: middle; }
    line { stroke: var(--suave); stroke-width: 1.5; marker-end: url(#seta); }
    .atual { fill: var(--info); stroke: none; }
  </style>
  <rect x="10" y="35" width="140" height="50" rx="10"/>
  <text x="80" y="60">Preparatória</text>
  <line x1="150" y1="60" x2="188" y2="60"/>
  <rect x="190" y="35" width="140" height="50" rx="10"/>
  <text x="260" y="60">Divulgação</text>
  <line x1="330" y1="60" x2="368" y2="60"/>
  <rect class="atual" x="370" y="35" width="140" height="50" rx="10"/>
  <text x="440" y="60" fill="var(--fundo)">Julgamento</text>
</svg>
```

- **Tamanho:** o `width` e o `height` do `<svg>`, em pontos de tela (`width="100%"`: a coluna inteira); sem eles, o do `viewBox`, um ponto por unidade. Maior que a coluna, ele encolhe até ela (e o texto de dentro junto: com 14 unidades ou mais, ele continua legível). Fica centrado e sem moldura: o fundo é o do desenho (sem um `rect` de fundo, a página aparece por trás).
- **Legenda:** o `<title>` do `<svg>` vira "Figura N. …" embaixo, numerada junto com as imagens; sem ele, não há legenda.
- **Cores e tema:** escreva para o fundo claro. No tema escuro, as cores fixas (`#1565c0`, `red`, `rgb(…)`) têm a luminosidade invertida, com o mesmo matiz: o branco vira quase preto, o azul-claro vira azul-escuro, o vermelho continua vermelho. As cores do tema valem nos dois sem inversão, e são as que combinam com a leitura: `currentColor` (a cor do texto, também o preenchimento padrão, no lugar do preto do SVG) e `var(--nome)` (com reserva: `var(--nome, #cor)`):

| Variável | O que é |
|---|---|
| `--texto` | o texto principal (títulos, rótulos fortes) |
| `--corpo` | o texto das notas |
| `--suave` | texto secundário, setas, traços |
| `--fraco` | o terceiro nível: legendas discretas, eixos |
| `--fundo` | o fundo da página (o texto sobre uma caixa `--info`) |
| `--cartao` | o fundo de uma caixa |
| `--borda` | a borda de uma caixa |
| `--linha` | divisórias finas, grades |
| `--info` | o sálvia: o destaque principal, o "aqui" |
| `--alerta` | âmbar: atenção, exceção, prazo |
| `--erro` | vermelho: o vedado, o errado |
| `--certo` | verde: o certo, o permitido (pouco: é a cor do feito no app) |
| `--destaque` | o fundo do marca-texto |
| `--materia-1` a `--materia-6` | as seis cores das matérias |

- **Texto:** `<text>` e `<tspan>`, com `x`, `y`, `dx`, `dy`, `text-anchor` (`start`, `middle`, `end`), `dominant-baseline` (`middle`, `central`, `hanging`...), `font-size`, `font-weight` (`normal`, `500`, `bold`), `font-style` e a família genérica: `sans-serif` (a Inter, o padrão), `serif` (a Literata), `monospace` (a JetBrains Mono). Não há quebra automática: cada linha é um `<tspan x="…" dy="1.2em">`. Emoji saem coloridos.
- **O que funciona:** as formas (`rect` com `rx`, `circle`, `ellipse`, `line`, `polyline`, `polygon` e `path`, com todos os comandos e os arcos), `g`, `defs`, `use` e `symbol`, `svg` dentro de `svg`, `transform`, `viewBox` e `preserveAspectRatio`, degradês (`linearGradient`, `radialGradient`), marcadores (as pontas de seta: `marker` com `orient="auto"`), tracejado (`stroke-dasharray`), opacidades (`opacity` em camada), `fill-rule` e o CSS do `<style>` (seletores de tipo, classe, id e `*`, compostos, com descendente e filho, a especificidade e o `!important`).
- **O que fica de fora** (ignorado; o resto sai): `filter` (sombra, desfoque), `mask`, `clipPath`, `pattern`, `image`, `foreignObject`, `textPath`, scripts e animações.
- **Erro:** um SVG que não é XML válido aparece como código, em vermelho, com o motivo e a linha num comentário no fim (`<!-- desenho inválido: linha 4: … -->`): o erro fica à vista.
- **Confira** a nota no `mentoria-headless` ([outras-ferramentas.md](../outras-ferramentas.md)), nos dois temas, antes de entregar: o desenho que você imaginou nem sempre é o que sai.

## Estudo ativo (dialeto)

Além da pergunta de recuperação ativa (`> [!pergunta]-`), três formas de o dono testar a memória dentro da nota: cartões, testes e lacunas. O que ele vira, responde e abre fica na tela enquanto o app está aberto; não vai para o banco (você não vê o resultado).

### Cartões

`> [!cartao] Frente`, e o corpo é o verso (aceita `[!cartão]` e `[!flashcard]`). Cartões seguidos (só linhas em branco entre eles) formam um **baralho**: um cartão por vez, "Cartão 2 de 5", **Mostrar verso**, e as setas do anterior e do próximo, em ciclo (← e → pelo teclado):

```markdown
> [!cartao] Prazo do recurso administrativo (Lei 9.784/1999)?
> **10 dias**, contados da ciência ou da divulgação oficial da decisão (art. 59).

> [!cartao] Se a autoridade não reconsidera, quem decide o recurso?
> A autoridade **superior**, em até 30 dias (art. 59, § 1º).
```

- A frente é o título: uma linha, com ênfase, fórmula, código, lacuna. Sem frente (`> [!cartao]` sozinho), é uma chamada comum.
- O verso aceita qualquer bloco: listas, tabelas, fórmulas, desenhos.
- Qualquer outro bloco entre dois cartões (um parágrafo, um título) separa os baralhos.

### Teste

`> [!teste] Enunciado` com as alternativas numa lista de tarefas (aceita `[!quiz]`):

```markdown
> [!teste] (CEBRASPE) A revogação do ato administrativo produz efeitos retroativos.
> - [ ] Certo
> - [x] Errado
>
> A revogação tem efeitos *ex nunc*: retira um ato válido, por conveniência e oportunidade. Quem retroage é a anulação.
```

- O enunciado é o título e os blocos antes das alternativas (um texto-base, uma tabela, um desenho).
- As alternativas são a primeira lista com uma tarefa marcada: `[x]` é a certa (pode haver mais de uma), `[ ]` as erradas, de 2 a 26, com as letras A, B, C...; "Certo" e "Errado", nessa ordem, ganham C e E, como no CEBRASPE. Cada alternativa é uma linha de texto (ênfase, fórmula, código em linha).
- O que vem depois da lista é o **comentário**: aparece quando o dono responde, com a certa em verde e a escolhida errada em vermelho (como em Questões); **Refazer** volta ao começo. Os testes são numerados na nota ("Teste 1").
- Sem uma lista com `[x]`, ou com mais de 26 itens, o teste é uma chamada comum (a lista aparece como tarefas).
- O teste da nota não conta no desempenho do dono: as questões que contam vão pelo [formato de questões](questoes.md).

### Lacunas

`{{resposta}}` no meio do texto vira uma lacuna: uma caixa do tamanho da resposta que a mostra ao clique (e a esconde de novo). `{{resposta::dica}}` põe a dica na caixa fechada:

```markdown
Os atributos do ato são a {{presunção de legitimidade}}, a {{imperatividade}} e a {{autoexecutoriedade::A...}}.
```

- A resposta e a dica são texto simples, sem ênfase, link nem fórmula (como o código em linha), e fecham no primeiro `}}`; para um `{{` literal, `\{{`.
- A lacuna não quebra a linha: respostas curtas (uma palavra, uma expressão, um número).
- Vale no texto corrido, nas listas, nas tabelas e nos títulos dos cartões e dos testes.

## HTML

Não há HTML arbitrário: só estas tags viram formatação, e todo o resto aparece como texto, com os sinais `<` e `>` à vista.

| HTML | Vira |
|---|---|
| `<br>`, `<br/>` | quebra de linha |
| `<sub>…</sub>`, `<sup>…</sup>` | subscrito, sobrescrito (aceitam espaço dentro) |
| `<mark>…</mark>` | destaque |
| `<kbd>…</kbd>` | tecla (`<kbd>Ctrl</kbd>+<kbd>C</kbd>`) |
| `<u>…</u>` | sublinhado |
| `<img src="a.png" alt="…" width="50%" height="120" align="center">` | imagem (`align`: `left`, `center`, `right`) |
| `<details>` + `<summary>` | chamada recolhível (fechada; com `<details open>`, aberta) |
| `<!-- comentário -->` | some (não aparece na leitura) |

As tags de par (`<sub>`, `<mark>`, …) precisam abrir e fechar no mesmo parágrafo e no mesmo nível de ênfase; sem par, ficam como texto. `<details>`:

```markdown
<details>
<summary>Resposta</summary>

O conteúdo aceita **qualquer** Markdown (separado das tags por linhas em branco).

</details>
```

## Como cada elemento aparece

Na leitura, na largura que a tela der, com o texto corrido justificado:

- **Texto:** Literata 19 sobre 31 (negrito em SemiBold, itálico, os dois); títulos `#` e `##` na Literata dos títulos do app, `###` em Literata SemiBold, `####` a `######` em Inter. A quebra de linha é nos espaços, depois de hífen entre letras (`pré-qualificação`), de barra antes de letra ou número e de travessão; não há hifenização (palavra maior que a linha quebra por letra); `R$ 100`, `§ 1º` e `nº 14.133` não separam o símbolo do número.
- **Código** em JetBrains Mono, num fundo; o bloco não quebra linhas e rola na horizontal (roda horizontal, Shift + roda ou ← e → com o foco nele). Sem realce de sintaxe.
- **Fórmulas** em linha alinhadas pela linha de base (a linha cresce o que a fórmula pedir); em destaque, centradas e, se mais largas que a coluna, rolando na horizontal.
- **Tabelas** em Inter 15, colunas na largura do conteúdo (o texto quebra dentro da célula); se nem a menor largura de cada coluna couber, a tabela rola na horizontal.
- **Imagens** na largura de `{largura=…}` (sem ela, o tamanho dela em pontos, encolhida até a coluna), centradas (ou como `alinhar` mandar), com cantos arredondados e a legenda "Figura N." embaixo (o título da imagem ou, sem ele, a descrição). Imagem sem descrição e sem título não tem legenda nem número. A que não veio com a nota vira um quadro "Imagem não encontrada: …", e a que não decodifica, "Não foi possível exibir esta figura." (a legenda continua embaixo).
- **Chamadas** com o ícone e a cor do tipo (Dica e Importante no sálvia, Atenção e Cuidado em âmbar, as outras neutras); recolhíveis com o chevron e o título clicável, que abrem e fecham animados; `[!pergunta]-` vira a pergunta de recuperação ativa ("Pergunta N", Mostrar resposta). O aberto ou fechado fica lembrado enquanto o app está aberto.
- **Cartões e testes** no desenho da pergunta: o fundo neutro, o rótulo ("Cartão 2 de 5", "Teste 1"), o enunciado em Literata 18,5 e, revelado, a régua com "Verso" ou "Comentário". As alternativas do teste são linhas com a letra num ladrilho, como em Questões. O cartão à vista e a resposta ficam lembrados enquanto o app está aberto.
- **Marcações:** o texto no tom; o marca-texto no tom, translúcido, atrás do texto (como o `==destaque==`); a etiqueta em Inter SemiBold menor, numa pílula no tom.
- **Lacunas** numa caixa sálvia do tamanho da resposta (ou da dica, a maior), com a dica em itálico; aberta, a resposta na cor do texto.
- **Desenhos** centrados, no tamanho do `<svg>` (encolhidos até a coluna), sem moldura, com a legenda "Figura N." do `<title>`.
- **Links** sublinhados na cor de link; `http(s)` abre no navegador, `#âncora` rola até o título (a âncora é o título em minúsculas, com `-` no lugar dos espaços e sem pontuação, como no GitHub: `## Prazos da lei` → `#prazos-da-lei`; acentos podem faltar no link). Um título repetido ganha o primeiro sufixo livre: `## X`, `## X-2`, `## X` dão `#x`, `#x-2` e `#x-1`.
- **Rodapés** numerados, no fim, depois de uma régua curta; o número sobrescrito leva até a nota, e o número da nota volta à referência.
- **Tarefas** com a caixa do app, só de leitura; a feita fica apagada.
- Caractere que a fonte do texto não tem sai da Inter, da fonte de matemática ou das de símbolos (setas, técnicos, Braille, xadrez, cartas, os desenhos de caixa `├── │ └──` das árvores, na mono); o de outra escrita que nenhuma tem (hebraico, árabe, chinês) sai como o glifo do bloco dele (um quadro com o símbolo da escrita), nunca como caixa vazia.
- **Emoji** saem coloridos, pelo Unicode: o que é emoji por padrão (✅ 💡 📌 ⚠️ 🔴) e toda sequência (o keycap 1️⃣, o tom de pele 👍🏽, as figuras unidas 👨‍⚖️, as bandeiras 🇧🇷); os símbolos que são texto por padrão (✔ ✘ ❤ ☺ ™ ©) saem na cor do texto, como letras, e só viram emoji com o seletor U+FE0F logo depois (`✔️`).

## O que não existe

- HTML fora da lista acima (`<div>`, `<span style>`, `<script>`, `<table>`, `<iframe>`…): fica como texto.
- Diagramas em mermaid ou PlantUML (desenhe em SVG: [Desenhos](#desenhos-dialeto)), emoji por código (`:smile:`), wikilinks (`[[nota]]`), listas de definição, abreviações, atributos de título (`# T {#id}`), índice automático, citações bibliográficas: ficam como texto ou bloco de código comum.
- Imagens remotas (`![x](https://…)`): o link fica na nota, mas o app só desenha imagens que vieram com ela.
- Tabelas sem a linha delimitadora, ou com cabeçalho de outro tamanho: viram parágrafo.

## Limites

Nada derruba o parser: qualquer texto é aceito.

- Até 32 contêineres aninhados (citações, chamadas, listas e itens, rodapés, `<details>`); o marcador que passaria disso fica como texto. Dentro de um parágrafo, até 32 níveis de ênfases, links e imagens uns dentro dos outros; o excesso fica como texto.
- Até 128 colunas por tabela; nota de até 64 MiB.
- Desenho de até 4096 pontos de tela de lado e 8 milhões de pixels (maior, ele encolhe), 100 000 elementos e um teto de trabalho (os pontos das formas e os pixels pintados): passou, o resto do desenho não sai.
- Teste de 2 a 26 alternativas.
- Bytes que não são UTF-8 válido viram `�` (U+FFFD).

## Armadilhas comuns

- **Quatro espaços** no começo de um parágrafo fazem um bloco de código.
- **Lista logo depois de um parágrafo** funciona (com `-`, `*`, `+` ou `1.`); com outro número, ponha uma linha em branco antes.
- **Tabela colada num parágrafo**: a última linha do parágrafo vira o cabeçalho. Separe com uma linha em branco.
- **`_` em nomes** (`art_5_inciso`) não fazem itálico; `*` sim (em `2*3*4`, o 3 sai em itálico): escape com `\*` ou use `$2 \cdot 3 \cdot 4$`.
- **`$` de dinheiro** não precisa de escape (`R$ 10`); só um par como `$10$` vira fórmula.
- **`^` e `~`** precisam de par sem espaço dentro: `10^3^`, não `10^3`.
- **`---` logo abaixo de uma linha de texto** a transforma em título (setext); para uma linha horizontal, deixe uma linha em branco antes.
- **`{{` no texto** abre uma lacuna quando há um `}}` depois; para as chaves literais, `\{{`.
- **`[texto] {.erro}`** (com espaço) não é marcação: as chaves vêm coladas no `]`.
- **Desenho que some no tema escuro:** um preenchimento fixo escuro (`fill="#222"`) fica claro no escuro, e o contrário; texto sem `fill` sai na cor do texto. Prefira as cores do tema (`var(--texto)`, `var(--info)`).
- **`---` na primeira linha da nota** só é front matter se a linha seguinte é `chave: valor` (veja "Front matter"); uma nota que começa com uma linha horizontal e um título não perde nada.

## Fórmulas

O LaTeX de matemática de `$…$` (em linha, no estilo de texto) e de `$$…$$` (destacada, no estilo de exibição: frações maiores, limites acima e abaixo de `\sum` e `\lim`), composto do jeito do TeX com a fonte de matemática do app (o STIX Two Math).

### Erros

Uma fórmula inválida, ou com algo fora da lista abaixo, não derruba nada: o app mostra o LaTeX cru em vermelho discreto. A mensagem (em português) diz o que houve e o byte onde foi achado, por exemplo `comando desconhecido: \foo`, `falta a '}' que fecha esta '{'`, `\left sem o \right correspondente`, `expoente duplo: use chaves, como em x^{a^b}`.

Limites: 16 384 bytes por fórmula, 40 níveis de aninhamento (grupos, argumentos, índices, ambientes), 4096 células por matriz e 65 536 glifos e traços na saída de uma fórmula (um delimitador esticado até um conteúdo alto é montado por peças; centenas de `\middle` ao lado de uma matriz de mil linhas passam do teto e dão `fórmula grande demais para desenhar`, na posição do delimitador).

### Convenções para notas de concurso

| Para | Escreva | Sai |
|---|---|---|
| Vírgula decimal | `3{,}14`, `0{,}5\%` | 3,14 e 0,5% (sem as chaves, a vírgula é pontuação e ganha espaço depois: "3, 14") |
| Milhar | `1\,000` (espaço fino) ou `1.000` | 1 000 |
| Porcentagem | `5\%` | 5% (`%` sozinho começa um comentário, como no LaTeX) |
| Palavras | `\text{se } x \geq 0`, `\text{média}` | texto reto, com acentos e os espaços como estão |
| Funções em português | `\sen`, `\tg`, `\cotg`, `\cossec`, `\arcsen`, `\arctg`, `\senh`, `\mdc`, `\mmc` | operadores retos, com o espaço certo |
| Outra função | `\operatorname{arcsec}` (`\operatorname*{arg\,max}_x` põe o limite embaixo no destaque) | |
| Graus | `30^\circ` | 30° |
| Multiplicação | `a \cdot b`, `a \times b` | |
| Juros | `M = C(1+i)^n`, `M = C\left(1+\frac{i}{100}\right)^t` | |
| Sistemas | `\begin{cases} x + y = 10 \\ x - y = 2 \end{cases}` | chave à esquerda |
| Passo a passo | `\begin{aligned} f(x) &= (x+1)^2 \\ &= x^2 + 2x + 1 \end{aligned}` | alinhado no `&` |

Letras viram itálico matemático sozinhas (`x`, `\alpha`); números, maiúsculas gregas e operadores ficam retos. Espaços digitados não contam (use `\,`, `\;`, `\quad`).

### O que é suportado

**Estrutura.** `^` e `_` (com chaves para mais de um caractere: `x^{n+1}`), primos `f'`, `f''`; `{…}` agrupa; `%` comenta até o fim da linha; letras e símbolos Unicode digitados direto (`α ≤ β → ∞`) valem como os comandos.

**Frações e raízes.** `\frac{a}{b}` (também `\frac12`), `\dfrac` (sempre grande), `\tfrac` (sempre pequena), `\cfrac` (frações contínuas), `\binom{n}{k}`, `\dbinom`, `\tbinom`, `\sqrt{x}`, `\sqrt[3]{x}`.

**Operadores grandes.** `\sum \prod \coprod \int \iint \iiint \oint \oiint \bigcup \bigcap \bigvee \bigwedge \bigoplus \bigotimes \bigodot \biguplus \bigsqcup`. No destaque, os limites de `\sum` (e de `\lim`, `\max`...) vão acima e abaixo; em linha, ao lado; `\limits` e `\nolimits` forçam. As integrais têm sempre os índices ao lado.

**Operadores com nome.** `\sin \cos \tan \cot \sec \csc \arcsin \arccos \arctan \sinh \cosh \tanh \coth \log \ln \lg \exp \arg \deg \dim \ker \hom \det \gcd \max \min \sup \inf \lim \liminf \limsup \Pr`, os brasileiros acima, `\bmod` (a mod b) e `\pmod{m}` ((mod m)).

**Delimitadores.** `\left( … \right)`, com `\middle|` no meio (`\left\{ x \;\middle|\; x > 0 \right\}`) e `\left.` / `\right.` (vazio: `\left. \frac{df}{dx} \right|_{x=0}`); tamanhos fixos `\big \Big \bigg \Bigg` e as versões `l`, `r` e `m` (`\bigl(`, `\Bigr]`, `\bigm|`). Delimitadores: `( ) [ ] \{ \} | \| \vert \Vert \lvert \rvert \lVert \rVert \langle \rangle < > \lfloor \rfloor \lceil \rceil \lgroup \rgroup / \backslash \uparrow \downarrow \updownarrow \Uparrow \Downarrow \Updownarrow`. Eles crescem até o tamanho do conteúdo, inclusive em volta de matrizes.

**Acentos e linhas.** `\hat \check \tilde \acute \grave \dot \ddot \breve \bar \vec \mathring` (sobre `i` e `j` saem sem o pingo), `\widehat \widetilde \widecheck` (largos), `\overrightarrow \overleftarrow \overleftrightarrow` (esticam), `\overline \underline`, `\overbrace{…}^{texto}` e `\underbrace{…}_{texto}`, `\overset{acima}{base}`, `\underset{abaixo}{base}`, `\stackrel{acima}{relação}`, `\not` antes de uma relação (`\not=`, `\not\in`, `\not\subset`, `\not\equiv`...).

**Fontes.** `\mathrm` (reto), `\mathit`, `\mathbf` (negrito reto, também em números e grego), `\boldsymbol` e `\bm` (negrito itálico), `\mathsf`, `\mathtt`, `\mathcal` e `\mathscr` (letras caligráficas), `\mathbb` (ℝ, ℕ, ℤ, também `\mathbb{1}`), `\mathfrak`; `\text{…}` (também `\textrm`, `\textnormal`, `\mbox`) para palavras.

**Espaços.** `\,` (fino) `\:` e `\>` (médio) `\;` (grosso) `\!` (fino negativo) `\ ` e `~` (palavra) `\enspace` `\quad` `\qquad` `\thinspace` `\medspace` `\thickspace` `\negthinspace`.

**Estilos e classes.** `\displaystyle \textstyle \scriptstyle \scriptscriptstyle`; `\mathop \mathbin \mathrel \mathord \mathopen \mathclose \mathpunct \mathinner` (mudam o espaçamento do argumento).

**Ambientes.** `matrix`, `pmatrix` ( ), `bmatrix` [ ], `Bmatrix` { }, `vmatrix` | |, `Vmatrix` ‖ ‖, `cases`, `aligned` (pares de colunas alinhados à direita e à esquerda, para `&=`) e `gathered` (linhas centradas). Colunas com `&`, linhas com `\\`, e `\\[4pt]` para espaço extra (pt, em, ex, mu, mm, cm).

**Símbolos.** Gregas `\alpha … \omega` (com `\varepsilon \vartheta \varkappa \varpi \varrho \varsigma \varphi`) e `\Gamma \Delta \Theta \Lambda \Xi \Pi \Sigma \Upsilon \Phi \Psi \Omega`. Binários `+ - * \pm \mp \times \div \cdot \ast \star \circ \bullet \setminus \cup \cap \sqcup \sqcap \uplus \oplus \ominus \otimes \oslash \odot \wedge \land \vee \lor \diamond \amalg \dagger \ddagger \triangleleft \triangleright`. Relações `= < > : \leq \le \geq \ge \leqslant \geqslant \leqq \geqq \nleq \ngeq \nless \ngtr \lesssim \gtrsim \ll \gg \neq \ne \equiv \approx \approxeq \cong \sim \simeq \asymp \propto \doteq \triangleq \coloneqq \eqqcolon \in \notin \ni \owns \subset \supset \subseteq \supseteq \subsetneq \supsetneq \nsubseteq \nsupseteq \sqsubseteq \sqsupseteq \prec \succ \preceq \succeq \mid \nmid \parallel \nparallel \perp \models \vdash \dashv \therefore \because \smile \frown \bowtie`. Setas `\to \rightarrow \leftarrow \gets \leftrightarrow \Rightarrow \Leftarrow \Leftrightarrow \longrightarrow \longleftarrow \longleftrightarrow \Longrightarrow \Longleftarrow \Longleftrightarrow \implies \impliedby \iff \mapsto \longmapsto \uparrow \downarrow \updownarrow \Uparrow \Downarrow \Updownarrow \nearrow \searrow \swarrow \nwarrow \hookrightarrow \hookleftarrow \rightleftharpoons`. Outros `\infty \emptyset \varnothing \forall \exists \nexists \partial \nabla \prime \angle \measuredangle \triangle \square \Box \blacksquare \ell \hbar \aleph \Re \Im \wp \top \bot \neg \lnot \imath \jmath \ldots \dots \cdots \vdots \ddots \checkmark \degree \colon \cdotp \backslash \vert \Vert \% \# \& \$ \_ \{ \}`.

### O que fica de fora

`\color`, `\boxed`, `\cancel`, `\xrightarrow`, `\tag` e `\label`, macros (`\newcommand`, `\def`), `\phantom`, `\substack`, `smallmatrix`, `array` com especificação de colunas e `\hline`, `align` (dentro de `$$…$$`, use `aligned`), `\\` fora de um ambiente (use `aligned` ou `gathered`), `\textbf` e `\textit` (use `\mathbf` e `\mathit`), fórmula dentro de `\text`, frações inclinadas (`\sfrac`) e as variantes de script da fonte (o recurso `ssty`; os primos já vêm altos na fonte). Se uma nota precisar de algo daqui, o caminho é pedir o comando ao módulo, não contornar com outro símbolo.
