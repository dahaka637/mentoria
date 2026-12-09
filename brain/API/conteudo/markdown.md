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
| HTML seguro | `<br>`, `<sub>`, `<sup>`, `<mark>`, `<kbd>`, `<u>`, `<img>`, `<details>`/`<summary>` | **dialeto** |
| Emoji e símbolos | o caractere direto: `✔ ✘ ☐ ➜ ⑩ 💡 📌 1️⃣ 👨‍⚖️` | Unicode |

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
- **Links** sublinhados na cor de link; `http(s)` abre no navegador, `#âncora` rola até o título (a âncora é o título em minúsculas, com `-` no lugar dos espaços e sem pontuação, como no GitHub: `## Prazos da lei` → `#prazos-da-lei`; acentos podem faltar no link). Um título repetido ganha o primeiro sufixo livre: `## X`, `## X-2`, `## X` dão `#x`, `#x-2` e `#x-1`.
- **Rodapés** numerados, no fim, depois de uma régua curta; o número sobrescrito leva até a nota, e o número da nota volta à referência.
- **Tarefas** com a caixa do app, só de leitura; a feita fica apagada.
- Caractere que a fonte do texto não tem sai da Inter e, depois, da fonte de matemática.

## O que não existe

- HTML fora da lista acima (`<div>`, `<span style>`, `<script>`, `<table>`, `<iframe>`…): fica como texto.
- Emoji colorido: os emoji saem em preto e branco, na cor do texto, e as cores não aparecem (🔴, 🟡 e 🟢 só se distinguem pela hachura do desenho; para dizer bom e ruim, use palavras, ou ✔ e ✘); uma bandeira (🇧🇷) sai como as duas letras.
- Diagramas (mermaid), emoji por código (`:smile:`), wikilinks (`[[nota]]`), listas de definição, abreviações, atributos de título (`# T {#id}`), índice automático, citações bibliográficas: ficam como texto ou bloco de código comum.
- Imagens remotas (`![x](https://…)`): o link fica na nota, mas o app só desenha imagens que vieram com ela.
- Tabelas sem a linha delimitadora, ou com cabeçalho de outro tamanho: viram parágrafo.

## Limites

Nada derruba o parser: qualquer texto é aceito.

- Até 32 contêineres aninhados (citações, chamadas, listas e itens, rodapés, `<details>`); o marcador que passaria disso fica como texto. Dentro de um parágrafo, até 32 níveis de ênfases, links e imagens uns dentro dos outros; o excesso fica como texto.
- Até 128 colunas por tabela; nota de até 64 MiB.
- Bytes que não são UTF-8 válido viram `�` (U+FFFD).

## Armadilhas comuns

- **Quatro espaços** no começo de um parágrafo fazem um bloco de código.
- **Lista logo depois de um parágrafo** funciona (com `-`, `*`, `+` ou `1.`); com outro número, ponha uma linha em branco antes.
- **Tabela colada num parágrafo**: a última linha do parágrafo vira o cabeçalho. Separe com uma linha em branco.
- **`_` em nomes** (`art_5_inciso`) não fazem itálico; `*` sim (em `2*3*4`, o 3 sai em itálico): escape com `\*` ou use `$2 \cdot 3 \cdot 4$`.
- **`$` de dinheiro** não precisa de escape (`R$ 10`); só um par como `$10$` vira fórmula.
- **`^` e `~`** precisam de par sem espaço dentro: `10^3^`, não `10^3`.
- **`---` logo abaixo de uma linha de texto** a transforma em título (setext); para uma linha horizontal, deixe uma linha em branco antes.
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
