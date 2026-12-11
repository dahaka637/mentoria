# Materiais em PDF feitos por você

Quando o aluno precisa aprender um conteúdo inteiro e falta um material bom em português, no nível do cargo, você escreve a **apostila**: um material que ensina todo o tópico, ou a matéria inteira do edital, com a teoria completa, os exemplos, a lei, as distinções que a banca cobra e as questões. Uma apostila de verdade tem dezenas e até centenas de páginas, e o molde foi feito para isso: partes, capítulos, sumário, cabeçalho com o capítulo, marcadores no PDF, numeração das seções, das figuras e das questões, gabarito e notas por capítulo, glossário e índice remissivo. Um material curto (um resumo de lei, um caderno de questões de um assunto) usa os mesmos blocos, sem partes nem capítulos.

Você escreve em HTML a partir deste modelo, a ferramenta imprime o PDF com o desenho do MentorIA, nas versões clara e escura, e você o cadastra como um material comum. Na aba Materiais e no Cronograma ele aparece com a **estrela dourada** no canto da prévia e "Feito pelo agente", e abre na versão do tema em que o app está.

A nota de revisão ([notas.md](../../conteudo/notas.md)) continua sendo o lugar de revisar no app, com cartões, testes e lacunas. A apostila é o lugar de estudar: ler, retomar, consultar, imprimir, marcar.

## O que vem pronto

O desenho inteiro já está feito, nos dois temas do app: você escreve o conteúdo com as classes do modelo, e nada de cor, fonte ou margem para acertar. Se um material pedir, você calibra o molde só para ele ("Calibrar o molde", abaixo).

| Arquivo | O que é |
|---|---|
| `modelo.html` | O ponto de partida: a armação de uma apostila (capa de página inteira, sumário, duas partes, três capítulos com abertura, ensino, síntese, recuperação, questões, gabarito e notas, e o glossário, o índice e as referências no fim). Copie e troque o conteúdo. |
| `catalogo.html` | **Todos os blocos em uso**, com o conteúdo de um material de verdade. Leia o código dele para copiar a marcação de um bloco; imprima-o (`material pdf`) para ver cada um no papel, nos dois temas. |
| `temas/claro.css`, `temas/escuro.css` | As cores dos dois temas do app, com os mesmos nomes de variáveis: a referência de cada um. A versão clara do PDF leva o primeiro; a escura, o segundo. |
| `css/01-base.css` | As medidas (a página, a escala do tipo, os espaços, as réguas), a página A4 com o cabeçalho e o rodapé, o texto, os títulos, as listas, o código, as fórmulas e as figuras. |
| `css/02-capa.css` | A capa (no alto da página ou numa página inteira), o sumário, o roteiro, os objetivos, e as partes e os capítulos com as aberturas deles. |
| `css/03-blocos.css` | Os blocos do texto, em três intensidades: o resumo, as chamadas, a definição, o mnemônico, a lei, a jurisprudência, o "como cai na prova", o exemplo resolvido, a fórmula, a citação, os números, os cartões de informação e as colunas. |
| `css/04-tabelas.css` | As tabelas e as variantes: listrada, comparativa, prazos, chave-valor, grade, compacta e os destaques. |
| `css/05-marcacoes.css` | O marca-texto, o texto no tom, as etiquetas, o sublinhado, o círculo, o riscado, a sigla e a palavra-chave. |
| `css/06-esquemas.css` | Os esquemas em HTML puro (fluxo, linha do tempo, árvore, pirâmide, "X versus Y" e etapas) e as classes `d-*` dos desenhos em SVG. |
| `css/07-questoes.css` | As questões, as alternativas, a discursiva com as linhas, a autoavaliação e o gabarito. |
| `css/08-estudo.css` | O que se usa com a caneta: cartões para recortar, lista de conferir, revisão espaçada e anotações. |
| `css/09-icones.css` | Os ícones do app (e o `09-icones-nomes.css`, as classes de cada um pelo nome). |
| `css/10-impressao.css` | O acabamento: as quebras de página, a página deitada, o alinhamento, o tamanho, o espaço, as notas, o glossário, o índice e as referências. |
| `js/material.js` | O que se monta sozinho, antes da impressão ("O que o script faz", abaixo). |
| `fontes/`, `mentoria.png` | As fontes do app (Literata, Inter, JetBrains Mono, os ícones) e a marca, que a ferramenta embute no PDF. |

## O passo a passo

1. **O modelo.** `mentoria-agente brain preparar` deixa o modelo em `<brain>/API/modelos/material/`. O `<brain>` é a pasta que o `brain preparar` devolve (a do banco, `.../concurseiro/brain`).
2. **A pasta do material.** A chave do material (a-z, 0-9 e hífen, como `da-processo-administrativo`) dá o nome da pasta: copie o `modelo.html` para `<brain>/materiais/<chave>/material.html`.
3. **O plano.** Antes de escrever, monte o esqueleto: as partes, os capítulos e as seções, a partir do edital e do que a banca cobra. O sumário da apostila é esse esqueleto.
4. **O conteúdo.** Escreva capítulo por capítulo, com os blocos abaixo (a marcação de cada um está no `catalogo.html`). Numa apostila longa, imprima de vez em quando para conferir o andamento.
5. **O PDF.** `mentoria-agente material pdf <chave>` grava as duas versões, `<brain>/materiais/<chave>.pdf` (a clara) e `<chave>.escuro.pdf` (a escura), e devolve o link, as páginas de cada uma e o navegador usado ([operacoes.md](../../operacoes.md#material-pdf)). Centenas de páginas saem em segundos.
6. **Confira.** Olhe as páginas das duas versões (se puder ver imagens, `pdftoppm -r 60 -png <chave>.pdf /tmp/pagina` as transforma em PNG): as aberturas, as quebras, as figuras, as tabelas largas, os gráficos, e se tudo se lê no claro e no escuro. Corrija o HTML (ou calibre o molde) e imprima de novo (os PDFs são trocados).
7. **Cadastre.** Num arquivo de materiais ([materiais.md](../../conteudo/materiais.md#materiais-feitos-por-você)), com `"tipo": "pdf"`, `"link": "materiais/<chave>.pdf"`, a `duracao` estimada de estudo e uma `descricao` do que tem. Uma apostila longa se cadastra **por capítulo**: um material para cada um, com o mesmo link, o título e o item do edital do capítulo e a duração dele (o bloco do Cronograma cita o capítulo, e o aluno marca cada um como estudado). Um material curto tem um cadastro só, e a chave dele pode ser a mesma da pasta.

Para mudar um material depois, edite o `material.html`, imprima de novo e, se o título ou a descrição mudaram, reimporte o cadastro. O "Estudado" do aluno fica (é preso à chave).

## A apostila

### A estrutura

```
capa (página inteira) → sumário → [parte] → capítulos → glossário, índice remissivo, referências
```

| Peça | Como escrever |
|---|---|
| O material | `<body class="numerado">`: as seções, as figuras, as tabelas e as questões ganham número |
| A capa | `<header class="capa pagina-inteira">` com a marca, a matéria, o título, a linha fina, os fatos (a estrela, a data da conferência) e o `<p class="rodape-capa">` (o concurso, o cargo) |
| O sumário | `<nav class="sumario" data-niveis="3"></nav>`: as partes, os capítulos e as seções, com links |
| Uma parte (opcional) | `<section class="parte"><h1>Título</h1><p>o que ela cobre</p><nav class="roteiro"></nav></section>`: uma página só dela, com o rótulo "Parte II" e a lista dos capítulos dela. Ela não envolve os capítulos: vem antes deles, e eles são dela até a próxima parte |
| Um capítulo | `<section class="capitulo"><h2>Título</h2> ... </section>`: começa numa página nova, com o rótulo "Capítulo" e o número no título. `data-cabecalho="título curto"` na `<section>` encurta o título no cabeçalho das páginas |
| As seções | `<h3>` (3.1, 3.2), dentro do capítulo; as subseções, `<h4>` (sem número) |
| O fim | `<section class="glossario" data-automatico></section>`, `<section class="indice" data-automatico></section>` e `<section class="referencias">` |

Use partes quando a matéria tem divisões grandes (Direito Administrativo: organização, atos, licitações...); para um tópico só, capítulos bastam.

### O capítulo

Cada capítulo segue a mesma sequência, para o aluno saber sempre o que está fazendo:

**abertura → ensino → síntese → recuperação sem consulta → questões → gabarito → notas**

- **Abertura**: o título, os objetivos (`<section class="objetivos">`, dois a quatro) e o roteiro (`<nav class="roteiro"></nav>`, as seções, montado sozinho). O ensino começa na mesma página.
- **Ensino**: as seções (`<h3>`), com o texto corrido e os blocos que ajudam a entender: a lei, uma tabela, um esquema, um exemplo resolvido, uma chamada onde há uma exceção.
- **Síntese**: `<section class="resumo">` com o que fica do capítulo, em poucas linhas. Não repita um resumo completo antes de ensinar.
- **Recuperação**: uma seção com perguntas para responder sem consultar (definir, distinguir, aplicar uma regra, refazer um procedimento).
- **Questões**: `<section class="questoes">` com as questões do capítulo, da banca ou no estilo dela.
- **Gabarito**: `<section class="gabarito" data-automatico></section>` no fim do capítulo: só as questões dele, numa página nova (a resposta não fica à vista de quem ainda vai resolver).
- **Notas**: as `<span class="nota">` do capítulo se juntam no fim dele, sozinhas.

### O que o script faz

O `js/material.js` roda antes da impressão e monta o que depende da estrutura:

| O quê | Como |
|---|---|
| A numeração | "Parte II", o capítulo 3 e as seções 3.1, 3.2 entram nos títulos (com `body.numerado`), no sumário, no cabeçalho e nos marcadores do PDF |
| O cabeçalho corrido | à esquerda a matéria (a `.materia` da capa) e a parte; à direita o capítulo ("3 · O recurso administrativo"), em todas as páginas dele; fora dos capítulos, o `<title>`. O rodapé tem a marca e a página |
| Os marcadores do PDF | a navegação do leitor de PDF: as partes, os capítulos e as seções (os títulos de dentro dos blocos e os `<h4>` ficam fora) |
| O sumário e os roteiros | `nav.sumario` (o material), `nav.roteiro` num capítulo (as seções dele) ou numa parte (os capítulos dela), com links |
| As legendas | "Figura 3.2." e "Tabela 3.1.", pela ordem no capítulo (fora dos capítulos, no material); `.sem-numero` tira o número |
| As questões | "Questão 3.01" e a banca numa linha acima do enunciado; o gabarito liga cada resposta à questão |
| As notas | o número no texto liga à nota, no fim do capítulo |
| O glossário | os `<dfn title="o que é">` do texto, em ordem alfabética |
| O índice remissivo | os termos marcados com `data-indice` (`<span data-indice>efeito suspensivo</span>`, ou `data-indice="o termo como entra no índice"`), cada um com as seções em que aparece, com links. Marque as ocorrências que explicam o termo, não toda menção |
| Os gráficos, o tempo de leitura | "Os gráficos", abaixo; `<span data-tempo-de-leitura></span>` (num material curto: numa apostila, o tempo de leitura não diz o tempo de estudo) |

O navegador não sabe em que página cada coisa cai, e o script roda antes dela: **nunca escreva números de página** (no sumário, numa remissão). Remeta à seção: "veja a seção 3.2", com link (`<a href="#id-da-secao">`; o id de cada título é o texto dele sem acento, em minúsculas, com hífens, como `cabimento-e-prazo`, ou o que você puser em `id`).

### O ritmo

- A variedade vem da **operação**, não do enfeite: ler uma explicação, acompanhar um exemplo, comparar numa tabela, resolver, recuperar. Uma página só de texto bem escrito funciona; uma página com cinco tipos de destaque cansa.
- As chamadas marcam a exceção. Se várias chamadas seguidas são necessárias para explicar o assunto, aquilo é texto principal.
- Os capítulos começam em página nova; as seções seguem o fluxo. Aceite a sobra no fim de um capítulo.
- Não remende a paginação com `.quebra` e `.junto` por toda parte: o molde já segura o que não pode separar (um título e o que vem depois, uma tabela curta, as alternativas de uma questão). Use o acabamento só depois de conferir, onde algo ficou ruim.
- Cartões para recortar, revisão espaçada e anotações vão num anexo de prática, no fim, e não em todo capítulo.

## O que o PDF carrega

Só o que está dentro do HTML. A ferramenta põe no começo dele o `<html data-tema="claro">` (ou `"escuro"`), o desenho (o tema da versão, todos os `css/*.css` do modelo em ordem e os `.css` da pasta do material), o `js/material.js`, as fontes e a marca, e uma regra de segurança que não deixa carregar nada de fora: um `<link>` para outro arquivo, uma fonte, uma imagem por caminho ou pela web, um `<iframe>` não aparecem no PDF. Por isso:

- **Figuras são SVG no próprio HTML** (`<figure><svg>...</svg><figcaption>...</figcaption></figure>`), pintadas com as classes `d-*` ("Os desenhos em SVG", abaixo): nítidas em qualquer tamanho, certas nos dois temas. Uma imagem que não dá para desenhar em SVG vai em `data:` (`<img src="data:image/png;base64,...">`; ela é a mesma nos dois temas: prefira fundo transparente). Gráfico de números não precisa de SVG: o modelo o desenha a partir de uma tabela ("Os gráficos", abaixo).
- **Estilos seus são bem-vindos**: um `<style>` no `<head>`, ou arquivos `.css` na pasta do material, e até um módulo do molde trocado pelo seu ("Calibrar o molde", abaixo).
- **Scripts seus não rodam**, só o `js/material.js`: um script no material poderia ler arquivos do computador do aluno e pô-los no PDF, e a regra de segurança só deixa rodar o do modelo. O que você faria com script, o modelo já faz ("O que o script faz"), ou se escreve direto em HTML e SVG.
- **Links** (`<a href="https://...">`, e os internos, `<a href="#id">`) ficam clicáveis no PDF.

## Os dois temas

Cada material sai em duas versões, com as cores dos dois temas do app: a **clara** (`<chave>.pdf`, a folha branca) e a **escura** (`<chave>.escuro.pdf`, a folha no grafite do app, o texto claro). O app abre a do tema em que está, então o aluno que estuda no escuro lê o material no escuro, e a troca de tema vale na hora para todos os materiais. Você não precisa escolher: imprima as duas (o normal). `--tema claro` ou `--tema escuro` imprime só uma (um material feito para imprimir no papel, por exemplo, só no claro), e a outra, de uma impressão anterior, sai.

Para o material ficar certo nos dois, **nunca escreva uma cor com número**: use as variáveis do tema (`var(--info)`, `var(--borda)`...), as classes de cor (`.cor-2`, `.info`...) e, nos desenhos, as classes `d-*`. Um `#FFFFFF` fixo vira um quadrado branco na versão escura.

## As cores

As do app, sempre pelo sentido: o grafite organiza, o **sálvia** (`info`) é o destaque e o conceito, o **âmbar** (`alerta`) a atenção (prazos, exceções), o **vermelho** (`erro`) o vedado, o **verde** (`certo`) só o certo, o **dourado** só a procedência (a estrela do agente). Os valores de cada tema estão em `temas/claro.css` e `temas/escuro.css`, com os mesmos nomes:

| Variáveis | O que são |
|---|---|
| `--papel`, `--texto`, `--corpo`, `--suave`, `--fraco` | a folha; o texto dos títulos, o do corpo, o de apoio e o mais apagado |
| `--linha`, `--borda`, `--trilho` | a divisória fina, a borda, o trilho dos esquemas |
| `--info`, `--alerta`, `--erro`, `--certo`, `--acento`, `--dourado` | os tons, pelo sentido (o `--acento` é o verde da marca) |
| `--fundo-info`, `--fundo-alerta`, `--fundo-erro`, `--fundo-certo`, `--fundo-neutro`, `--fundo-dourado`, `--fundo-etiqueta` | o fundo leve de cada tom, o neutro e o das etiquetas |
| `--marca-texto`, `--mistura-marca`, `--mistura-fundo`, `--espessura-grifo` | o marca-texto; a proporção do tom nos marca-textos coloridos e nos fundos tingidos; a espessura do sublinhado de caneta |
| `--cor-1` a `--cor-6` | as seis cores das matérias do app |
| `--grafico-1` a `--grafico-8` | as séries dos gráficos, em ordem: o sálvia, um cinza neutro e as cores das matérias |

Um fundo tingido por uma cor qualquer, nos dois temas: `color-mix(in srgb, var(--cor) var(--mistura-fundo), var(--papel))`.

Os blocos que têm cor própria (os esquemas, os números, os cartões de informação, as etiquetas, a árvore, os ícones em ladrilho, os desenhos, o destaque das tabelas) usam `--cor`, o sálvia se nada mudar. Para trocar, ponha no bloco uma classe de cor: `.cor-1` a `.cor-6` (as seis cores das matérias do app, para codificar por assunto) ou `.cor-info`, `.cor-alerta`, `.cor-erro`, `.cor-certo`. Duas coisas parecidas que a banca confunde (revogação e anulação) não ganham verde e vermelho: as duas valem, e a diferença está nos atributos.

## As medidas

Também são variáveis, em `css/01-base.css`: mudá-las num material calibra a página inteira.

| Variáveis | O que são |
|---|---|
| `--margem-topo`, `--margem-base`, `--margem-lado` | as margens da página (20, 21 e 28 mm: a coluna de texto tem 154 mm, uns 80 caracteres por linha) |
| `--tipo-corpo`, `--entrelinha` | o texto corrido (11,25 pt, 1,5) |
| `--tipo-capa`, `--tipo-parte`, `--tipo-capitulo`, `--tipo-secao-curta`, `--tipo-secao`, `--tipo-subsecao` | os títulos: a capa, a parte, o capítulo, a seção de um material curto (o `<h2>` fora de capítulo), a seção (`<h3>`) e a subseção (`<h4>`) |
| `--tipo-rotulo`, `--tipo-tabela`, `--tipo-apoio`, `--tipo-folio` | os rótulos, as tabelas, as legendas e fontes, o número da página |
| `--espaco-1` a `--espaco-6`, `--espaco-paragrafo` | os espaços, do menor (1,5 mm) ao maior (15 mm), e o depois de um parágrafo |
| `--regua-fina`, `--regua-forte`, `--regua-abertura`, `--raio`, `--raio-pequeno` | as réguas (a divisória, a régua à esquerda de um bloco, a régua curta das aberturas) e os raios |
| `--serifa`, `--titulo`, `--sem-serifa`, `--mono` | as fontes: a Literata do texto, a Literata dos títulos grandes, a Inter, a JetBrains Mono |

O texto vai alinhado à esquerda: sem o dicionário de hifenização (o navegador da impressão não tem), o justificado abre buracos entre as palavras. Quem quiser o justificado num material: `<body class="numerado justificado">` (os blocos e as colunas continuam à esquerda).

## Calibrar o molde

O molde é o padrão, não uma trava: quando um material pede outro ajuste (uma tabela mais apertada, outra cor de destaque, outro rodapé, a margem maior para anotar), você calibra o desenho **só para aquele material**, de três jeitos, do menor para o maior:

1. **Acrescentar regras**: um `<style>` no `<head>` do `material.html`, ou um arquivo `.css` qualquer na pasta do material (`<brain>/materiais/<chave>/meu.css`). Eles entram depois do molde, então ganham dele com a mesma força de seletor. Para valer só numa versão, comece a regra pelo tema: `[data-tema="escuro"] .minha-caixa { ... }`.
2. **Mudar as variáveis**: `:root { --info: ...; --margem-lado: 32mm; --tipo-corpo: 11.5pt; }` muda a cor ou a medida em todo o material; `:root[data-tema="escuro"] { --papel: #101418; }` muda só a versão escura.
3. **Trocar um módulo inteiro**: um arquivo na pasta do material com o nome de um módulo (`04-tabelas.css`) ou de um tema (`escuro.css`) entra **no lugar** dele. Copie o original de `<brain>/API/modelos/material/css/` ou `temas/`, mude o que precisar e imprima. O `escuro.css` da pasta vale só na versão escura; o `claro.css`, só na clara.

Exemplos de calibragem, num `<style>` do material:

```css
/* A página com mais margem à direita, para anotar, e outro rodapé. */
@page { margin-right: 40mm; @bottom-left { content: "Apostila do Recurso — MentorIA"; } }
/* O texto corrido maior, para ler na tela. */
:root { --tipo-corpo: 12pt; }
/* O destaque em azul (a cor 2 das matérias) no material todo. */
:root { --cor: var(--cor-2); }
/* Uma chamada nova, nas cores do tema e com um ícone do app (o código do índice de ícones). */
.chamada.prazo-fatal { --cor: var(--erro); --icone: "\f017"; padding: 3mm 4mm; background: var(--fundo-erro); }
/* No escuro, a folha um pouco mais clara. */
:root[data-tema="escuro"] { --papel: #121A1F; }
```

Não mexa nos arquivos de `<brain>/API/modelos/material/`: eles são do programa, e a sincronização do brain os troca pelos originais. O que é seu fica na pasta do material. E o que não muda: só as fontes do modelo (e as do sistema) existem, nada de fora carrega, e scripts seus não rodam.

## Os blocos

A marcação de cada um está no `catalogo.html`; aqui, o nome e quando usar.

### O começo

| Bloco | Como escrever | Para quê |
|---|---|---|
| Capa | `<header class="capa">` com `.marca`, `.materia`, `<h1>`, `.subtitulo` e `.fatos` (a `.estrela` com "Feito pelo seu agente", a data da conferência) | um material curto, que começa a ensinar na primeira página |
| Capa de página inteira | `<header class="capa pagina-inteira">`, com o `<p class="rodape-capa">` (o concurso, o cargo) | uma apostila: a capa sozinha na primeira folha |
| Sumário | `<nav class="sumario"></nav>` (`data-niveis="3"` põe as seções) | montado sozinho, com links; pode ocupar várias páginas |
| Roteiro | `<nav class="roteiro"></nav>` na abertura de um capítulo ou de uma parte | as seções do capítulo, ou os capítulos da parte |
| Objetivos | `<section class="objetivos"><p class="titulo">...</p><ul>...</ul></section>` | o que o aluno consegue fazer no fim |
| Síntese | `<section class="resumo">` com `.titulo` e `<ul>` | o essencial, no fim do capítulo (num material curto, logo depois da capa) |

### O texto e as marcações

| Bloco | Como escrever | Para quê |
|---|---|---|
| Títulos | `<h2>`, `<h3>`, `<h4>`, `<h5>` | as seções; nenhum fica sozinho no pé da página |
| Texto | `<p>`, `<strong>`, `<em>`, `<a>`, `<code>`, `<kbd>`, `<abbr title>`, `<sub>`, `<sup>`, listas, `<dl>` | o texto corrido |
| Fórmulas | `<math>` (MathML) no texto; `<div class="formula"><math display="block">...</math><span class="legenda">...</span></div>` | a fórmula em destaque |
| Marca-texto | `<mark>` (amarelo), `<mark class="info">` (e `certo`, `alerta`, `erro`, `suave`, `dourado`) | o que o aluno marcaria |
| Texto no tom | `<span class="erro">`, `<strong class="certo">` (e `info`, `alerta`, `suave`) | o vedado em vermelho, o permitido em verde, o prazo em âmbar |
| Etiquetas | `<span class="etiqueta info">STF</span>` (e `certo`, `alerta`, `erro`, `.cor-1` a `.cor-6`; `.contorno` só com a borda; um `<i class="icone ...">` dentro) | a fonte, a banca, "cai muito" (poucas: um ou dois sinais bastam) |
| Caneta | `.sublinhado` (com `.ondulado`; a cor por `.cor-*`), `.circulado`, `.riscado` | a marcação de quem estuda com a caneta |
| Sigla e palavra-chave | `<span class="sigla">`, `<span class="chave">` | a sigla em versalete; o termo que o aluno precisa guardar |
| Termo definido | `<dfn title="o que é">termo</dfn>` | o termo em negrito; vai para o glossário |
| Termo do índice | `<span data-indice>termo</span>` | vai para o índice remissivo, com a seção |
| Nota | `<span class="nota">o texto da nota</span>` no meio da frase | vira o número; as notas se juntam no fim do capítulo |

### Os blocos de conteúdo

Em três intensidades: a **corrente** fica no fluxo, sem caixa (só o rótulo na cor do tipo); a de **consulta** tem a régua à esquerda; a de **atenção** tem o fundo leve do tom e o ícone. No rótulo (`<p class="titulo">`), escreva o que o bloco ensina ("O prazo conta da ciência"), não só o tipo ("Dica").

| Bloco | Como escrever | Para quê |
|---|---|---|
| Chamada corrente | `<aside class="chamada nota">` (e `exemplo`, em grafite; `dica`, `importante`, `lembre`, em sálvia; `certo`, o "pode", em verde) com `<p class="titulo">` e o texto | a observação, o atalho, o caso concreto |
| Chamada de atenção | `<aside class="chamada atencao">` (e `cuidado`, em âmbar; `vedado`, o "não pode", em vermelho) | a exceção que a banca esconde, o erro comum, o proibido |
| Chamada de consulta | `.borda` em qualquer chamada | só a régua, sem fundo |
| Definição | `<div class="definicao"><dfn data-classe="ato administrativo" title="...">Termo</dfn><p>...</p></div>` | o conceito formal: o termo em destaque, a definição embaixo |
| Mnemônico | `<div class="mnemonico"><span class="sigla">LIMPE</span><ul><li><b>L</b>egalidade</li>...</ul></div>` | a sigla para decorar, quando ela ajuda de verdade |
| Letra da lei | `<blockquote class="lei">` com `<p><span class="artigo">Art. 59.</span> ...</p>`, `p.paragrafo`, `p.inciso`, `p.alinea`, `.revogado`, `<span class="grifo">` e `<span class="fonte">` | a lei como é, com o grifo do que cai e a fonte conferida |
| Jurisprudência | `<div class="jurisprudencia">` com `.titulo` (o tribunal e o número), `p.tese` e `.referencia` | a súmula, a tese, o julgado |
| Como cai na prova | `<div class="na-prova">` com `.titulo` e o texto | o jeito da banca cobrar, as trocas que ela faz |
| Exemplo resolvido | `<div class="exemplo-resolvido">` com `.titulo`, o enunciado, `<ol>` (os passos numerados) e `p.resposta` | o cálculo, a contagem de prazo, o caso passo a passo |
| Citação | `<p class="citacao">...<span class="autor">...</span></p>` | a frase da doutrina, da súmula (recuada, sem aspas de enfeite) |
| Números | `<div class="numeros"><div class="numero"><span class="valor">10 dias</span><span class="rotulo">...</span></div>...</div>` | os números que o aluno precisa saber, lado a lado |
| Cartões de informação | `<div class="cartoes-info"><div class="cartao-info">` com `.titulo` e o texto (`style="--icone: '\f0e3'"` põe um ícone) | três ou quatro fatos lado a lado (quem, quando, como) |
| Colunas | `.colunas` (duas), `.tres-colunas`, `.texto-em-colunas` (o texto corrido em duas colunas) | um lado contra o outro; listas curtas lado a lado |

### As tabelas

Toda `<table>` já sai no desenho do modelo: aberta, com a régua sob o cabeçalho e divisórias finas. O título vai em cima, no `<caption>`, com "Tabela 3.1." (`class="sem-numero"` tira o número); a fonte, logo embaixo, num `<p class="fonte-tabela">`. O cabeçalho se repete numa tabela que passa de página; uma tabela de até 5 linhas não se parte (`.junto` segura uma maior). Uma tabela larga se divide em duas, ou vai deitada (`.paisagem`), antes de ficar compacta.

| Variante | Como escrever | Para quê |
|---|---|---|
| Padrão | `<table>` com `<thead>` | a comparação por atributos |
| Listrada | `<table class="listrada">` | muitas linhas, para o olho não se perder |
| Comparativa | `<table class="comparativa">`, células `td.sim`, `td.nao`, `td.parcial` (com ou sem texto); `.esquerda` na coluna de texto | os institutos nas colunas, os critérios nas linhas, com ✓ e ✕ |
| Prazos | `<table class="prazos">`, a primeira célula `10 <small>dias</small>` | os prazos, com o número grande |
| Chave-valor | `<table class="chave-valor">` com `<th>` e `<td>` em cada linha | a ficha de uma lei, de um órgão |
| Grade | `<table class="grade">` | a matriz com todas as linhas (cruzamentos) |
| Compacta | `class="compacta"` (junto de qualquer outra) | a tabela menor, com menos espaço, quando dividir não dá |
| Livre | `class="livre"` | a primeira coluna como as outras (sem o rótulo em destaque) |
| Destaques | `td.destaque`, `tr.destaque` (no tom de `--cor`), `td.fundo-alerta`, `fundo-erro`, `fundo-certo`, `fundo-neutro`; `td.num` (o número à direita), `.centro` | a linha, a célula ou o número que importa |

### Os esquemas

Em HTML puro, sem desenhar: a ferramenta os põe no desenho e na cor do bloco (`.cor-*`).

| Esquema | Como escrever | Para quê |
|---|---|---|
| Fluxo | `<ol class="fluxo"><li><b>Etapa</b>o que acontece</li>...</ol>` (até quatro lado a lado; de cinco para cima, ou com `.vertical`, um embaixo do outro) | um procedimento, um rito, as fases |
| Linha do tempo | `<ol class="linha-do-tempo"><li><span class="data">1999</span>...</li>` (`li.marco` em destaque) | a história de uma lei, os marcos |
| Árvore | `<ul class="arvore"><li><b>Raiz</b><ul><li><b>Ramo</b><ul><li>folha</li>...` | a classificação, o mapa do tópico |
| Pirâmide | `<ol class="piramide"><li>o topo</li>...<li>a base</li></ol>` | a hierarquia (das normas, dos órgãos) |
| X versus Y | `<div class="versus"><div>...</div><div>...</div></div>` | duas coisas que a banca confunde, lado a lado |
| Etapas | `<ol class="etapas"><li><b>Passo</b>o que fazer</li>...</ol>` | um roteiro, um método |

Um esquema que não cabe nesses (um diagrama de verdade, um gráfico de funções) vai em SVG, numa `<figure>`.

### Os desenhos em SVG

Num `<svg>` do material, pinte com as classes `d-*`: elas usam as cores do tema, e a figura sai certa no claro e no escuro (o desenho do catálogo, "Figuras em SVG", usa todas).

| Classe | O que pinta |
|---|---|
| `d-caixa` | a caixa neutra (o fundo neutro com a borda) |
| `d-caixa-cor` | a caixa no tom do bloco (o fundo tingido com a borda na `--cor`; `.cor-alerta`, `.cor-2`... no elemento) |
| `d-cheia` | a forma cheia na `--cor` (o passo em destaque, uma fatia, um ponto) |
| `d-linha`, `d-linha-cor`, `d-guia` | a linha (a seta, a ligação), na `--cor`, e a tracejada (a guia, o limite) |
| `d-ponta`, `d-ponta-cor` | a ponta de uma seta (um `<path>` triangular) |
| `d-texto`, `d-texto-cheia`, `d-legenda`, `d-titulo` | o texto (13 px, Inter), o texto sobre uma forma cheia, a legenda (11 px) e o título (Literata) |
| `d-centro`, `d-fim` | o texto centrado no x, ou terminando nele |

Um `<style>` dentro do SVG vale para o documento inteiro: prefira as classes `d-*`, ou comece cada regra sua pela classe do seu SVG (`.meu-esquema .no { ... }`), e use as variáveis do tema, nunca um número de cor.

### Os gráficos

Escreva os números numa tabela dentro de `<figure class="grafico" data-tipo="colunas">`: o modelo desenha o gráfico em SVG, no tamanho da coluna onde ele está, e esconde a tabela. A primeira linha da tabela tem os nomes das séries (a primeira célula é o rótulo das categorias); cada linha de baixo, a categoria e um valor por série. Números em português ("1.500", "12,5") valem. Prefira barras para comparar e linhas para a evolução; pizza e rosca, só para poucas partes de um todo.

| Atributo | O que faz |
|---|---|
| `data-tipo` | `colunas`, `barras` (deitadas, para rótulos longos), `linhas` (evolução), `pizza` ou `rosca` (a parte do todo; uma série só) |
| `data-unidade`, `data-prefixo`, `data-casas` | o número escrito: `"%"`, `" questões"`, `"R$ "`, as casas decimais |
| `data-max` | o topo do eixo (senão, o maior valor arredondado) |
| `data-destaque` | a categoria em destaque (1 = a primeira; as outras ficam apagadas) |
| `data-altura` | a altura do desenho, em pixels |
| `data-tabela="mostrar"` | a tabela fica embaixo do gráfico |
| `data-centro`, `data-centro-rotulo` | na rosca, o texto do meio (vazio = o total) e a linha embaixo dele |

As cores são as do tema: as séries seguem `--grafico-1` a `--grafico-8`. Para um gráfico com outras cores, mude as variáveis só nele: `<figure class="grafico" style="--grafico-1: var(--erro); --grafico-2: var(--certo)">`.

### As questões

| Bloco | Como escrever | Para quê |
|---|---|---|
| Questões | `<section class="questoes">` com `<div class="questao" data-gabarito="C">`, o enunciado num `<p>` (a origem em `<span class="banca">`: "CEBRASPE 2023" numa questão real; "Estilo CEBRASPE · elaborada pelo agente" numa sua) e `<ol class="alternativas">` | "Questão 3.01" sozinho, as letras numa faixa; `certo-errado` para Certo/Errado; `em-colunas` para alternativas curtas |
| Comentário | `<div class="comentario">` dentro da questão | não aparece na questão: vai para o gabarito |
| Gabarito | `<section class="gabarito" data-automatico></section>` no fim do capítulo (ou do material) | montado sozinho, numa página nova, com o `data-gabarito` e o comentário de cada questão do capítulo; `data-formato="grade"` põe as respostas numa grade e, embaixo, só as comentadas |
| Autoavaliação | `<div class="autoavaliacao"><span>Acertei</span><span>Errei</span><span>Revisar</span></div>` | as caixas para o aluno marcar |
| Discursiva | `<div class="discursiva">` com o enunciado, `p.criterios` e `<div class="linhas l15"></div>` (`l5`, `l15`, `l20`, `l30`; sem número, 10) | a questão aberta, com as linhas para escrever |

Nunca escreva a origem de uma questão sua como se fosse real: a banca e o ano só numa questão que caiu de verdade.

### Para estudar com a caneta

| Bloco | Como escrever | Para quê |
|---|---|---|
| Cartões para recortar | `<div class="cartoes-recortaveis">` com `p.instrucao` e `<div class="cartao"><div class="frente" data-assunto="...">pergunta</div><div class="verso">resposta</div></div>` | flashcards de papel: recorta, dobra, revisa |
| Lista de conferir | `<ul class="checklist">` (`li.feito` já marcado) | o que o aluno confere antes de seguir |
| Revisão espaçada | `<div class="revisao-espacada"><div><b>1ª revisão</b>no dia seguinte</div>...</div>` | as datas para o aluno anotar as revisões |
| Anotações | `<div class="anotacoes" style="--linhas: 6"><p class="titulo">Anotações</p></div>` | o espaço pautado para escrever |

### Os ícones

Os ícones do app (Font Awesome Free, os mesmos das telas), pelo nome: `<i class="icone i-gavel"></i>`. Os nomes estão em [`brain/API/icones.txt`](../../icones.txt), um por linha: o nome, o código, os estilos (`regular` quando há o contorno) e termos de busca em inglês ("justice", "money", "time"). O ícone segue o tamanho e a cor do texto em volta. Use pouco: um ícone em cada título é enfeite.

| Classe | O que faz |
|---|---|
| `.contorno` | o desenho vazado (só os que têm o estilo `regular`; os outros saem cheios) |
| `.grande`, `.enorme` | maior que o texto |
| `.info`, `.alerta`, `.erro`, `.certo`, `.suave`; `.na-cor` | a cor do tom; a cor do bloco (`--cor`) |
| `.ladrilho` | o ícone num círculo claro da cor do bloco (`<i class="icone ladrilho cor-2 i-book"></i>`) |
| `<ul class="legenda-icones"><li><i class="icone i-..."></i> o que quer dizer</li>...</ul>` | a legenda dos símbolos usados no material |

Nas chamadas e nos cartões de informação, o ícone do rótulo vem de `--icone`, com o código da segunda coluna do índice (`U+F0E3` vira `style="--icone: '\f0e3'"`).

### O fim

| Bloco | Como escrever | Para quê |
|---|---|---|
| Notas | `<section class="notas"></section>` onde as notas de fora dos capítulos devem ficar (sem ela, vão para o fim; as de um capítulo vão para o fim dele) | as `<span class="nota">` do texto, numeradas |
| Glossário | `<section class="glossario" data-automatico></section>` | os `<dfn title>` do texto, em ordem alfabética, em duas colunas |
| Índice remissivo | `<section class="indice" data-automatico></section>` | os termos com `data-indice`, com as seções, em duas colunas |
| Referências | `<section class="referencias"><p class="titulo">Referências</p><p>...</p></section>` | a lei, o artigo, o link oficial e a data em que você conferiu |

### O acabamento

Depois de conferir o PDF, onde algo ficou ruim:

| Classe | O que faz |
|---|---|
| `.quebra` (ou `.pagina-nova`), `.quebra-depois` | começa numa página nova; a página acaba depois do bloco |
| `.junto`, `.junto-ao-proximo` | o bloco não se parte; fica na página do que vem depois |
| `<section class="paisagem">` | a seção numa página deitada (uma tabela larga, um esquema grande), com o cabeçalho do capítulo |
| `.centro`, `.direita`, `.esquerda`, `.justificado` | o alinhamento |
| `.menor`, `.maior` | o tamanho do texto |
| `.sem-margem`, `.espaco`, `.espaco-grande` | o espaço antes do bloco |
| `.largura-50`, `.largura-75` | uma figura ou tabela mais estreita, no centro |

## O que evitar

- **Uma caixa para cada coisa.** A definição, o exemplo e a jurisprudência têm identidade sem moldura; o fundo é só da atenção.
- **A mesma informação em título, etiqueta, ícone e cor.** Um ou dois sinais bastam.
- **Rótulos genéricos** ("Importante", "Dica", "Lembre-se"): "O prazo começa na ciência" informa mais.
- **Verde e vermelho para dois assuntos neutros**, e o dourado em qualquer coisa que não seja a procedência.
- **Mnemônicos, mapas e comparações por obrigação**: o formato precisa ajudar a entender.
- **Citações grandes e aspas de enfeite** para encher espaço; **cinco níveis de título** visíveis numa página.
- **Números de página** no sumário ou numa remissão: o navegador não sabe as páginas; remeta à seção.
- **Remendos de paginação** espalhados (`.quebra`, `.menor`): o padrão funciona antes deles.

## O que um bom material tem

- **Em português do Brasil e no nível do cargo** ([materiais.md](../../conteudo/materiais.md), "Para quem é"): o que a banca cobra, como ela cobra.
- **O conteúdo inteiro**: uma apostila ensina o tópico, ou a matéria, do começo ao fim, sem depender de outro material; o tamanho é o que o conteúdo pede, de dezenas a centenas de páginas, com as partes e os capítulos bem marcados.
- **Conferido na fonte**: a lei no Planalto, com o artigo e a data da conferência; nada que você não conferiu.
- **Organizado para estudar**: cada capítulo com objetivos, o ensino em seções, a regra, as exceções e os exemplos separados, as distinções numa tabela, as pegadinhas numa chamada de atenção, a síntese, a recuperação sem consulta, as questões e o gabarito comentado.
- **O bloco certo para cada coisa**: o prazo numa tabela de prazos, o rito num fluxo, a classificação numa árvore, duas coisas parecidas num "versus", o número que importa em destaque.
- **Sem enfeite**: o desenho já vem pronto; calibre só o que o material pede, e use a cor pelo sentido.
